---
name: prepare-release-pr
description: The shared uVim pre-release workflow - preflight, rebase onto main, version check, release notes, documentation, full build and tests, commit and push, then open the pull request only when every test passes, pre-review it, and stop when it is ready for the owner's final review. Used by the release-pr, release-major, release-minor and release-patch agents.
argument-hint: "[branch]"
---

# Prepare the release pull request

The goal is an open PR into `main` that is green, pre-reviewed and **ready for
the owner's final review**. This workflow never merges, tags, publishes or
dispatches the release coordinator; merging belongs to the `release` agent
after the owner approves.

All commits and pushes go through the `commit-push` skill — no Claude/AI
attribution in commit messages or the PR body. Read `RELEASE_PROCESS.md` if
anything below is unclear.

## 1. Preflight

```sh
gh auth status
git status --short
git fetch origin --tags --prune
git branch --show-current
cat version.txt
git tag --list 'v[0-9]*' --sort=-v:refname | head -n 1
```

- `gh` not authenticated → stop and tell the user to run `! gh auth login`.
- On `main` → create `release/vX.Y.Z` (the version being released) from
  `origin/main` and switch to it; for a feature branch the user names, use
  that branch.
- Dirty tree → show the changes and ask whether to commit them (via
  `commit-push`) or stop.

## 2. Rebase onto main

```sh
git rebase origin/main
```

Resolve conflicts only when the resolution is clear from the code; otherwise
`git rebase --abort` and report the conflicting files.

## 3. Version

`version.txt` must be higher than the latest `v*` tag. The calling agent
says which bump applies (`version-major`, `version-minor` or `version-patch`
skill). If none was given and the version is not ahead of the latest tag,
ask the user which kind of release this is. Never bump an already prepared
version twice.

## 4. Release notes

```sh
scripts/release.sh --check-notes
```

If the notes are missing or contain `TODO`, write them with the
`release-notes` skill (commits from the previous release tag to `HEAD`).
Leave the heading `(unreleased)` unless the user has confirmed the release
date; the owner dates it during final review. Commit the notes via
`commit-push`.

## 5. Documentation

Run the `write-docs` skill for the branch's user-visible changes so
`README.md`, `docs/wiki` and the in-editor help match the code. Commit
documentation separately via `commit-push` (`Document …`).

## 6. Build and test — all must pass before the PR

```sh
cmake -S . -B build -DUVIM_BUILD_TESTS=ON
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure --parallel 4
```

Use a fixed `--parallel 4` (unbounded builds exhaust memory). Rerun one test
with `ctest --test-dir build -R <name> --output-on-failure`. Check changed
C/C++ files against `.clang-format`.

If a failure is caused by the branch and the fix is small and clear, fix it,
rerun the failing test and then the full suite, and commit the fix separately.
Otherwise stop and report the failing tests and output. Never skip, disable or
weaken tests. **Do not open or update the PR until the full suite passes.**

## 7. Push and open the PR

Push via `commit-push` (`--force-with-lease` after the rebase). Then use the
`pull-request` skill in **open** mode: it opens or updates the PR, waits for
CI and runs the automated pre-review (`pr-review`).

- **CI fails** → read `gh run view <run-id> --log-failed`, fix as in step 6,
  commit, push, rerun the `pull-request` skill.
- **Pre-review requests changes** → fix the blocking findings, commit, push,
  rerun the `pull-request` skill so the new head is reviewed.
- Stop after two unsuccessful fix rounds and report.

## 8. Stop — ready for final review

Stop when CI is green and the pre-review approved the current head. Report:

- PR URL, branch, version, head SHA
- local test result and CI status
- the pre-review comment URL and any non-blocking suggestions
- what the owner should check: the diff, the release notes (and the date to
  set if still `(unreleased)`), the documentation changes
- next step: review the PR and comment `/approve` on it (or ask for
  changes), then ask the `release` agent to merge it.
