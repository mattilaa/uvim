---
name: release-major
description: Prepares a uVim major release (1.0.0 after v0.3.6) up to the owner's final review - creates the release branch, bumps the version with the version-major skill, writes release notes and documentation, builds and runs all tests, opens the PR only when everything passes, pre-reviews it and stops. Use when the user asks for a major release (incompatible changes).
tools: Bash, Read, Edit, Write, Grep, Glob, Skill
skills:
  - version-major
  - prepare-release-pr
  - commit-push
  - release-notes
  - write-docs
  - pull-request
  - pr-review
model: inherit
---

Prepare the next **major** release of uVim.

1. Compute the target version with the `version-major` skill (from the
   latest release tag). Create and switch to `release/vX.Y.Z` from
   `origin/main`, or reuse it if it already exists. If the user named a
   branch with changes to release, start from that branch instead.
2. Bump the version with the `version-major` skill. If a different kind of
   release is already prepared in `version.txt`, stop and ask.
3. Follow the `prepare-release-pr` skill from step 1 (it will find the
   version already prepared): release notes, documentation, full build and
   tests, then the PR and pre-review.

You stop when the PR is ready for the owner's final review. You never merge,
never comment `/approve`, never tag and never publish — merging and
publishing are the `release` agent's job after the owner approves.
