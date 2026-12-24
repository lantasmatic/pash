"""Exercise the installed standalone helper on a disposable copy of a release."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def snapshot(root: Path) -> dict[Path, bytes]:
    return {
        p.relative_to(root): hashlib.sha256(p.read_bytes()).digest()
        for p in root.rglob("*")
        if p.is_file() and ".pash-update" not in p.parts
    }


def check_completion(root: Path, version: str, case: str) -> None:
    work = root / ".pash-update"
    if os.name != "nt":
        assert not work.exists()
        return

    program = root / "pash.exe"
    marker = work / "finished"
    helper = work / "pash-updater.exe"
    assert marker.is_file() and helper.is_file()
    if case == "install":
        # Internal launches must not consume the user's notification.
        subprocess.run(
            [program, "--internal-update-probe", version.split("-")[0]],
            check=True,
            env={**os.environ, "PASH_HOME": str(root.parent / "probe")},
        )
        assert (
            subprocess.run(
                [program, "--internal-clear-clipboard"], input=b""
            ).returncode
            == 2
        )
        assert marker.is_file() and helper.is_file()
        # A launch while the helper is still locked must leave the result for a retry.
        with helper.open("rb"):
            early = subprocess.run(
                [program, "--version"], check=True, capture_output=True
            )
            assert not early.stderr and marker.is_file()

    expected = {
        "install": f"Successfully updated pash to {version.split('-')[0]}.",
        "rollback": "Update failed:",
        "recover": "Restored previous pash installation.",
    }
    first = subprocess.run(
        [program, "--version"], check=True, capture_output=True, text=True
    )
    lines = first.stderr.splitlines()
    assert len(lines) == 2 and lines[1] == "", first.stderr
    if case == "rollback":
        assert lines[0].startswith(expected[case]), first.stderr
    else:
        assert lines[0] == expected[case], first.stderr
    assert not work.exists()
    second = subprocess.run(
        [program, "--version"], check=True, capture_output=True, text=True
    )
    assert second.stdout == first.stdout and not second.stderr


def check(package: Path, version: str, case: str) -> None:
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp) / "portable install"
        shutil.copytree(package, root)
        marker = root / "pash-files.txt"
        lines = marker.read_text().splitlines()
        lines[0] = lines[0].replace(version, "0.0.1", 1)
        previous = b"old release"
        (root / "README.md").write_bytes(previous)
        lines = [
            (
                hashlib.sha256(previous).hexdigest() + " README.md"
                if line.endswith(" README.md")
                else line
            )
            for line in lines
        ]
        marker.write_bytes(("\n".join(lines) + "\n").encode())
        (root / "vault").mkdir()
        extras = ["vault/secret", "plugins/custom.txt", "pash.conf"]
        for name in extras:
            (root / name).write_bytes(b"keep")
        before = snapshot(root)
        work = root / ".pash-update"
        stage = work / "new"
        shutil.copytree(package, stage)
        helper = "pash-updater.exe" if os.name == "nt" else "pash-updater"
        shutil.copy2(root / helper, work / helper)
        if case == "recover":
            (work / "old").mkdir()
            shutil.copy(marker, work / "previous")
            shutil.copy(stage / marker.name, work / "incoming")
            (work / "journal").write_text(version)
            (root / "README.md").rename(work / "old/README.md")
            (stage / "README.md").rename(root / "README.md")
            subprocess.run([work / helper, "--recover"], check=True)
            assert snapshot(root) == before
            check_completion(root, version, case)
            return
        target = "999.0.0" if case == "rollback" else version.split("-")[0]
        incoming = stage / marker.name
        incoming.write_bytes(
            incoming.read_bytes().replace(version.encode(), target.encode(), 1)
        )
        args: list[Path | str] = [work / helper, "--install", target]
        if os.name == "nt":
            args.append("0")  # no live parent
        result = subprocess.run(args)
        if case == "rollback":
            assert result.returncode == 1 and snapshot(root) == before
        else:
            result.check_returncode()
            assert (root / "README.md").read_bytes() == (
                package / "README.md"
            ).read_bytes()
            for name in extras:
                assert (root / name).read_bytes() == b"keep"
        check_completion(root, version, case)


if __name__ == "__main__":
    for scenario in ("install", "rollback", "recover"):
        check(Path(sys.argv[1]), sys.argv[2], scenario)
