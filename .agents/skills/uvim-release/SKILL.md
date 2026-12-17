---
name: uvim-release
description: Prepare and publish a uVim GitHub release, and its npm package, from a release branch after GitHub CI passes. Use when asked to prepare, publish, or resume a uVim release.
---

# Release uVim on GitHub

Read [the release process](../../../RELEASE_PROCESS.md) for the notes format,
package checklist, and recovery steps. Use an authenticated GitHub CLI for
the uVim repository and verify the push remote points to that repository.
A preparation request ends with the tested PR. A release request covers
the merge, publish dispatch, and verification within the session's permissions.

1. Fetch `origin main` and tags. Read `version.txt` from `origin/main`.
   Given version `X.Y.Z`, choose `X.Y.(Z+1)` by default or
   `(X+1).0.0` for an explicitly requested major release. Honor an explicit
   version. Reuse an existing branch, PR, or merged commit for the requested
   release if it matches the target version. Check for an existing tag and
   release before starting. Confirm which version to use if an in-progress
   release makes the request ambiguous.
2. Start from `origin/main` and create `feature/release_X.Y.Z` using the
   target version. Use a separate worktree when the current checkout contains
   unrelated work. If the branch needs the version bump, run
   `bash scripts/release.sh --bump X.Y.Z --yes` with that version. Complete
   and date its README release notes using changes since the previous release.
   Check them with `bash scripts/release.sh --check-notes X.Y.Z`. Use the
   [bulleted commit format](../uvim-commit/SKILL.md) for the notes commit.
3. Push the release branch and open or reuse its PR to `main`. GitHub runs
   `ci.yml` on push. Find the push run with
   `gh run list --workflow ci.yml --branch "$branch" --event push --commit "$sha"`
   using the pushed branch and its full SHA. Watch the matching run by ID
   with `gh run watch RUN_ID --exit-status`. Fix release-preparation issues
   in scope and verify the new SHA after each push. For a publication
   request, merge the PR after CI succeeds and repository checks are met.
   Use the tested PR head with `gh pr merge --match-head-commit "$sha"`
   and the repository's configured merge method. Wait for the merge if it is
   queued.
4. Fetch `main` and record the full merge SHA from the PR. Confirm it is
   current `origin/main` and has the intended version and notes. Follow the
   [CI verification skill](../uvim-release-check/SKILL.md) to wait for
   successful push CI on that exact commit. If `main` moves, verify that its
   new tip still contains the intended release and wait for successful CI on
   that SHA before publishing.
5. Follow the [publishing skill](../uvim-publish-release/SKILL.md) to dispatch
   `release-coordinator.yml` with `operation=publish` and the verified SHA.
   The workflow rechecks CI, builds the packages, creates the annotated
   tag `vX.Y.Z`, and publishes the GitHub Release. Reuse a matching publish
   run on retry. If the tag points at a different commit, report the conflict
   and stop. Wait for the publish run to finish. Use
   `gh release view vX.Y.Z --json body,isDraft,assets,url` to verify that the
   release is published, its description contains the version's README notes,
   and its assets and checksum files are present.
6. The coordinator then starts `publish-npm.yml` for the same tag, with the
   registry from the repository variable `NPM_REGISTRY` (a dry run when unset).
   Find that run with
   `gh run list --workflow publish-npm.yml --event workflow_dispatch --limit 1`,
   watch it by ID, and verify it with the
   [npm skill](../uvim-publish-npm/SKILL.md). An npm failure does not undo the
   GitHub Release; fix and rerun only the npm workflow. Report the version,
   tagged SHA, CI run, release URL, and npm run with the registries published
   to, or that it was a dry run.
