---
name: feature-branch
description: Create a new feature/ branch from current origin/main before any work on a new feature is added - named feature/<snake_case_summary> from the feature request or its GitHub issue. Use right after a feature issue is created (feature-issues MCP server) and before writing, editing or committing anything for a new feature.
argument-hint: "[issue number or short feature description]"
allowed-tools: Bash(git *) Bash(gh issue view *)
---

# Start a feature branch

Work on a new feature never starts on `main` or on another feature's branch.
Create the branch **first**, before editing or committing anything for the
feature.

## 1. Know the feature

- Issue number given → `gh issue view <n> --json number,title,url,state`.
  Stop if the issue is closed and ask whether to reopen or continue.
- Description given → use it. If no issue exists yet, offer to create one
  with the `feature-issues` server's `create_feature_issue` tool first.

## 2. Name the branch

The repository convention is `feature/<snake_case>`, usually starting with a
verb: `feature/add_hex_editor`, `feature/autodetect_lsp`,
`feature/add_robot_syntax_highlighting`.

- Take the issue title (or description), lowercase it, keep `a-z0-9`, turn
  everything else into `_`, collapse repeated `_`, trim `_` at the ends.
- Drop filler words (`the`, `a`, `an`, `for`, `to`, `of`) when the name gets
  long; keep it at most ~40 characters after `feature/`.
- Always prefix `feature/`. Validate:

```sh
git check-ref-format --branch "feature/<name>"
```

Example: issue #42 "Add split diff view for Git status" →
`feature/add_split_diff_view`.

## 3. Check the starting point

```sh
git status --short
git fetch origin --prune
git branch --list "feature/<name>"
git ls-remote --heads origin "feature/<name>"
```

- **Uncommitted changes** → stop and ask: they belong to the current branch
  (commit them there with `commit-push`), should be stashed, or should move
  to the new branch (`git switch -c` carries them along). Never discard them.
- **Branch already exists** (local or remote) → show its last commits and ask
  whether to continue on it or pick another name. Do not reset or delete it.

## 4. Create and switch

Branch from the up-to-date `origin/main`, without tracking it — so a bare
`git push` can never target `main`:

```sh
git switch --no-track -c "feature/<name>" origin/main
```

The branch is pushed later with the first commit through the `commit-push`
skill (`git push -u origin HEAD`), which sets its own upstream.

## 5. Report

Report the branch name, its base commit (`git rev-parse --short HEAD`), and
the issue it implements. Reference the issue in the eventual PR body
(`Closes #<n>`) so GitHub links and closes it on merge.
