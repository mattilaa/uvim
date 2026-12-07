---
name: project-local-agent-install
description: Create, install, update, or move Codex skills and custom agents into the current project root. Use when an agent or skill installer needs an explicit project-scoped destination.
---

# Project-local skill and agent installation

Find the project root with `git rev-parse --show-toplevel` from the current workspace. For a non-Git project, use its selected workspace root. Resolve the destination against that root even when working in a subdirectory.

- Put each Codex skill folder at `<root>/.agents/skills/<name>/` and include `SKILL.md` and its required supporting files.
- Put each custom Codex agent definition at `<root>/.codex/agents/<name>.toml`. Check that it declares `name`, `description`, and `developer_instructions`.
- Pass an explicit project scope or destination to installers. With the skill creator, pass `--path "<root>/.agents/skills"`. If an installer only supports personal installation, stage the files in a temporary directory and copy the requested files into the project.
- Keep existing definitions and local edits intact. Confirm the final destination resolves within the project, validate the skill frontmatter or agent TOML, and report the repository-relative paths.
