#!/usr/bin/env python3
"""Assemble the npm package from the archives of a published uVim release."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = ROOT / "packaging" / "npm"
TARGETS = {
    "linux-arm64": ("uvim", "uvimserver"),
    "linux-x86_64": ("uvim", "uvimserver"),
    "macos-arm64": ("uvim", "uvimserver"),
    "windows-x86_64": ("uvim.exe",),
}
NOTICES = ("LICENSE", "THIRD_PARTY_NOTICES.md")


def verify_checksum(archive):
    expected = Path(f"{archive}.sha256").read_text().split()[0].lower()
    if hashlib.sha256(archive.read_bytes()).hexdigest() != expected:
        raise ValueError(f"checksum mismatch: {archive.name}")


def assemble(tag, assets, output):
    if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
        raise ValueError(f"expected a vMAJOR.MINOR.PATCH tag, got {tag}")
    if output.exists():
        raise ValueError(f"output already exists: {output}")

    for target in TARGETS:
        verify_checksum(assets / f"uvim-{tag}-{target}.zip")

    shutil.copytree(TEMPLATE, output)
    vendor = output / "vendor"
    vendor.mkdir()
    for target, programs in TARGETS.items():
        bundle = f"uvim-{tag}-{target}"
        with zipfile.ZipFile(assets / f"{bundle}.zip") as archive:
            # The package has its own README.
            members = [n for n in archive.namelist() if n != f"{bundle}/README.md"]
            if not all(name.startswith(f"{bundle}/") for name in members):
                raise ValueError(f"unexpected layout: {bundle}.zip")
            archive.extractall(vendor, members)
        directory = (vendor / bundle).rename(vendor / target)
        for name in (*programs, *NOTICES):
            if not (directory / name).is_file():
                raise ValueError(f"{bundle}.zip does not contain {name}")
        for name in programs:
            (directory / name).chmod(0o755)

    for name in NOTICES:
        shutil.copyfile(vendor / "linux-x86_64" / name, output / name)

    manifest = output / "package.json"
    package = json.loads(manifest.read_text())
    package["version"] = tag[1:]
    manifest.write_text(json.dumps(package, indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True, help="release tag, vX.Y.Z")
    parser.add_argument("--assets", required=True, type=Path,
                        help="directory with the release .zip and .sha256 files")
    parser.add_argument("--output", required=True, type=Path,
                        help="package directory to create")
    args = parser.parse_args()
    try:
        assemble(args.tag, args.assets, args.output)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        sys.exit(f"npm_package.py: {error}")


if __name__ == "__main__":
    main()
