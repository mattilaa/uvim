import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


SCRIPTS = Path(__file__).resolve().parents[1] / "scripts"
SHA = "a" * 40
OTHER_SHA = "b" * 40
CI_URL = "https://github.com/example/uvim/actions/runs/123"


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        workspace = tempfile.TemporaryDirectory()
        self.addCleanup(workspace.cleanup)
        self.root = Path(workspace.name)
        self.dispatch = self.root / "dispatch"
        (self.root / "scripts").mkdir()
        for script in ("release.sh", "release-gate.sh"):
            shutil.copyfile(SCRIPTS / script, self.root / "scripts" / script)
        (self.root / "version.txt").write_text("0.4.0\n")
        self.notes("2026-12-01", "- Finished release notes.")
        self.output = self.root / "workflow-output"
        self.env = {
            **os.environ,
            "PATH": f"{self.root}{os.pathsep}{os.environ['PATH']}",
            "GITHUB_REF": "refs/heads/main",
            "GITHUB_REPOSITORY": "example/uvim",
            "GITHUB_SHA": SHA,
            "GITHUB_OUTPUT": str(self.output),
            "EXPECTED_SHA": SHA,
            "TEST_CHECKOUT_SHA": SHA,
            "TEST_MAIN_SHA": SHA,
            "TEST_CI": f"{SHA} completed success {CI_URL}",
            "TEST_DISPATCH": str(self.dispatch),
        }
        self.stub("git", """
case "$*" in
    'rev-parse HEAD') printf '%s\n' "$TEST_CHECKOUT_SHA" ;;
    'rev-parse --abbrev-ref HEAD') echo main ;;
    'status --porcelain') ;;
    *) exit 99 ;;
esac
""")
        self.stub("gh", """
if [[ "$*" == 'repo view --json nameWithOwner --jq .nameWithOwner' ]]; then
    echo example/uvim
elif [[ "$1" == api ]]; then
    [[ "$2" == repos/example/uvim/git/ref/heads/main ]]
    printf '%s\n' "$TEST_MAIN_SHA"
elif [[ "$1 $2" == 'workflow run' ]]; then
    [[ "$*" == "workflow run release-coordinator.yml --repo example/uvim --ref main -f operation=publish -f expected_sha=$EXPECTED_SHA" ]]
    printf '%s\n' "$EXPECTED_SHA" > "$TEST_DISPATCH"
else
    [[ "$*" == "run list --repo example/uvim --workflow ci.yml --branch main --event push --commit $EXPECTED_SHA --limit 1 "* ]]
    printf '%s\n' "$TEST_CI"
fi
""")

    def stub(self, name, body):
        path = self.root / name
        path.write_text("#!/usr/bin/env bash\nset -euo pipefail\n" + body)
        path.chmod(0o755)

    def notes(self, date, body):
        (self.root / "README.md").write_text(
            f"## Release notes\n\n### v0.4.0 ({date})\n\n{body}\n"
        )

    def run_gate(self, operation="publish", **overrides):
        return subprocess.run(
            ["bash", "scripts/release-gate.sh", operation],
            cwd=self.root,
            env={**self.env, **overrides},
            capture_output=True,
            text=True,
            check=False,
        )

    def test_green_main_ci_emits_the_release_tag(self):
        result = self.run_gate()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(CI_URL, result.stdout)
        self.assertEqual(self.output.read_text(), "tag=v0.4.0\n")

    def test_prepare_checks_main_without_requiring_ci_or_release_notes(self):
        self.notes("unreleased", "- TODO")
        result = self.run_gate("prepare", TEST_CI="")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(self.output.exists())

    def test_release_blocks_missing_pending_failed_and_other_commit_runs(self):
        for ci in ("", f"{SHA} in_progress", f"{SHA} completed failure",
                   f"{SHA} completed cancelled", f"{OTHER_SHA} completed success"):
            with self.subTest(ci=ci):
                result = self.run_gate(TEST_CI=ci)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("required main CI is not green", result.stderr)
                self.assertFalse(self.output.exists())

    def test_stale_or_non_main_checkouts_cannot_publish(self):
        for changes in ({"GITHUB_REF": "refs/heads/topic"},
                        {"TEST_MAIN_SHA": OTHER_SHA},
                        {"TEST_CHECKOUT_SHA": OTHER_SHA},
                        {"EXPECTED_SHA": "aaaa"}):
            with self.subTest(changes=changes):
                self.assertNotEqual(self.run_gate(**changes).returncode, 0)
                self.assertFalse(self.output.exists())

    def test_release_requires_finished_dated_notes(self):
        for date, body in (("unreleased", "Ready"), ("2026-12-01", "TODO")):
            with self.subTest(date=date, body=body):
                self.notes(date, body)
                self.assertNotEqual(self.run_gate().returncode, 0)
                self.assertFalse(self.output.exists())

    def test_publish_cli_only_dispatches_the_gated_coordinator(self):
        for ci, succeeds in (("", False), (self.env["TEST_CI"], True)):
            with self.subTest(ci=ci):
                result = subprocess.run(
                    ["bash", "scripts/release.sh", "--publish", "--yes"],
                    cwd=self.root,
                    env={**self.env, "TEST_CI": ci},
                    capture_output=True,
                    text=True,
                    check=False,
                )
                self.assertEqual(result.returncode == 0, succeeds, result.stderr)
                self.assertEqual(self.dispatch.exists(), succeeds)
        self.assertEqual(self.dispatch.read_text(), f"{SHA}\n")


if __name__ == "__main__":
    unittest.main()
