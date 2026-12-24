"""Pack a portable build for offline testing with pash update --local."""

import argparse
from pathlib import Path
import re
import shutil
import subprocess

from update_release import inventory, write_manifest


def pack(build: Path, dist: Path) -> None:
    config = (build / "pash/shell/generated/BuildConfig.h").read_text()
    version_header = (build / "pash/sdk/include/pash/sdk/Version.h").read_text()
    settings = dict(
        re.findall(r'^#define (PASH_\w+)\s+"([^"]*)"', config + version_header, re.M)
    )
    if settings["PASH_UPDATE_LAYOUT"] != "portable" or settings["PASH_UPDATE_KEY"]:
        raise SystemExit("Use a portable build without an embedded release key.")
    version = settings["PASH_VERSION"]
    target = settings["PASH_UPDATE_TARGET"]
    root = dist / f"pash-{version}-{target}"
    if dist.exists() and any(dist.iterdir()):
        raise SystemExit("Use an empty output directory.")
    subprocess.run(
        ["cmake", "--install", build, "--config", "Release", "--prefix", root],
        check=True,
    )
    source = Path(__file__).resolve().parents[1]
    for guide in ("README.md", "docs/DEVELOPMENT.md", "docs/ARCHITECTURE.md"):
        shutil.copyfile(source / guide, root / Path(guide).name)
    inventory(root)
    fmt = "zip" if target.startswith("windows-") else "gztar"
    archive = shutil.make_archive(str(root), fmt, root_dir=dist, base_dir=root.name)
    write_manifest(dist, version)
    print(f"Packed unsigned local update: {archive}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="portable CMake build directory")
    parser.add_argument("dist", type=Path, help="empty output directory")
    args = parser.parse_args()
    pack(args.build, args.dist.resolve())
