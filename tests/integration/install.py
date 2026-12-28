"""Run the piped installers offline against a fixture or a packaged stable release."""

import hashlib
import os
import platform
import shutil
import subprocess
import sys
import tempfile
from collections.abc import Sequence
from pathlib import Path

WINDOWS = os.name == "nt"
SYSTEM = {"Darwin": "macos", "Linux": "linux", "Windows": "windows"}[platform.system()]
ARCH = {"x86_64": "x64", "amd64": "x64", "aarch64": "arm64", "arm64": "arm64"}[
    platform.machine().lower()
]
EXE = "pash.exe" if WINDOWS else "pash"
EXT = ".zip" if WINDOWS else ".tar.gz"
SCRIPT = (
    Path(__file__).resolve().parents[2]
    / "scripts"
    / ("install.ps1" if WINDOWS else "install.sh")
)

# Mock downloads by exact URL and exercise real checksum verification without Get-FileHash.
PS_MOCK = """
$ErrorActionPreference = 'Stop'
function Get-FileHash { throw 'Get-FileHash is unavailable in this session.' }
function Invoke-WebRequest([switch]$UseBasicParsing, $Uri, $OutFile) {
    $base = 'https://github.com/lantasmatic/pash/releases'
    if ($Uri -eq "$base/latest/download/SHA256SUMS") {
        Copy-Item -LiteralPath "$env:FIXTURE/SHA256SUMS" -Destination $OutFile
    } elseif ($Uri -eq "$base/download/v$env:VERSION/$env:ARCHIVE") {
        Copy-Item -LiteralPath "$env:FIXTURE/$env:ARCHIVE" -Destination $OutFile
    } else { throw "Unexpected URL $Uri" }
}
$script = Get-Content -Raw -LiteralPath $env:INSTALL_SCRIPT
if ($env:FORCE_INSTALL) { & ([scriptblock]::Create($script)) -InstallDir $env:DEST -Force }
elseif ($env:DEST) { & ([scriptblock]::Create($script)) -InstallDir $env:DEST }
else { $script | Invoke-Expression }
"""
SH_MOCK = b"""
curl() {
    while [ "$1" != -o ]; do shift; done
    base=https://github.com/lantasmatic/pash/releases
    case $3 in
        "$base/latest/download/SHA256SUMS") cp "$FIXTURE/SHA256SUMS" "$2" ;;
        "$base/download/v$VERSION/$ARCHIVE") cp "$FIXTURE/$ARCHIVE" "$2" ;;
        *) return 1 ;;
    esac
}
"""


def test(work: Path, release: Path | None) -> None:
    fixture = work / "fixtures"
    fixture.mkdir()
    version = (
        release.name.split("-")[1] if release else "1.2.3"
    )  # a dummy version for test
    package = f"pash-{version}-{SYSTEM}-{ARCH}"
    archive = fixture / (package + EXT)
    if release:
        shutil.copyfile(release, archive)
    else:
        root = fixture / package
        root.mkdir()
        (root / EXE).write_text("fixture")
        (root / EXE).chmod(0o755)
        (root / "pash-files.txt").write_text(package + "\n")
        shutil.make_archive(str(root), "zip" if WINDOWS else "gztar", fixture, package)

    sums = fixture / "SHA256SUMS"
    checksum = hashlib.sha256(archive.read_bytes()).hexdigest()
    sums.write_text(f"{checksum}  {archive.name}\n", encoding="ascii")

    def run(
        dest: str,
        success: bool,
        prepend: Sequence[Path] = (),
        shell: str = "/bin/zsh",
        answers: bytes | None = None,
        color: bool = False,
        force: bool = False,
    ) -> str:
        env = dict(
            os.environ,
            FIXTURE=str(fixture),
            VERSION=version,
            ARCHIVE=archive.name,
            INSTALL_SCRIPT=str(SCRIPT),
            DEST=dest,
            FORCE_INSTALL="1" if force else "",
            SHELL=shell,
            NO_COLOR="1",
            PATH=os.pathsep.join([*map(str, prepend), os.environ["PATH"]]),
        )
        if color:
            env.update(TERM="xterm", NO_COLOR="")
        if WINDOWS:
            cmd = [
                os.environ.get("TEST_POWERSHELL", "pwsh"),
                "-NoProfile",
                "-NonInteractive",
                "-Command",
                PS_MOCK,
            ]
            data = b""
        else:
            cmd = (
                ["sh", "-s", "--"]
                + (["--force"] if force else [])
                + ([dest] if dest else [])
            )
            data = SH_MOCK + SCRIPT.read_bytes()
        if answers is None:
            result = subprocess.run(
                cmd,
                input=data,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                cwd=work,
                env=env,
                start_new_session=not WINDOWS,
                timeout=60,
            )
            output = result.stdout.decode(errors="replace")
            ok = result.returncode == 0
        elif sys.platform == "win32":
            raise ValueError("interactive installer tests require a POSIX terminal")
        else:
            import pty

            pid, fd = pty.fork()
            if not pid:
                os.chdir(work)
                os.execvpe("sh", ["sh", "-c", 'cat "$FIXTURE/piped.sh" | sh'], env)
            os.write(fd, answers)
            output = ""
            try:
                while chunk := os.read(fd, 4096):
                    output += chunk.decode(errors="replace")
            except OSError:
                pass  # Linux signals the end of a PTY with EIO.
            finally:
                os.close(fd)
            ok = os.waitpid(pid, 0)[1] == 0
        assert ok == success, output
        assert ("\033[" in output) == color, output
        assert not list(work.glob(".pash-install.*")), output
        return output

    assert "terminal" in run("", False).lower()
    target = work / "portable user's copy"
    target.mkdir()
    output = run(target.name + os.sep, True)
    assert "PATH" in output and "user''s" in output.replace("'\\''", "''"), output
    assert (target / EXE).is_file() and (target / "pash-files.txt").is_file()
    if release:
        subprocess.run([target / EXE, "--version"], check=True)
        assert b"git" in subprocess.check_output([target / EXE, "plugins"])
    assert "pash update" in run(target.name, False)
    assert "not empty" in run(fixture.name, False, force=True)
    lock = target / ".pash-update"
    lock.mkdir()
    assert "interrupted" in run(target.name, False, force=True)
    lock.rmdir()
    if release:
        vault = target / "vault"
        vault.mkdir()
        (vault / "secret").write_bytes(b"keep")
        edit = next((target / "plugins").glob("edit.*"))
        original = edit.read_bytes()
        for damage in (False, True):
            if damage:
                edit.unlink()
                (target / EXE).write_bytes(b"broken")
            run(target.name, True, force=True)
            subprocess.run([target / EXE, "--version"], check=True)
            assert edit.read_bytes() == original
            assert (vault / "secret").read_bytes() == b"keep"
            assert not lock.exists()
    assert "on PATH. Run" in run("visible", True, [work / "visible"])
    assert "takes precedence" in run("shadowed", True, [target], shell="/bin/bash")
    if not WINDOWS:
        (fixture / "piped.sh").write_bytes(SH_MOCK + SCRIPT.read_bytes())
        output = run("", True, answers=b"\n", color=True)
        assert "Use the default installation directory? [Y/n]" in output
        assert ".zshrc" in output
        assert (work / "pash" / EXE).is_file()
        assert "cancelled" in run("", False, answers=b"yes\n\n", color=True)
        if release:
            assert "Installed Pash" in run("", True, answers=b"\ny\n", color=True)
        assert "fish_add_path" in run(
            "", True, shell="fish", answers=b"n\ncustom path\n"
        )
        assert (work / "custom path" / EXE).is_file()

    archive.write_bytes(b"bad archive")
    before = (target / EXE).read_bytes()
    assert "checksum mismatch" in run(target.name, False, force=True)
    assert (target / EXE).read_bytes() == before
    assert "checksum mismatch" in run("bad", False)
    sums.write_text(
        f"{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n"
    )
    run("bad", False)
    archive.unlink()
    assert "download" in run("bad", False)
    sums.write_text("")
    assert "No unique release" in run("bad", False)
    assert not (work / "bad").exists()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        test(
            Path(tmp).resolve(),
            Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None,
        )
