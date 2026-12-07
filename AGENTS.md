# Project-local skills and agents

When creating, installing, or updating a skill or agent for uVim, use the
repository root as the installation scope. From a subdirectory, get the root
with `git rev-parse --show-toplevel`.

- Place Codex skills in `.agents/skills/<name>/`.
- Place custom Codex agent definitions in `.codex/agents/<name>.toml`.
- For an explicitly requested GitHub Copilot skill or agent, use the existing
  project directories `.github/skills/` and `.github/agents/`.

Pass the project scope or an explicit destination to installers. If an
installer only supports user-wide installation, stage the files in a temporary
directory and copy the requested files into the project. Apply this rule to
every installation request. For the
installation and validation steps, read
[`project-local-agent-install`](.agents/skills/project-local-agent-install/SKILL.md).
