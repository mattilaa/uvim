---
name: uvim-publish-release
description: Publish or monitor a uVim GitHub Release for a verified main commit using the maintainer-run release coordinator workflow.
---

# Publish and verify the release

Use [the CI verification skill](../uvim-release-check/SKILL.md) to confirm the exact `main` SHA is green. Publish only when the maintainer requests publication for that candidate.

In GitHub Actions, run **uVim release coordinator** on `main` with operation `publish` and that SHA. A read-only Copilot agent gives the maintainer the workflow link and inputs. In a session already authorized to dispatch Actions, the equivalent command is `gh workflow run release-coordinator.yml --ref main -f operation=publish -f expected_sha=SHA`.

The workflow rechecks CI, builds the portable packages, creates or verifies the annotated tag, and publishes the assets. Monitor the dispatched run by run ID and verify the release tag and commit. Check all four archives, both installers, and their `.sha256` files using [the release checklist](../../../RELEASE_PROCESS.md).

Use the workflow run's failed job and logs to diagnose failures. Rerun the failed job for the same verified candidate when appropriate. Leave existing tags and assets intact and report any conflicting tag or asset to a maintainer. Report the release URL, workflow run URL, tag, SHA, and any missing assets.
