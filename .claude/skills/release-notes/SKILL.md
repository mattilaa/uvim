---
name: release-notes
description: Write uVim release notes for the forthcoming version from the commit messages between the previous release tag and HEAD, and put them in README.md under "## Release notes". Use when preparing a release, when scripts/release.sh --check-notes reports TODO or missing notes, or when the user asks for release notes or a changelog.
argument-hint: "[version, e.g. 0.3.7] [--from vX.Y.Z]"
allowed-tools: Bash(git *) Bash(scripts/release.sh --check-notes*) Bash(cat *)
---

# Write release notes from commit messages

Release notes are user-facing summaries, not a commit list. Read the commits,
then describe what changed for someone using uVim.

## 1. Determine the range

```sh
git fetch origin --tags
cat version.txt                                   # forthcoming version
git tag --list 'v*' --sort=-v:refname | head -5   # previous releases
```

- **Forthcoming version**: the argument if given, else `version.txt`.
- **Previous release**: `--from` if given, else the highest `vX.Y.Z` tag lower
  than the forthcoming version. Only tags are releases — a version that was
  never tagged (e.g. 0.3.4) was a development version, and its changes belong
  to the next release.
- **End**: `HEAD` (the release branch tip), unless the user names another ref.

If the forthcoming version is not higher than the previous tag, stop and ask:
the version probably has not been bumped yet (`scripts/release.sh --bump`).

## 2. Collect the commits

```sh
git log vPREV..HEAD --no-merges --reverse --format='--- %h%n%s%n%b'
git log vPREV..HEAD --merges --format='%h %s'      # feature branches merged
git diff --stat vPREV..HEAD | tail -1               # size of the release
```

Commit messages use a subject plus `- ` bullets
(`.github/skills/uvim-commit/SKILL.md`); the bullets carry most of the detail.
When a commit is unclear, read its diff (`git show --stat <hash>`, then the
relevant files) rather than guessing. Docs in `docs/` and `README.md` changes
in the range give the user-facing names of commands and options.

## 3. Turn commits into notes

Skip commits with no user-visible or developer-relevant effect:
`Version X.Y.Z`, `Write the … release notes`, `Prepare uVim vX.Y.Z`, merge
commits, formatting-only changes, and fixups of work that is new in this same
release (a bug introduced and fixed between the two tags is not a "Fixed"
item; fold it into the feature).

Group the rest under these `####` headings, in this order, omitting empty ones:

1. `#### New and improved` — new features and improvements to existing ones.
2. `#### Fixed` — bugs that existed in the previous release.
3. `#### Platforms and installation` — packaging, installers, supported
   targets, build profiles/options that affect users installing uVim.
4. `#### Development` — CI, tests, tooling, release process, code formatting.

Writing style — match the previous section in `README.md`:

- One `- ` bullet per feature or theme, combining related commits; usually
  2–8 bullets per heading.
- Lead with what the user can now do, in plain present tense ("Edit raw bytes
  with `:hex` …", "Highlight Mlang standard concepts …").
- Name commands, options, flags and keys in backticks (`:asm`, `--hex`,
  `:set nomarkdownrender`); keys like Shift-H and Ctrl+T in plain text.
- Wrap lines at about 76 columns, continuation lines indented two spaces.
- No commit hashes, author names, issue noise or AI attribution.

## 4. Put the notes in README.md

The `## Release notes` section of `README.md` holds one `### vX.Y.Z (date)`
section per release, newest first.

- If a `### vX.Y.Z (unreleased)` stub for the forthcoming version exists
  (created by `scripts/release.sh --bump`, containing a `TODO` line), replace
  its body and keep the heading.
- If there is no section for the version, insert
  `### vX.Y.Z (unreleased)` directly below `## Release notes`.
- If the section is already written, merge new items into it instead of
  overwriting what the maintainer wrote; show the differences.
- Replace `(unreleased)` with the date `(YYYY-MM-DD)` only when the user
  gives or confirms the release date. The notes must be dated before the
  release PR is merged.
- Never edit sections of earlier releases.

Then check:

```sh
scripts/release.sh --check-notes X.Y.Z
```

## 5. Hand back

Show the user the final section and the commit range used (`vPREV..HEAD`,
number of commits included and skipped). Do not commit unless asked; when
asked, use the `commit-push` skill with a subject like
`Write the uVim X.Y.Z release notes`.
