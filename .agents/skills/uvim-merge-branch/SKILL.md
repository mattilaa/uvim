---
name: uvim-merge-branch
description: Merge a pushed uVim work branch into main after its GitHub CI passes, then push main. Use only when the maintainer asks to merge a branch into main.
---

# Merge a branch into main

Merge only on the maintainer's request, one named branch at a time. The branch
must be a work branch such as `feature/*`, `bug/*`, `fix/*` or `chore/*`, never
`main` or a `release/*` branch. Use an authenticated GitHub CLI and verify that
`origin` points to the uVim repository.

1. Run `git fetch origin --prune` and `git status --short --branch`. Use a
   separate worktree when the current checkout has uncommitted changes.
   Confirm that the local branch matches `origin/<branch>`. Push it first if it
   holds unpushed commits that belong to the request. Record the full
   branch head SHA. Stop if the branch has no commits beyond `origin/main`.
2. Find the CI run for that exact commit with
   `gh run list --workflow ci.yml --branch "$branch" --event push --commit "$sha" --limit 1`.
   Watch it by ID with `gh run watch RUN_ID --exit-status`. Merge only after a
   successful run. Report the failed job and run URL and stop on failure,
   cancellation, or a missing run.
3. Run `git switch main` and `git pull --ff-only origin main`. Merge with
   `git merge --no-ff "$branch"`. Write the merge message in the
   [bulleted commit format](../uvim-commit/SKILL.md): a `Merge <summary>`
   subject and one bullet per distinct change on the branch. On conflicts,
   run `git merge --abort` and report the conflicting files.
4. Push with `git push origin main`. If the push is rejected because `main`
   moved, reset local `main` to `origin/main` and redo steps 3 and 4. Never
   force-push and never rewrite `main` history. Keep the merged branch.
5. Find the `ci.yml` push run for the new `main` SHA and report its URL. Wait
   for its result when the request asks for it. Report the branch, the tested
   branch SHA and CI run, the merge SHA, and the push result.
