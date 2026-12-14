---
name: uvim-clang-format
description: Run clang-format with uVim's repository style on C and C++ changes before committing. Use when preparing a commit that includes C or C++ code, headers, or source templates.
---

# Format before committing

Read the [shared uVim formatting instructions](../../../.github/skills/uvim-clang-format/SKILL.md).

- Start with the intended commit diff. Use `git diff --cached --unified=0` for staged changes. Skip clang-format when the commit contains no C or C++ changes.
- Preview and apply `clang-format --style=file` to the edited line ranges in existing files and to the full contents of new files. Follow the shared template guidance for generated sources.
- If a file also has unstaged edits, format the staged version separately and stage only the intended formatting changes. Review the staged diff and run `git diff --cached --check` before committing.
