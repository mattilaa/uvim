---
name: pull-request
description: Open or update the GitHub pull request for the current uVim branch into main, wait for CI and run the automated pre-review (open mode), or check that the owner has given the final approval for the PR's current head before a merge (gate mode). Use before merging any branch into main; used by the release-pr, release-major/minor/patch and release agents.
argument-hint: "[open|gate] [PR number]"
allowed-tools: Bash(git *) Bash(gh *)
---

# Pull request with an approval gate

Every change reaches `main` through a GitHub pull request; no agent writes to
`main` directly. The PR must have the **owner's final approval for its current
head commit** before it is merged. The PR title and body carry no Claude/AI attribution.

## 1. Preconditions

```sh
gh auth status
git status --short
git fetch origin --prune
branch=$(git branch --show-current)
git log --oneline origin/main..HEAD
```

- Not on `main`, a clean tree, and at least one commit ahead of `origin/main`.
- The branch is pushed and up to date with its upstream. If not, push with the
  `commit-push` skill first.

## 2. Open or update the PR

```sh
gh pr list --head "$branch" --state open --json number,url,title
```

**No open PR** — write the body to a scratchpad file and create it:

```sh
gh pr create --base main --head "$branch" --title "$title" --body-file "$bodyfile"
```

- Title: imperative and concise, like a commit subject; `Prepare uVim vX.Y.Z`
  for a release branch.
- Body:
  ```markdown
  ## Summary
  <1–3 sentences on what the branch does and why>

  ## Changes
  - <one bullet per distinct change, drawn from the commit bullets>

  ## Verification
  - <only checks actually run, e.g. local ctest result>
  ```
  For a release PR, put the version's README release-notes section under
  `## Release notes` instead of `## Changes`.

**PR exists** — update title/body with `gh pr edit` only if they no longer
describe the branch.

Record the PR number and its current head SHA:

```sh
gh pr view "$pr" --json number,url,headRefOid,author,reviewRequests
```

## 3. Wait for CI

```sh
gh pr checks "$pr" --watch --interval 60
```

If a check fails, report the failing job (`gh run view <run-id> --log-failed`)
and stop the gate — a PR with red CI is never approved. The caller may fix it,
push, and run this skill again.

## 4. Pre-review (open mode)

**Open mode** (default, used by the release-pr and release-major/minor/patch
agents) ends here: after CI is green, run the `pr-review` skill on the PR. It
posts an automated review comment for the head SHA.

- `APPROVED` → the PR is **ready for the owner's final review**. Stop.
- `CHANGES REQUESTED` → stop and report the findings. The caller fixes them
  (via `commit-push`), pushes, and runs this skill again.

The automated pre-review never counts as the final approval.

## 5. Final approval gate (gate mode)

**Gate mode** is used by the `release` agent before merging. Approval is
valid only for the PR's **current head SHA**; any new push needs a new one.

```sh
gh pr view "$pr" --json headRefOid,reviewDecision,reviews,comments,author,commits
```

1. **Blocked** — a human review in `CHANGES_REQUESTED` state that the same
   reviewer has not since approved. Report and stop.
2. **Approved** — a comment whose body is exactly `/approve` from the
   repository owner, posted after the head commit; or an `APPROVED` review
   from a human other than the PR author whose `commit.oid` equals the head
   SHA. (The owner is the sole collaborator and cannot submit an approving
   review on their own PR, hence `/approve`.)
3. **Not approved yet** — report that the PR awaits the owner's final review
   and stop. Do not poll for long; the owner will come back.

Agents never post `/approve` or `gh pr review --approve` themselves. The
project's `protect-main` hook blocks that, and blocks `gh pr merge` into
`main` unless this gate holds.

## 6. Result

Report: PR URL, head SHA, CI status, pre-review verdict and comment URL, and
in gate mode who approved or why the gate is blocked.

Merging is done only by the `release` agent, with a merge commit pinned to
the approved head (`gh pr merge "$pr" --merge --match-head-commit "$sha"`) to
match the repository's `--no-ff` history.
