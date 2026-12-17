# Release process

How uVim versions are numbered, how a release is prepared and published, and
what to do when something goes wrong. The steps are automated by
[`scripts/release.sh`](scripts/release.sh); every step that changes something
asks first (`-y` answers yes).

## Release checklist

Use this checklist each time you publish a release. Run commands from the
repository root in Bash (macOS/Linux, or Git Bash on Windows). You need Git,
the GitHub CLI (`gh`), and the project's build dependencies installed.

1. **Check access and your working tree.**

   ```sh
   gh auth status
   git status --short
   git fetch origin --tags
   ```

   If GitHub CLI authentication is missing, run `gh auth login`. Commit or
   stash any working-tree changes before continuing.

2. **Bring the prepared release into `main`.** For v0.3.3:

   ```sh
   git switch main
   git pull --ff-only origin main
   git merge --no-ff origin/release/v0.3.3
   ```

   Replace `origin/release/v0.3.3` with the branch for the release you are
   making. If all release changes are already on `main`, skip the merge.
   If there are merge conflicts, resolve and commit them before continuing.

3. **Check the version, release notes, build and tests.**

   ```sh
   cat version.txt
   scripts/release.sh --check-notes
   cmake -S . -B build -DUVIM_BUILD_TESTS=ON
   cmake --build build --parallel 4
   ctest --test-dir build --output-on-failure --parallel 4
   ```

   For v0.3.3, `version.txt` must contain `0.3.3`, and `README.md` must have
   finished notes under `### v0.3.3`. Do not bump an already prepared version.
   For a new version, follow [Versions](#versions) and
   [Releasing](#releasing) below. Fix any failed checks before continuing.

4. **Push `main` and publish.**

   ```sh
   git push origin main
   scripts/release.sh --publish
   ```

   Date the notes before merging the preparation PR. Wait for successful
   [CI](https://github.com/mattilaa/uvim/actions/workflows/ci.yml) on the
   exact `main` commit, then confirm dispatching the release coordinator.
   Follow the publish run in [GitHub Actions](https://github.com/mattilaa/uvim/actions/workflows/release-coordinator.yml).

5. **Verify the published release.** Open
   [Releases](https://github.com/mattilaa/uvim/releases) and confirm the version,
   release notes, ZIP archives, installers and `.sha256` files are present.
   Follow [Checking a release](#checking-a-release) below to verify a download.
   If a package build fails, use [Dry runs, re-runs and fixes](#dry-runs-re-runs-and-fixes).

## Publish with the Codex release agent

Ask Codex to use the `uvim_release_publisher` agent and the
[`uvim-release` skill](.agents/skills/uvim-release/SKILL.md) to publish the next
uVim release. An ordinary release increments the patch version. Ask for a
major release to increment the major version and reset minor and patch to zero.

The agent prepares `feature/release_X.Y.Z`, finishes the release notes, and
watches GitHub CI on the release branch. After the PR merges, it verifies CI
on the exact `main` commit and dispatches the release coordinator. GitHub
Actions builds the packages, creates the annotated tag, and publishes the
release with the version's README notes in the GitHub Release description.

## GitHub release coordinator

Select **uVim Release Coordinator** in the GitHub Copilot agent picker. It
uses repository skills to plan the minor version, supervise CI, and verify
publication. The agent has read-only tools. A maintainer starts each
write operation from **Actions → uVim release coordinator → Run workflow**.

1. Run on `main` with operation `prepare` and the full current `main` commit
   SHA. The workflow creates `release/vX.Y.0` with a one-minor bump. Use the
   compare link in the run summary to open a PR. The version commit uses
   the repository's [bulleted commit format](.agents/skills/uvim-commit/SKILL.md).
2. Finish and date the new release notes, then merge the PR. Ask the agent
   to watch the `ci.yml` push run for the resulting `main` SHA.
3. After that exact CI run succeeds, run operation `publish` on `main` with
   the verified SHA. The workflow checks CI and notes again, builds the
   release packages, and creates the matching annotated tag and release.
   Reruns reuse a tag on the same SHA and retain previously uploaded assets.

The verification job has read access to Actions and repository contents.
The version branch job and the release job have separate, job-scoped
contents write access through `GITHUB_TOKEN`. The coordinator uses no
personal access token or release secret.

## Where to look on GitHub

- [CI](https://github.com/mattilaa/uvim/actions/workflows/ci.yml): tests and
  builds that must pass before tagging.
- [uVim release coordinator](https://github.com/mattilaa/uvim/actions/workflows/release-coordinator.yml)
  verifies the candidate and runs the release package builds.
- [Portable release binaries](https://github.com/mattilaa/uvim/actions/workflows/package-release.yml)
  provides manual dry runs.
- [Releases](https://github.com/mattilaa/uvim/releases): published notes and
  downloadable packages.

## Versions

The release version lives in one place: [`version.txt`](version.txt) in the
repository root, as `MAJOR.MINOR.PATCH`. CMake reads it (and reconfigures when
it changes), and `uvim --version` prints it with the local build number:

```text
uvim 0.3.3 (build 12)
```

The build number is a per-build-directory counter and is never part of a
release. Release tags are `vMAJOR.MINOR.PATCH` and must match `version.txt`;
the `uvim_version` test and the release scripts check it.

After publishing, use `scripts/release.sh --bump patch` when you are ready
to start the next patch version and its `(unreleased)` notes.

## Release notes

Release notes are the `## Release notes` section of
[`README.md`](README.md#release-notes), one `### vX.Y.Z (date)` section per
release, newest first. The release workflow publishes the section of the
released version as the GitHub Release text (README links are made absolute).

Add notes while features are merged, grouped as *New*, *Improved*, *Fixed*,
*Platforms and installation* and *Development*. A section is finished when it
has no `TODO` left:

```sh
scripts/release.sh --check-notes        # the version in version.txt
scripts/release.sh --check-notes 0.3.3
```

## Releasing

1. **Version.** If `main` is not on the version to release yet:

   ```sh
   scripts/release.sh --bump            # shows the current version and the
                                        # latest release, asks for the new one
   scripts/release.sh --bump minor      # or major / patch / 0.4.0
   ```

   It refuses a version that is not higher than the current one and the latest
   release, updates `version.txt` and the version examples in the docs and
   scripts (not the release-notes history), adds a
   `### vX.Y.Z (unreleased)` stub with a `TODO` and commits "Version X.Y.Z".

2. **Notes.** Replace the `TODO` with the release notes, date the heading,
   and commit.

3. **Main.** Branches are rebased onto `main` before they are merged
   (`git rebase main`, tests, `git push --force-with-lease`, then
   `git merge --no-ff`). The release is made from `main`.

4. **Publish.**

   ```sh
   scripts/release.sh --publish
   ```

   The script checks for clean, current `main`, finished and dated notes, and
   successful push CI on the exact SHA. It then dispatches the
   [release coordinator](.github/workflows/release-coordinator.yml), which
   repeats the gate and builds packages for every supported target. After
   verifying all checksums, the workflow creates the annotated tag and publishes
   the GitHub Release with its assets.

   | Target         | Assets                                                         |
   |----------------|----------------------------------------------------------------|
   | Linux x86_64   | `uvim-vX.Y.Z-linux-x86_64.zip` (static)                        |
   | Linux arm64    | `uvim-vX.Y.Z-linux-arm64.zip` (static)                         |
   | macOS arm64    | `uvim-vX.Y.Z-macos-arm64.zip`, `uvim-vX.Y.Z-macos-arm64.pkg`   |
   | Windows x86_64 | `uvim-vX.Y.Z-windows-x86_64.zip`, `…-windows-x86_64-setup.exe` |

## Checking a release

Download an asset and its checksum from the release page:

```sh
shasum -a 256 -c uvim-v0.3.3-macos-arm64.zip.sha256
unzip uvim-v0.3.3-macos-arm64.zip
./uvim-v0.3.3-macos-arm64/uvim --version      # uvim 0.3.3 (build 1)
```

The macOS `.pkg` and the Windows installer are unsigned: macOS asks for
approval in **System Settings › Privacy & Security**, Windows SmartScreen
needs **More info › Run anyway**.

## npm package

After publishing the GitHub Release, the coordinator starts the
[Publish npm package](.github/workflows/publish-npm.yml) workflow, which
repackages the binaries as `@mla78/uvim` (npmjs.com) or `@mattilaa/uvim` (GitHub
Packages) and one package per platform, so npm downloads only the matching
binary. The repository variable
`NPM_REGISTRY` selects `github`, `npmjs`, or `both`; when it is unset, the run
only builds and tests the package. First-time setup and recovery are in the
[`uvim-publish-npm` skill](.agents/skills/uvim-publish-npm/SKILL.md).

To start it by hand:

```sh
gh workflow run publish-npm.yml --ref main \
  -f release_tag=vX.Y.Z -f registry=none      # or github, npmjs, both
```

## Without the script

From a clean checkout of the verified commit on `main`, dispatch the same
coordinator workflow:

```sh
gh workflow run release-coordinator.yml --ref main \
  -f operation=publish -f expected_sha="$(git rev-parse HEAD)"
```

## Dry runs, re-runs and fixes

- **Dry run.** In GitHub, **Actions › Portable release binaries › Run
  workflow** builds archives and installers for the selected ref and version.
  The results are available as workflow artifacts.
- **Failed publish.** Rerun the failed job from the coordinator run. It can
  reuse the matching tag and fill missing assets in a draft release.
- **Broken published package.** Fix it on `main` and publish a new patch release.

## CI

CI runs on every push: Debug builds with the unit and Robot tests (Linux,
macOS, macOS with ASan/UBSan, Windows) and Release builds of every target.
New pushes to `main` cancel its older CI run. Other branches queue runs
independently, so a push to another branch cannot cancel a main run. Branch
push runs rebase their temporary CI checkout onto current `main` by default;
set the repository Actions variable `CI_REBASE_BRANCHES` to `false` to opt
out. Every build and test job uses the same prepared source snapshot, and
remote branch history stays unchanged. A release should only be published
from a commit whose CI passed. The release coordinator enforces this check.
