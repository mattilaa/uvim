#!/usr/bin/env python3
"""Assemble the npm packages from the archives of a published uVim release.

Creates the main package in OUTPUT/uvim and one package per platform next to it.
"""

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
# Release archive -> npm platform, npm architecture, programs.
TARGETS = {
    "linux-arm64": ("linux", "arm64", ("uvim", "uvimserver")),
    "linux-x86_64": ("linux", "x64", ("uvim", "uvimserver")),
    "macos-arm64": ("darwin", "arm64", ("uvim", "uvimserver")),
    "windows-x86_64": ("win32", "x64", ("uvim.exe",)),
}
SCOPE = "@mla78"  # in the template, for npmjs.com
NOTICES = ("LICENSE", "THIRD_PARTY_NOTICES.md")


def verify_checksum(archive):
    expected = Path(f"{archive}.sha256").read_text().split()[0].lower()
    if hashlib.sha256(archive.read_bytes()).hexdigest() != expected:
        raise ValueError(f"checksum mismatch: {archive.name}")


def write_manifest(directory, package):
    (directory / "package.json").write_text(json.dumps(package, indent=2) + "\n")


def assemble(tag, assets, output, scope=SCOPE):
    if not re.fullmatch(r"@[a-z0-9][a-z0-9-]*", scope):
        raise ValueError(f"expected an npm scope such as {SCOPE}, got {scope}")
    if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
        raise ValueError(f"expected a vMAJOR.MINOR.PATCH tag, got {tag}")
    if output.exists():
        raise ValueError(f"output already exists: {output}")

    for target in TARGETS:
        verify_checksum(assets / f"uvim-{tag}-{target}.zip")

    main_package = output / "uvim"
    shutil.copytree(TEMPLATE, main_package)
    for name in ("package.json", "README.md"):
        file = main_package / name
        file.write_text(file.read_text().replace(f"{SCOPE}/", f"{scope}/"))
    package = json.loads((main_package / "package.json").read_text())
    package["version"] = tag[1:]
    package["optionalDependencies"] = {}

    for target, (system, cpu, programs) in TARGETS.items():
        bundle = f"uvim-{tag}-{target}"
        with zipfile.ZipFile(assets / f"{bundle}.zip") as archive:
            # The package has its own README.
            members = [n for n in archive.namelist() if n != f"{bundle}/README.md"]
            if not all(name.startswith(f"{bundle}/") for name in members):
                raise ValueError(f"unexpected layout: {bundle}.zip")
            archive.extractall(output, members)
        directory = (output / bundle).rename(output / f"uvim-{system}-{cpu}")
        for name in (*programs, *NOTICES):
            if not (directory / name).is_file():
                raise ValueError(f"{bundle}.zip does not contain {name}")
        for name in programs:
            (directory / name).chmod(0o755)

        name = f"{package['name']}-{system}-{cpu}"
        (directory / "README.md").write_text(
            f"# uVim for {system} {cpu}\n\n"
            f"The binary used by `{package['name']}`. Install that package instead.\n")
        write_manifest(directory, {
            "name": name,
            "version": package["version"],
            "description": f"uVim binary for {system} {cpu}",
            **{key: package[key] for key in
               ("homepage", "bugs", "license", "repository", "publishConfig")},
            "os": [system],
            "cpu": [cpu],
            "preferUnplugged": True,
        })
        package["optionalDependencies"][name] = package["version"]

    for name in NOTICES:
        shutil.copyfile(output / "uvim-linux-x64" / name, main_package / name)
    write_manifest(main_package, package)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True, help="release tag, vX.Y.Z")
    parser.add_argument("--assets", required=True, type=Path,
                        help="directory with the release .zip and .sha256 files")
    parser.add_argument("--output", required=True, type=Path,
                        help="directory to create for the packages")
    parser.add_argument("--scope", default=SCOPE,
                        help="npm scope of the package names (default: %(default)s)")
    args = parser.parse_args()
    try:
        assemble(args.tag, args.assets, args.output, args.scope)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        sys.exit(f"npm_package.py: {error}")


if __name__ == "__main__":
    main()
