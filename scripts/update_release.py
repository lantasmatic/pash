"""Build the portable inventory and sign release metadata. Requires OpenSSL 3 for signing."""

import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import zipfile

# DER SubjectPublicKeyInfo prefix for Ed25519 (RFC 8410, sections 3 and 4).
# OpenSSL emits this prefix followed by the raw 32-byte public key.
ED25519_SPKI_PREFIX = bytes.fromhex("302a300506032b6570032100")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def inventory(root):
    marker = root / "pash-files.txt"
    lines = [root.name]
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"unexpected symlink: {path}")
        if path.is_file() and path != marker:
            lines.append(f"{digest(path.read_bytes())} {path.relative_to(root).as_posix()}")
    marker.write_bytes(("\n".join(lines) + "\n").encode())


def members(archive):
    if archive.suffix == ".zip":
        prefix = archive.name.removesuffix(".zip") + "/"
        with zipfile.ZipFile(archive) as package:
            for entry in package.infolist():
                if not entry.is_dir():
                    yield entry.filename.removeprefix(prefix), package.read(entry)
    else:
        prefix = archive.name.removesuffix(".tar.gz") + "/"
        with tarfile.open(archive) as package:
            for entry in package:
                if entry.isdir():
                    continue
                if not entry.isfile():
                    raise ValueError(f"unexpected member: {entry.name}")
                yield entry.name.removeprefix(prefix), package.extractfile(entry).read()


def sign(dist, version):
    packages = {}
    for path in sorted(dist.glob(f"pash-{version}-*")):
        files = {name: digest(data) for name, data in members(path)}
        if "pash-files.txt" not in files:
            raise ValueError("missing inventory")
        packages[path.name] = dict(size=path.stat().st_size, sha256=digest(path.read_bytes()), files=files)
    if not packages:
        raise ValueError("no release packages")
    manifest = dist / "pash-update.json"
    manifest.write_bytes(json.dumps(dict(version=version, packages=packages), sort_keys=True).encode())
    key = os.environ.pop("PASH_UPDATE_PRIVATE_KEY").encode()
    public = subprocess.check_output(["openssl", "pkey", "-pubout", "-outform", "DER"], input=key)
    if public != ED25519_SPKI_PREFIX + bytes.fromhex(os.environ["PASH_UPDATE_PUBLIC_KEY"]):
        raise ValueError("signing key does not match the embedded Ed25519 key")
    subprocess.run(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", "/dev/stdin", "-in", manifest,
                    "-out", dist / "pash-update.sig"], input=key, check=True)


if __name__ == "__main__":
    if sys.argv[1] == "inventory":
        inventory(Path(sys.argv[2]))
    elif sys.argv[1] == "sign":
        sign(Path(sys.argv[2]), sys.argv[3])
    else:
        raise SystemExit("expected inventory or sign")
