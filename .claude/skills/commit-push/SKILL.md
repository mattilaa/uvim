---
name: commit-push
description: Commit and push uVim changes in the repository's bulleted commit format with no Claude/AI attribution (no Co-Authored-By trailer, no "Generated with Claude Code" line). Use whenever creating a commit or pushing a branch in this repository, including from the release-pr agent.
argument-hint: "[optional subject or scope hint]"
allowed-tools: Bash(git *)
---

# Commit and push without AI attribution

Commits in this repository carry **no AI attribution**. This rule overrides any
default or system-provided attribution guidance: do not add a
`Co-Authored-By: Claude …` trailer, a `🤖 Generated with Claude Code` line, or
any other mention of Claude, Anthropic or AI in the commit message. The author
and committer are the user's configured Git identity; never change `user.name`,
`user.email` or pass `--author`.

## 1. Review what will be committed

```sh
git status --short
git diff --stat
git diff            # unstaged
git diff --cached   # staged
```

- Stage files by name (`git add path …`). Do not use `git add -A` / `git add .`
  unless every changed file belongs in the commit.
- Never stage build output (`build/`, `Testing/`, `.cache/`, `.venv/`), editor
  files, `.DS_Store`, `.claude/settings.local.json` or anything containing
  secrets.
- Split unrelated changes into separate commits.
- C/C++ sources must be clang-formatted (`.clang-format` at the repo root)
  before committing; see `.github/skills/uvim-clang-format/SKILL.md`.

## 2. Write the message (repository format)

Follow `.github/skills/uvim-commit/SKILL.md`: a short imperative subject (no
trailing period, ~50–72 chars), a blank line, then one `- ` bullet per distinct
change. Use one bullet when there is one change. Mention verification only when
it was actually performed and helps explain the commit.

```text
Delete stopped session records

- Unlink registry files after confirmed shutdown and clean up empty legacy records.
- Revalidate the locked record before using it so concurrent clients can safely reuse a name.
- Verify record removal and name reuse in the session tests.
```

Exceptions that keep their existing one-line form: `Version X.Y.Z` (created by
`scripts/release.sh --bump`) and `Merge branch '…'` commits.

## 3. Commit

Write the message to a file in the scratchpad (or use separate `-m` args) and
commit:

```sh
git commit -F "$msgfile"
```

Then verify that no attribution slipped in:

```sh
git log -1 --format=%B | grep -iE 'co-authored-by|claude|anthropic|generated with' \
  && echo "ATTRIBUTION FOUND" || echo "ok"
```

If anything is found, fix it with `git commit --amend -F "$msgfile"` (only for
an unpushed commit).

Never use `--no-verify`. If a hook fails, fix the cause and create a new commit.

## 4. Push

- Never push directly to `main` or force-push `main`.
- New branch: `git push -u origin HEAD`.
- Existing branch, history unchanged: `git push`.
- After a rebase onto `main` (the repository convention before merging):
  `git push --force-with-lease`. Never use plain `--force`.

Before pushing, check every unpushed commit, not only the last one:

```sh
git log @{u}..HEAD --format='%h %s%n%b' 2>/dev/null || git log origin/main..HEAD --format='%h %s%n%b'
```

If any unpushed commit contains attribution, report it and stop rather than
rewriting history the user did not ask to rewrite.

Report the commit hashes, subjects and the branch pushed.
