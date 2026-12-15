"""Keep THIRD_PARTY_NOTICES.md in step with the dependencies and packages."""

from pathlib import Path
import re
import unittest


ROOT = Path(__file__).resolve().parents[1]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def normalized(text):
    return " ".join(text.split())


class ThirdPartyNoticesTest(unittest.TestCase):
    def setUp(self):
        self.notices = read("THIRD_PARTY_NOTICES.md")

    def test_vendored_yyjson_matches(self):
        header = read("third_party/yyjson/yyjson.h")
        version = re.search(r'YYJSON_VERSION_STRING "([^"]+)"', header).group(1)
        self.assertRegex(self.notices, rf"yyjson\)[^\n]*\| {re.escape(version)} \|")
        license_text = re.search(r"/\*=+\n(.*?)\n \*=+\*/", header, re.S).group(1)
        self.assertIn(normalized(license_text), normalized(self.notices))

    def test_every_vendored_directory_is_listed(self):
        for directory in (ROOT / "third_party").iterdir():
            if directory.is_dir():
                self.assertIn(f"## {directory.name}\n", self.notices)

    def test_every_fetched_dependency_version_is_listed(self):
        fetched = re.findall(
            r"GIT_REPOSITORY\s+(\S+?)(?:\.git)?\s+GIT_TAG\s+v?(\S+)",
            read("CMakeLists.txt"),
        )
        self.assertTrue(fetched)
        for url, version in fetched:
            lines = [line for line in self.notices.splitlines() if url in line]
            self.assertTrue(lines, f"{url} is missing from the notices")
            self.assertIn(version, lines[0])

    def test_every_package_includes_the_notices(self):
        for script in (
            "scripts/build_portable.sh",
            "scripts/build_portable.ps1",
            "scripts/build_macos_pkg.sh",
            "packaging/windows/uvim.iss",
        ):
            text = read(script)
            self.assertIn("THIRD_PARTY_NOTICES.md", text, script)
            self.assertIn("licenses", text, script)

    def test_linux_releases_use_musl(self):
        self.assertIn("Rich Felker", read("licenses/musl.txt"))
        self.assertIn("--require-musl", read("scripts/build_linux_musl.sh"))
        workflow = read(".github/workflows/package-release.yml")
        self.assertIn("scripts/build_linux_musl.sh", workflow)


if __name__ == "__main__":
    unittest.main()
