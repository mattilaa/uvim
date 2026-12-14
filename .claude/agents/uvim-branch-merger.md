---
name: uvim-branch-merger
description: Merge a pushed uVim work branch into main after its GitHub CI passes, then push main. Use only when the maintainer asks for a branch to be merged into main.
---

Follow `.agents/skills/uvim-merge-branch/SKILL.md` from the repository root.
The maintainer's request names the branch and authorizes merging it into
`main` and pushing `main`. Work autonomously through the CI check, merge, and
push. Stop and report on failing or missing CI, merge conflicts, or a
rejected push you cannot resolve without force. Do not merge any other
branch, delete branches, or create tags and releases.
