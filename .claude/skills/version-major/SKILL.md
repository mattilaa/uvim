---
name: version-major
description: Bump the uVim version to the next major release (0.3.6 → 1.0.0) with scripts/release.sh, from the latest release tag. Use for a major release - incompatible changes: removed or renamed commands, flags or options, changed defaults or config formats that break existing setups.
allowed-tools: Bash(git *) Bash(scripts/release.sh *) Bash(cat *)
---

# Bump to the next major version

A major release is for incompatible changes: removed or renamed commands, flags or options, changed defaults or config formats that break existing setups. Release tags are `vMAJOR.MINOR.PATCH` and the
version lives only in `version.txt`. Bumps are computed from the **latest
release tag**, not from `version.txt`, so an already prepared but unreleased
version is never bumped twice.

## 1. Compute the target

```sh
git fetch origin --tags
git status --short                                  # must be clean
cat version.txt
git tag --list 'v[0-9]*' --sort=-v:refname | head -n 1
```

From the latest tag `vA.B.C` the target is:
`(A+1).0.0`

Compare it with `version.txt`:

- **Equal** — the version is already prepared. Change nothing and report it.
- **`version.txt` lower than the target** — bump (step 2).
- **`version.txt` higher than the target** — a bigger bump is already
  prepared. Stop and ask the user; do not lower the version.

Stop if the working tree is dirty or the current branch is `main` (bumps are
made on a `release/vX.Y.Z` or feature branch, then merged through a PR).

## 2. Bump

```sh
scripts/release.sh --bump <target> -y
```

Pass the explicit target version (e.g. `0.4.0`), not `major`/`minor`/`patch`,
because the script computes those keywords from `version.txt`. The script
refuses a version that is not higher than both `version.txt` and the latest
tag, updates `version.txt` and the version examples in `README.md`,
`RELEASE_PROCESS.md`, `scripts/` and `packaging/` (not the release-notes
history), adds a `### vX.Y.Z (unreleased)` stub with a `TODO`, and commits
`Version X.Y.Z` with a bulleted body and no AI attribution.

## 3. Verify

```sh
cat version.txt
git show --stat HEAD
scripts/release.sh --check-notes || true    # TODO is expected until notes are written
```

Report the old and new version and the commit. Next steps: write the notes
with the `release-notes` skill, then the release PR. Do not push here; pushing
goes through the `commit-push` skill.
