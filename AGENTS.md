# Feature branches

When asked to implement a new feature, use the
[`feature-branch` skill](.agents/skills/feature-branch/SKILL.md) before editing.
Create or reuse a `feature/<feature-name>` branch for that work unless the user
specifies a different branch.

## Commit messages

Use the [`uvim-commit` skill](.agents/skills/uvim-commit/SKILL.md) when
drafting or creating a commit. Write a short imperative subject, a blank
line, and a bulleted body.

Before committing C or C++ changes, apply the
[`uvim-clang-format` skill](.agents/skills/uvim-clang-format/SKILL.md) and
review the formatted staged diff.
