---
name: uvim-release
description: Prepare the next uVim release in mattilaa/uvim, run the GitHub release preparation or package dry-run workflow, and verify CI on the exact candidate commit. Use for uVim release preparation, release readiness checks, or explicitly requested publication.
---

# uVim release

Read `RELEASE_PROCESS.md` and the workflow files in the uVim checkout. Use the existing GitHub Actions workflows and release script. Work on the requested stage and preserve local edits. Use the authenticated GitHub CLI for authorized GitHub writes. Treat preparation, merging, and publication as separate stages.

## Prepare the candidate

1. Confirm the repository is `mattilaa/uvim`. Read the current GitHub `main` SHA, its `version.txt`, the latest published version, and any open release branch or PR. Reuse an existing preparation for the requested version. The coordinator's preparation operation defaults to the next minor version, `X.(Y+1).0`.
2. When asked to prepare the next minor release, dispatch the coordinator using the full current `main` SHA.

   ```sh
   repo=mattilaa/uvim
   sha=$(gh api "repos/$repo/git/ref/heads/main" --jq .object.sha)
   gh workflow run release-coordinator.yml --repo "$repo" --ref main \
     -f operation=prepare -f expected_sha="$sha"
   ```

   Capture the run ID returned by GitHub. Verify the run used that SHA, wait for completion, and verify the resulting `release/vX.Y.0` branch. For a different requested version, use `scripts/release.sh --bump VERSION` on an isolated release branch as described in the release process.
3. Populate the release's README notes from verified changes since the previous published tag. Date the heading and run `scripts/release.sh --check-notes VERSION`. Use a bulleted commit body as described in `.github/skills/uvim-commit/SKILL.md`. Push and open or update the preparation PR when authorized. The coordinator's branch push uses `GITHUB_TOKEN`, so look for PR CI or the run from the authorized notes push. [GitHub token triggers](https://docs.github.com/en/actions/concepts/security/github_token)

## Run and verify GitHub Actions

- `ci.yml` runs on pushes and pull requests. Check the preparation PR while it is open. After merging, read the new `main` SHA and find its exact push run. GitHub may rebase a feature branch in CI, so release verification always uses the push run on `main`.

  ```sh
  gh run list --repo "$repo" --workflow ci.yml --branch main --event push \
    --commit "$sha" --limit 1 --json databaseId,headSha,status,conclusion,url
  ```

- When asked to run the release builds without publishing, dispatch **Portable release binaries** on the candidate branch. Use the version read from that ref and verify the resulting run's `headSha` matches the candidate. A manual dispatch produces GitHub Actions artifacts.

  ```sh
  gh workflow run package-release.yml --repo "$repo" --ref "$ref" \
    -f release_tag="v$version" -f profile=full
  ```

- Monitor the identified run with `gh run watch RUN_ID --repo "$repo" --exit-status` or poll `gh run view` until it completes. Confirm success through GitHub and inspect failed job logs with `gh run view RUN_ID --log-failed`. Fix an in-scope source failure before checking a replacement SHA. Retry failed jobs on the same SHA for a recoverable runner or network failure. Report a blocker if a required run cannot be started or verified.

## Publish when requested

Recheck the current `main` SHA, the matching dated notes, and its successful `ci.yml` push run. Use the `publish` operation of `release-coordinator.yml` with that full SHA. The coordinator validates the gate, builds packages, and publishes the tag and release. Verify the tag targets the tested SHA and the expected packages, installers, and checksums are present.

Report the version, candidate SHA, PR or branch, workflow links, and observed outcomes. Report a pending merge or approval as the boundary of the completed stage.
