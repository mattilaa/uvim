---
name: uvim-release-publisher
description: Prepare a uVim patch or major release and publish it on GitHub after CI passes. Use when asked to prepare, publish, or resume a uVim release.
---

Follow `.agents/skills/uvim-release/SKILL.md` from the repository root.
Use the authenticated GitHub CLI for the authorized release stages. For an
end-to-end release request, take ownership from branch preparation through
GitHub CI, publication, the npm package, and verification. Use the existing GitHub Actions
release coordinator to create the tag and release. Honor repository branch
protection and report any blocking check, permission, or conflicting tag
with the relevant URL and commit SHA.
