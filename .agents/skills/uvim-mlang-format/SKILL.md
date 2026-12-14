---
name: uvim-mlang-format
description: Format changed uVim MLang source and .mla.in templates using mlang-format and the project's .mlang-format settings.
---

# Format MLang edits

Run `mlang-format` once per changed `.mla` file. Pass the absolute project root
and source path so style lookup uses the nearest `.mlang-format` within the
project. The formatter's defaults apply when the project has no style file.

```sh
root="$(git rev-parse --show-toplevel)"
file="$root/path/to/file.mla"
mlang-format --root "$root" --style file "$file"
mlang-format -i --root "$root" --style file "$file"
```

The first command previews the whole file. Apply in place when the changes are
in scope. If the preview also rewrites unrelated code, carry over only the
formatting needed for the current edit.

For `.mla.in` templates, render a temporary `.mla` copy first. The debugger
fixtures use `render("mlang", threads, iterations, interval_ms)` in
`scripts/create_debugger_examples.py`. Pass `--assume-filename` with the
absolute template path minus `.in` to keep style lookup in the project.
Apply the intended formatting to the template while preserving its
substitution tokens.

Review the final diff. If `mlang-format` is unavailable, follow the local style
and report which formatting check was skipped.
