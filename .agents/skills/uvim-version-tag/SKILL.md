---
name: uvim-version-tag
description: Prepare the next minor uVim version and identify the annotated Git tag for the tested release commit.
---

# Prepare the next minor version

Read [the release process](../../../RELEASE_PROCESS.md). Check `version.txt`, the latest release tags, and any open release preparation branch or PR. Reuse an already prepared target for the same request. A minor bump transforms `X.Y.Z` into `X.(Y+1).0`, and the matching tag is `vX.(Y+1).0`.

On GitHub, have a maintainer run **uVim release coordinator** with operation `prepare` and the full current `main` commit SHA. The workflow runs `scripts/release.sh --bump minor --yes` on that commit and pushes a new `release/vX.Y.0` branch. Open a PR from that branch to `main`, replace the release-note TODO with verified changes, and use a dated release heading. For an authorized local preparation, run the same bump command on a clean release branch.

The bump script writes a bulleted commit body. Use [the commit-message skill](../uvim-commit/SKILL.md) for the release notes commit and any other commits that prepare this release.

After the PR merges, record the version and the full resulting `main` SHA for [CI verification](../uvim-release-check/SKILL.md). The [publish stage](../uvim-publish-release/SKILL.md) creates the annotated tag on that exact commit after verification and package builds. An existing tag for the same commit can be reused on retry. A tag pointing elsewhere blocks the release.
