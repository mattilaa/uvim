---
name: uvim-release-check
description: Supervise uVim release readiness and verify all required GitHub CI builds and tests on the exact main commit.
---

# Verify the release candidate

1. Record the full current `main` SHA, its `version.txt` value, and the matching dated release-notes section in `README.md`. Check that the section has real notes and no TODO.
2. Find the newest `ci.yml` run for a `push` to `main` with that exact head SHA. With an authorized GitHub CLI session, use `gh run list --workflow ci.yml --branch main --event push --commit SHA --limit 1`. In GitHub Copilot, use the read-only Actions tools. A PR run or an older commit's run is insufficient. Monitor that run to completion and verify the required build, test, and artifact jobs succeeded. Windows CI intentionally skips the Robot step.
3. If a run is missing, cancelled, or fails, report the blocking job and run link. Wait for an in-progress run when the session supports it. After any fix or change to `main`, capture the new SHA and verify again.

Report the version, exact SHA, CI run URL, and conclusion. Pass that evidence to [the publishing skill](../uvim-publish-release/SKILL.md) only when the workflow succeeded on current `main`.
