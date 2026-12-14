---
name: uvim-commit
description: Draft or create uVim Git commits with a concise imperative subject and a bulleted body. Use when preparing a commit message or committing uVim changes.
---

# Write a bulleted commit

Read the [shared uVim commit-message instructions](../../../.github/skills/uvim-commit/SKILL.md). Review the intended diff and use a subject, a blank line, and one `- ` bullet per distinct change, including for a single change. When creating the commit, check the staged diff and verify the resulting message.

Before creating a commit that includes C or C++ changes, apply the [uvim-clang-format skill](../uvim-clang-format/SKILL.md) and review the formatted staged diff.
