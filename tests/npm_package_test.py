import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "npm_package.py"
TAG = "v1.2.3"
TARGETS = ("linux-arm64", "linux-x86_64", "macos-arm64", "windows-x86_64")


class NpmPackageTest(unittest.TestCase):
    def setUp(self):
        workspace = tempfile.TemporaryDirectory()
        self.addCleanup(workspace.cleanup)
        self.assets = Path(workspace.name) / "assets"
        self.output = Path(workspace.name) / "package"
        self.assets.mkdir()
        for target in TARGETS:
            self.archive(target)

    def archive(self, target, skip=()):
        programs = ["uvim.exe"] if "windows" in target else ["uvim", "uvimserver"]
        bundle = f"uvim-{TAG}-{target}"
        path = self.assets / f"{bundle}.zip"
        with zipfile.ZipFile(path, "w") as archive:
            for name in (*programs, "LICENSE", "THIRD_PARTY_NOTICES.md",
                         "README.md", "licenses/musl.txt"):
                if name not in skip:
                    archive.writestr(f"{bundle}/{name}",
                                     '#!/bin/sh\necho "$@"\nexit 7\n')
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        Path(f"{path}.sha256").write_text(f"{digest}  {path.name}\n")
        return path

    def run_script(self, tag=TAG):
        return subprocess.run(
            [sys.executable, "-B", str(SCRIPT), "--tag", tag,
             "--assets", str(self.assets), "--output", str(self.output)],
            capture_output=True, text=True)

    def test_assembles_every_target(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)
        package = json.loads((self.output / "package.json").read_text())
        self.assertEqual(package["version"], "1.2.3")
        self.assertTrue((self.output / "LICENSE").is_file())
        for target in TARGETS:
            directory = self.output / "vendor" / target
            self.assertTrue((directory / "THIRD_PARTY_NOTICES.md").is_file())
            self.assertTrue((directory / "licenses" / "musl.txt").is_file())
            self.assertFalse((directory / "README.md").exists())
        self.assertTrue(
            os.access(self.output / "vendor/linux-x86_64/uvim", os.X_OK))

    def test_rejects_changed_archive(self):
        with (self.assets / f"uvim-{TAG}-macos-arm64.zip").open("ab") as archive:
            archive.write(b"changed")
        result = self.run_script()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("checksum mismatch", result.stderr)
        self.assertFalse(self.output.exists())

    def test_rejects_missing_program(self):
        self.archive("linux-arm64", skip=("uvimserver",))
        result = self.run_script()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("does not contain uvimserver", result.stderr)

    def test_rejects_invalid_tag(self):
        self.assertNotEqual(self.run_script("1.2").returncode, 0)

    @unittest.skipUnless(shutil.which("node"), "Node.js is not installed")
    @unittest.skipIf(platform.system() == "Darwin" and platform.machine() != "arm64",
                     "no macOS x64 binary")
    def test_launcher_forwards_arguments_and_status(self):
        self.assertEqual(self.run_script().returncode, 0)
        launcher = str(self.output / "bin" / "uvim.js")
        # The second run hides execve to cover the child-process fallback.
        disable = self.output / "disable.js"
        disable.write_text("process.execve = undefined;\n")
        for options in ([], ["--require", str(disable)]):
            result = subprocess.run(["node", *options, launcher, "a b", "c"],
                                    capture_output=True, text=True)
            self.assertEqual(result.stdout, "a b c\n", result.stderr)
            self.assertEqual(result.returncode, 7)


if __name__ == "__main__":
    unittest.main()
