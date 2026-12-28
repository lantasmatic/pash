"""Exercise the installed standalone helper on a disposable copy of a release."""

import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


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
        edit = next((root / "plugins").glob("edit.*")).relative_to(root)
        if case in ("repair", "rollback", "recover-missing"):
            (root / edit).unlink()
            (root / "README.md").write_bytes(b"local changes")
        elif case in ("plugins", "rollback-plugins"):
            shutil.rmtree(root / "plugins")
            extras.remove("plugins/custom.txt")
        elif case == "collision":
            marker.write_text(
                "\n".join(s for s in lines if not s.endswith(" README.md")) + "\n"
            )
        elif case == "unsafe":
            (root / edit).unlink()
            (root / edit).mkdir()
        elif case == "link":
            (root / edit).unlink()
            (root / edit).symlink_to(root / "vault/secret")
        elif case == "invalid":
            marker.write_bytes(marker.read_bytes().replace(b"0.0.1", b"invalid"))
        before = snapshot(root)
        work = root / ".pash-update"
        stage = work / "new"
        shutil.copytree(package, stage)
        helper = "pash-updater.exe" if os.name == "nt" else "pash-updater"
        shutil.copy2(root / helper, work / helper)
        if case.startswith("recover"):
            (work / "old").mkdir()
            shutil.copy(marker, work / "previous")
            shutil.copy(stage / marker.name, work / "incoming")
            (work / "journal").write_text(version)
            (root / "README.md").rename(work / "old/README.md")
            (stage / "README.md").rename(root / "README.md")
            if case == "recover-missing":
                (work / "missing/plugins").mkdir(parents=True)
                (work / "missing" / edit).touch()
                (stage / edit).rename(root / edit)
            subprocess.run([work / helper, "--recover"], check=True)
            assert snapshot(root) == before
            check_completion(root, version, "recover")
            return
        target = "999.0.0" if case.startswith("rollback") else version.split("-")[0]
        if case == "corrupt":
            (stage / edit).write_bytes(b"corrupt")
        incoming = stage / marker.name
        incoming.write_bytes(
            incoming.read_bytes().replace(version.encode(), target.encode(), 1)
        )
        args: list[Path | str] = [work / helper, "--install", target]
        if os.name == "nt":
            args.append("0")  # no live parent
        result = subprocess.run(args, capture_output=True, text=True)
        if case not in ("install", "repair", "plugins"):
            assert result.returncode == 1 and snapshot(root) == before
            if case.startswith("rollback"):
                assert "installed version or plugin check failed" in result.stderr
            if case == "rollback-plugins":
                assert not (root / "plugins").exists()
            if case == "link":
                assert (root / edit).is_symlink()
            if case == "unsafe":
                assert (root / edit).is_dir()
            check_completion(root, version, "rollback")
        else:
            assert result.returncode == 0, result.stderr
            assert (root / edit).read_bytes() == (package / edit).read_bytes()
            if case == "repair":
                previous_install = "the previous installation (pash 0.0.1)."
                assert (
                    f"{edit.as_posix()} was missing from {previous_install}"
                    in result.stderr
                )
                assert f"README.md was modified in {previous_install}" in result.stderr
            assert (root / "README.md").read_bytes() == (
                package / "README.md"
            ).read_bytes()
            for name in extras:
                assert (root / name).read_bytes() == b"keep"
            check_completion(root, version, "install")


if __name__ == "__main__":
    scenarios = [
        "install",
        "repair",
        "plugins",
        "rollback",
        "rollback-plugins",
        "recover",
        "recover-missing",
        "collision",
        "unsafe",
        "invalid",
        "corrupt",
    ]
    if os.name != "nt":
        scenarios.append("link")
    for scenario in scenarios:
        check(Path(sys.argv[1]), sys.argv[2], scenario)
