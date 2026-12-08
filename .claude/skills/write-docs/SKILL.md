---
name: write-docs
description: Write or update uVim user documentation - README.md, the docs/wiki pages and the in-editor help - so it matches the user-visible changes on the current branch. Use before opening a pull request, after adding or changing a feature, command, option, key, build profile or platform, or when the user asks for documentation.
argument-hint: "[feature or range, default origin/main..HEAD]"
allowed-tools: Bash(git *) Read Edit Write Grep Glob
---

# Write uVim documentation

Documentation describes how to use uVim today. Release notes (the
`release-notes` skill) describe what changed; this skill keeps the reference
documentation in step with the code.

## 1. Find what needs documenting

```sh
git log --no-merges --format='--- %h%n%s%n%b' origin/main..HEAD
git diff --stat origin/main..HEAD
```

From the commits and diffs, list every **user-visible** change: new or
changed `:` commands, command-line flags (`src/main.cpp`), keys, options
(`:set …`, `uvim-config` build options and presets), views/modes, platforms,
installation and build steps. Internal refactors and tests need no docs.

For each item, search for existing coverage before writing:

```sh
grep -rn "<command or flag>" README.md docs/wiki src/*help*
```

## 2. Where documentation lives

| What | Where |
|------|-------|
| Overview, install, build profiles, platforms, feature sections | `README.md` (one `##` section per feature area) |
| Longer feature guides | `docs/wiki/*.md`, indexed in `docs/wiki/Home.md` |
| In-editor help and command reference | `src/help_mode.cpp`, `src/editor_execution_help_command.cpp`, `src/editor_view_help.cpp` and related `*help*` files |
| Release process | `RELEASE_PROCESS.md` |
| Generated API docs | Doxygen (`Doxyfile`, `docs/*.dox`) — usually untouched |

Do not edit the `## Release notes` section of `README.md` here; that is the
`release-notes` skill's job.

## 3. Write

- **Update before adding**: extend the existing section for the feature.
  Add a new `##` section only for a new feature area, and then also add it to
  the `## Contents` list near the top of `README.md` (GitHub anchor: lowercase,
  spaces → `-`, punctuation dropped). A new wiki page goes into
  `docs/wiki/Home.md` with a one-line description.
- **Style** (match the surrounding text): plain, present-tense, second person
  ("Use `uvim --sessions` to …"). Commands, flags, options, paths and file
  names in backticks; keys in plain text (Shift-H, Ctrl+T). Wrap prose at
  about 76–80 columns. Use fenced code blocks with a language (`sh`, `text`)
  for examples, and tables for option or key lists.
- **Accuracy**: every command, flag, default and path must match the code —
  read the implementation rather than the commit message when in doubt.
  Mention build-option or platform limits ("available when the X build option
  is enabled", "not on Windows").
- **In-editor help** is C++: keep entries consistent with the README, follow
  `.clang-format`, and run the tests that cover help text (search `tests/`
  for the command name).
- Remove or correct documentation for anything the branch removed or renamed.

## 4. Check

```sh
git diff --stat
grep -n "](#" README.md | head -50    # spot-check new Contents anchors
```

Check that relative links in changed files point to existing files. If C++
help changed, build and run the relevant tests.

## 5. Hand back

Summarize which files and sections were added or changed. Commit only when
asked or when running inside a release agent, using the `commit-push` skill
with a subject such as `Document <feature>`.
