"""Exercise the installed standalone helper on a disposable copy of a release."""

import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def snapshot(root):
    return {p.relative_to(root): hashlib.sha256(p.read_bytes()).digest()
            for p in root.rglob("*") if p.is_file() and ".pash-update" not in p.parts}


def check(package, version, case):
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp) / "portable install"
        shutil.copytree(package, root)
        marker = root / "pash-files.txt"
        lines = marker.read_text().splitlines()
        lines[0] = lines[0].replace(version, "0.0.1", 1)
        previous = b"old release"
        (root / "README.md").write_bytes(previous)
        lines = [hashlib.sha256(previous).hexdigest() + " README.md" if line.endswith(" README.md")
                 else line for line in lines]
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
            return
        target = "999.0.0" if case == "rollback" else version.split("-")[0]
        incoming = stage / marker.name
        incoming.write_bytes(incoming.read_bytes().replace(version.encode(), target.encode(), 1))
        args = [work / helper, "--install", target]
        if os.name == "nt":
            args.append("0")  # no live parent
        result = subprocess.run(args)
        if case == "rollback":
            assert result.returncode == 1 and snapshot(root) == before
        else:
            result.check_returncode()
            assert (root / "README.md").read_bytes() == (package / "README.md").read_bytes()
            for name in extras:
                assert (root / name).read_bytes() == b"keep"


if __name__ == "__main__":
    for scenario in ("install", "rollback", "recover"):
        check(Path(sys.argv[1]), sys.argv[2], scenario)
