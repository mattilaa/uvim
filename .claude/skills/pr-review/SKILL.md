---
name: pr-review
description: Pre-review a uVim GitHub pull request before the owner's final review, and post the result on the PR as an automated review comment with an APPROVED or CHANGES REQUESTED verdict for the exact head commit. Used by the pull-request skill's open mode; also invocable directly with a PR number. Its verdict never replaces the owner's final approval.
argument-hint: "[PR number, default the current branch's PR]"
allowed-tools: Bash(git *) Bash(gh *) Read Grep Glob
---

# Review a pull request

You are the reviewer, not the author. Judge the PR only by its diff, the code
around it and the repository's rules — not by what was intended or said
earlier in the conversation. If you wrote these changes yourself, be stricter,
not more lenient. Do not modify files or push while reviewing.

## 1. Gather the PR

```sh
gh pr view "$pr" --json number,url,title,body,headRefOid,baseRefName,files,commits
gh pr diff "$pr"
gh pr checks "$pr"
```

Record the head SHA; the verdict applies to it only. For context, read the
changed files in full at that commit and the code that calls or is called by
the changed parts.

## 2. Review

Check, in order of importance:

1. **Correctness** — logic errors, edge cases, off-by-one, null/empty input,
   error handling, resource leaks, undefined behavior, races (sessions,
   servers and background work run concurrently), platform differences
   (Linux, macOS, Windows paths and line endings).
2. **Tests** — behavior changes are covered by unit tests (`tests/`) or Robot
   Framework tests; no tests skipped, disabled or weakened. CI must be green.
3. **Security** — shell/command injection, path traversal, unsafe file
   permissions, secrets in code or logs, unvalidated input from remote sessions.
4. **Build profiles** — optional features stay behind their build options so
   size-focused profiles (e.g. embedded) still build without them.
5. **Repository rules** — C/C++ follows `.clang-format`; commits use the
   bulleted format with no AI attribution; user-visible changes are
   documented (`docs/`, `README.md`); for release PRs, `version.txt` matches
   the release and `scripts/release.sh --check-notes` passes with dated notes.
6. **Maintainability** — dead code, duplication, misleading names, leftover
   debug output. Report these as non-blocking unless they hide a bug.

Classify each finding as **blocking** (bug, missing tests for changed
behavior, security problem, red CI, broken repo rule) or **non-blocking**
(suggestion, nit). Verify each blocking finding against the code before
reporting it; drop anything you cannot substantiate.

## 3. Verdict

- **APPROVED** — no blocking findings and all CI checks pass.
- **CHANGES REQUESTED** — at least one blocking finding, or CI is red or
  still pending.

## 4. Post it on the PR

GitHub does not let the PR author submit an approving review on their own PR,
so post the review as a PR comment. Write the body to a scratchpad file:

```markdown
<!-- automated-pr-review sha=<full head SHA> verdict=<APPROVED|CHANGES_REQUESTED> -->
## Automated review — <APPROVED | CHANGES REQUESTED>

Reviewed commit <short SHA>. CI: <passing | failing | pending>.

### Blocking
- `path/to/file.cpp:123` — <problem and failure scenario>

### Suggestions
- `path/to/file.h:45` — <non-blocking suggestion>
```

Omit empty sections; for an approval with no findings write "No issues found."

```sh
gh pr comment "$pr" --body-file "$reviewfile"
```

Post findings for specific lines as one comment, not many inline comments.
The hidden marker line ties the verdict to the head SHA; a verdict for an
older SHA does not count. Never write `/approve` in the comment — that word
is reserved for the owner's final approval.

## 5. Return

Return the verdict, the head SHA, the comment URL and the blocking findings
to the caller.
