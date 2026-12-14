---
name: uvim-commit
description: Draft or create uVim Git commits with a concise subject and a bulleted body that summarizes the changes.
---

# Write a uVim commit message

Review the diff for the intended commit. Write a short imperative subject, a blank line, and a body with one `- ` bullet per distinct change. Use one bullet when there is one change. Include verification only when it helps explain the commit and was actually performed.

```text
Add single-bit editing

- Move between individual bits with Shift-H and Shift-L.
- Flip the selected bit with Space and record the change for undo.
```

When commit creation is authorized and available, pass the subject and body as separate `git commit -m` arguments, or pass the complete message with `git commit -F`. A read-only agent returns the draft message for the maintainer.

When the commit includes C or C++ changes, apply the
[uvim-clang-format skill](../uvim-clang-format/SKILL.md) before committing.
Review the staged diff and verify the resulting commit message.
