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
TARGETS = {
    "linux-arm64": ("linux", "arm64"),
    "linux-x86_64": ("linux", "x64"),
    "macos-arm64": ("darwin", "arm64"),
    "windows-x86_64": ("win32", "x64"),
}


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

    def run_script(self, tag=TAG, *options):
        return subprocess.run(
            [sys.executable, "-B", str(SCRIPT), "--tag", tag,
             "--assets", str(self.assets), "--output", str(self.output), *options],
            capture_output=True, text=True)

    def test_assembles_every_target(self):
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)
        main = self.output / "uvim"
        package = json.loads((main / "package.json").read_text())
        self.assertEqual(package["version"], "1.2.3")
        self.assertTrue((main / "LICENSE").is_file())
        self.assertEqual(
            package["optionalDependencies"],
            {f"@mla78/uvim-{system}-{cpu}": "1.2.3"
             for system, cpu in TARGETS.values()})
        for system, cpu in TARGETS.values():
            directory = self.output / f"uvim-{system}-{cpu}"
            binary = json.loads((directory / "package.json").read_text())
            self.assertEqual(binary["name"], f"@mla78/uvim-{system}-{cpu}")
            self.assertEqual(binary["version"], "1.2.3")
            self.assertEqual((binary["os"], binary["cpu"]), ([system], [cpu]))
            self.assertEqual(binary["repository"], package["repository"])
            self.assertTrue((directory / "THIRD_PARTY_NOTICES.md").is_file())
            self.assertTrue((directory / "licenses" / "musl.txt").is_file())
        self.assertTrue(os.access(self.output / "uvim-linux-x64/uvim", os.X_OK))

    def test_renames_packages_for_another_scope(self):
        result = self.run_script(TAG, "--scope", "@example")
        self.assertEqual(result.returncode, 0, result.stderr)
        package = json.loads((self.output / "uvim/package.json").read_text())
        self.assertEqual(package["name"], "@example/uvim")
        self.assertEqual(
            set(package["optionalDependencies"]),
            {f"@example/uvim-{system}-{cpu}" for system, cpu in TARGETS.values()})
        self.assertIn("npm install -g @example/uvim",
                      (self.output / "uvim/README.md").read_text())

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
        # Install the packages the way npm lays them out.
        scope = self.output / "node_modules" / "@mla78"
        scope.mkdir(parents=True)
        for package in self.output.glob("uvim*"):
            package.rename(scope / package.name)
        launcher = str(scope / "uvim" / "bin" / "uvim.js")
        # The second run hides execve to cover the child-process fallback.
        disable = self.output / "disable.js"
        disable.write_text("process.execve = undefined;\n")
        for options in ([], ["--require", str(disable)]):
            result = subprocess.run(["node", *options, launcher, "a b", "c"],
                                    capture_output=True, text=True)
            self.assertEqual(result.stdout, "a b c\n", result.stderr)
            self.assertEqual(result.returncode, 7)

        for package in scope.glob("uvim-*"):
            shutil.rmtree(package)
        result = subprocess.run(["node", launcher], capture_output=True, text=True)
        self.assertEqual(result.returncode, 1)
        self.assertIn("is not installed", result.stderr)


if __name__ == "__main__":
    unittest.main()
