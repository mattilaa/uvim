---
name: uvim-readme-demo
description: Add, replace, or re-record the uVim feature demo GIFs in the README, then merge the branch into main after CI passes. Use when asked to change a README demo or GIF.
---

# Record and ship a README demo

This skill is only for README demos. A demo branch may change only:

- the feature demos section of `README.md`
- `docs/demos/`
- `scripts/generate_readme_demo.py` and `scripts/requirements-readme-demo.txt`

Anything else, including editor source, tests, workflows, and skills, belongs
on its own branch and is not merged by this skill.

1. Create or reuse a branch with the [feature-branch skill](../feature-branch/SKILL.md).
2. Build the current source in a temporary directory outside the repository, so
   the welcome screen shows the version in `version.txt`. Install
   `scripts/requirements-readme-demo.txt` in a virtual environment there.
3. Add or change the demo in `scripts/generate_readme_demo.py`. Drive a real
   editor session and wait for expected text at each step. Prefer features that
   stand out from Vim and Neovim, and keep claims about other editors accurate.
   Use invented projects. Git demos run only in the throwaway repository that
   `create_git_project` builds, never in a real one.
4. Record with
   `python scripts/generate_readme_demo.py --binary BUILD/uvim --demo NAME`.
   Look at sampled frames of each GIF for clipped text, stray messages,
   personal paths, and wrong output. Handle an editor bug that the recording
   exposes as described in [Broken behavior](#broken-behavior).
5. Update the matching README section and image alt text. Remove a replaced GIF
   and its recorder function, and check for leftover references.
6. Commit with the [commit skill](../uvim-commit/SKILL.md) and push the branch.
7. Run `git diff --name-only origin/main...HEAD` and check the `README.md` diff.
   If anything is outside the list above, stop and report it without merging.
8. Merge the branch with the [merge skill](../uvim-merge-branch/SKILL.md), which
   waits for CI on the exact pushed commit. A request to change a demo through
   this skill includes that merge unless the maintainer asks to review first.
   Stop and report if CI fails. Do not create tags or releases.

## Broken behavior

1. Search open and closed issues with `gh issue list --state all --search`.
   Reuse a matching issue. Otherwise create one with `gh issue create` that
   gives the version, steps, expected result, and actual result. Leave out
   personal paths, names, and private project details.
2. Fix it on a separate `fix/<short-name>` branch from `origin/main`, with a
   test. Put `Fixes #N` in the commit body. Leave the issue open and report it
   when the fix is too large or needs a maintainer decision.
3. Merge the fix with the [merge skill](../uvim-merge-branch/SKILL.md) after CI
   passes. Confirm that the issue closed, or close it with
   `gh issue close N --comment` naming the merge commit. Never close an issue
   before its fix is on `main`.
4. If the demo depends on the fix, merge the fix first, then update the demo
   branch from `main` and record again.
