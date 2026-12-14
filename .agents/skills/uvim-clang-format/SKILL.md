---
name: uvim-clang-format
description: Apply the repository's .clang-format when creating or modifying uVim C or C++ source files, headers, or source templates.
---

# Format C and C++ edits

Check the intended changes before formatting. Use
`git diff --cached --unified=0` for staged changes. Skip clang-format when
the changes contain no C or C++ source, headers, or templates.

Use [the repository's .clang-format](../../../.clang-format) through
`clang-format --style=file`. For existing files, use one-based line ranges for
the changes you made. Preview the formatter output and check that it stays
within the intended code and any adjacent syntax it needs to align.

```sh
clang-format --style=file --lines=10:18 --lines=42:46 path/to/file.cpp
clang-format -i --style=file --lines=10:18 --lines=42:46 path/to/file.cpp
```

Replace the example ranges with the actual edited lines. Format new C or C++
files in full. For templates such as `.cpp.in`, format a rendered copy on
stdin with `--assume-filename` set to its source path in the repository
without the `.in` suffix. Preserve the generator placeholders when applying
edits back to the template.

Review the resulting diff. Keep pre-existing edits and unrelated formatting
outside the patch. If the formatter is unavailable or rejects the repo
configuration, follow the surrounding style and report the skipped check.

When a file also has unstaged edits, format the staged version separately and
stage only the intended formatting changes. Review the staged diff and run
`git diff --cached --check` before committing.
