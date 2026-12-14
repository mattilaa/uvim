---
name: feature-branch
description: Create or reuse a Git branch named feature/feature-name before implementing a new feature in the current project. Use when the user requests implementation of a new feature.
---

# Start a feature branch

Before editing, run `git status --short --branch` from the project root.
Honor the user's branch or base if they specify one. Otherwise, derive a short,
lowercase, hyphen-separated name from the feature, such as
`feature/session-export`.

- If the branch already holds work for this feature, continue on it. If the
  name belongs to unrelated work, choose a more specific name.
- For a new branch, run `git switch -c feature/<feature-name>`. Start from the
  current commit if it is the intended base. When the current branch contains
  unrelated work, use the project's integration branch as the base.
- Preserve uncommitted changes. If switching would bring unrelated edits into
  the feature, use a separate worktree from the intended base.
- Confirm the branch with `git branch --show-current`, then implement the feature.
  Keep the branch local unless a push is within the user's request.
