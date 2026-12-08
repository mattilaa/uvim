#!/usr/bin/env python3
"""MCP (JSON-RPC 2.0 over stdio) server that files feature-request issues.

Issues go to the GitHub repository of the project the server is launched in
(the git remote of FEATURE_ISSUES_PROJECT_DIR, CLAUDE_PROJECT_DIR or the
current directory), through the authenticated GitHub CLI (`gh`).

Tools:
  create_feature_issue  file a structured feature request (duplicate check, dry run)
  list_feature_issues   list feature requests (issues labeled `enhancement`)

Standard library only. Messages are newline-delimited JSON on stdin/stdout;
diagnostics go to stderr.
"""

import json
import os
import subprocess
import sys
import tempfile

SERVER_NAME = "feature-issues"
SERVER_VERSION = "1.0.0"
DEFAULT_PROTOCOL = "2025-06-18"
FEATURE_LABEL = "enhancement"
MAX_TITLE = 120


def log(msg: str) -> None:
    print(f"[{SERVER_NAME}] {msg}", file=sys.stderr, flush=True)


def project_dir() -> str:
    for var in ("FEATURE_ISSUES_PROJECT_DIR", "CLAUDE_PROJECT_DIR"):
        if os.environ.get(var):
            return os.environ[var]
    return os.getcwd()


class ToolError(Exception):
    pass


def gh(args, repo=None, input_text=None):
    cmd = ["gh", *args]
    if repo:
        cmd += ["--repo", repo]
    try:
        proc = subprocess.run(cmd, cwd=project_dir(), input=input_text,
                              capture_output=True, text=True, timeout=60)
    except FileNotFoundError:
        raise ToolError("The GitHub CLI `gh` is not installed or not on PATH.")
    except subprocess.TimeoutExpired:
        raise ToolError(f"`gh {args[0]}` timed out.")
    if proc.returncode != 0:
        raise ToolError(proc.stderr.strip() or f"`gh {' '.join(args[:2])}` failed.")
    return proc.stdout.strip()


def resolve_repo(repo_arg):
    if repo_arg:
        return repo_arg
    try:
        return gh(["repo", "view", "--json", "nameWithOwner", "--jq", ".nameWithOwner"])
    except ToolError as e:
        raise ToolError(f"Could not find a GitHub repository for {project_dir()}: {e}")


def existing_labels(repo):
    out = gh(["label", "list", "--limit", "200", "--json", "name", "--jq", ".[].name"], repo)
    return set(out.splitlines())


def render_body(a):
    parts = ["## Summary", a["summary"].strip(), ""]
    if a.get("motivation"):
        parts += ["## Motivation", a["motivation"].strip(), ""]
    if a.get("proposed_behavior"):
        parts += ["## Proposed behavior", a["proposed_behavior"].strip(), ""]
    criteria = [c.strip() for c in a.get("acceptance_criteria") or [] if c.strip()]
    if criteria:
        parts += ["## Acceptance criteria", *[f"- [ ] {c}" for c in criteria], ""]
    if a.get("notes"):
        parts += ["## Notes", a["notes"].strip(), ""]
    return "\n".join(parts).rstrip() + "\n"


def find_similar(repo, title):
    out = gh(["issue", "list", "--state", "all", "--limit", "5",
              "--search", f"{title} in:title",
              "--json", "number,title,state,url"], repo)
    return json.loads(out or "[]")


def create_feature_issue(a):
    title = (a.get("title") or "").strip()
    summary = (a.get("summary") or "").strip()
    if not title:
        raise ToolError("`title` is required.")
    if len(title) > MAX_TITLE:
        raise ToolError(f"`title` must be at most {MAX_TITLE} characters.")
    if not summary:
        raise ToolError("`summary` is required.")

    repo = resolve_repo(a.get("repo"))
    body = render_body(a)

    wanted = [FEATURE_LABEL, *(a.get("labels") or [])]
    available = existing_labels(repo)
    labels = [l for l in dict.fromkeys(wanted) if l in available]
    skipped = [l for l in dict.fromkeys(wanted) if l not in available]

    similar = find_similar(repo, title)
    if similar and not a.get("allow_duplicate"):
        lines = [f"Not created: {len(similar)} existing issue(s) in {repo} have similar titles:"]
        lines += [f"- #{i['number']} [{i['state'].lower()}] {i['title']} — {i['url']}" for i in similar]
        lines.append("Comment on one of these, or call again with allow_duplicate=true "
                     "if this is a different feature.")
        return "\n".join(lines)

    if a.get("dry_run"):
        note = f" (skipped, not in repository: {', '.join(skipped)})" if skipped else ""
        return (f"Dry run — would create in {repo}:\n\nTitle: {title}\n"
                f"Labels: {', '.join(labels) or '(none)'}{note}\n\n{body}")

    with tempfile.NamedTemporaryFile("w", suffix=".md", delete=False) as f:
        f.write(body)
        body_file = f.name
    try:
        args = ["issue", "create", "--title", title, "--body-file", body_file]
        for l in labels:
            args += ["--label", l]
        url = gh(args, repo)
    finally:
        os.unlink(body_file)

    msg = f"Created feature issue in {repo}: {url}"
    if skipped:
        msg += f"\nSkipped labels that do not exist in the repository: {', '.join(skipped)}"
    msg += ("\nNext: create a feature/ branch for it with the feature-branch skill "
            "before adding any code.")
    return msg


def list_feature_issues(a):
    repo = resolve_repo(a.get("repo"))
    state = a.get("state") or "open"
    if state not in ("open", "closed", "all"):
        raise ToolError("`state` must be open, closed or all.")
    limit = max(1, min(int(a.get("limit") or 20), 100))
    out = gh(["issue", "list", "--label", FEATURE_LABEL, "--state", state,
              "--limit", str(limit), "--json", "number,title,state,url"], repo)
    issues = json.loads(out or "[]")
    if not issues:
        return f"No {'' if state == 'all' else state + ' '}feature issues in {repo}."
    return "\n".join(f"#{i['number']} [{i['state'].lower()}] {i['title']} — {i['url']}"
                     for i in issues)


TOOLS = {
    "create_feature_issue": {
        "fn": create_feature_issue,
        "description": (
            "Create a GitHub issue describing a desired new feature in the repository "
            "of the project this server was launched in. Labels it `enhancement`. "
            "Checks for issues with similar titles first and does not create a "
            "duplicate unless allow_duplicate is true. Use dry_run to preview."),
        "inputSchema": {
            "type": "object",
            "properties": {
                "title": {"type": "string", "maxLength": MAX_TITLE,
                          "description": "Short imperative title, e.g. 'Add split diff view'."},
                "summary": {"type": "string", "description": "What the feature is, 1-3 sentences."},
                "motivation": {"type": "string", "description": "Why it is needed; the problem it solves."},
                "proposed_behavior": {"type": "string",
                                      "description": "How it should work for the user: commands, keys, options."},
                "acceptance_criteria": {"type": "array", "items": {"type": "string"},
                                        "description": "Checkable conditions for done."},
                "notes": {"type": "string", "description": "Alternatives, constraints, platforms, links."},
                "labels": {"type": "array", "items": {"type": "string"},
                           "description": "Extra existing labels besides `enhancement`."},
                "repo": {"type": "string",
                         "description": "OWNER/NAME override; default is the launch project's repository."},
                "allow_duplicate": {"type": "boolean", "default": False},
                "dry_run": {"type": "boolean", "default": False,
                            "description": "Return the rendered issue without creating it."},
            },
            "required": ["title", "summary"],
            "additionalProperties": False,
        },
    },
    "list_feature_issues": {
        "fn": list_feature_issues,
        "description": "List feature-request issues (label `enhancement`) of the launch project's repository.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "state": {"type": "string", "enum": ["open", "closed", "all"], "default": "open"},
                "limit": {"type": "integer", "minimum": 1, "maximum": 100, "default": 20},
                "repo": {"type": "string", "description": "OWNER/NAME override."},
            },
            "additionalProperties": False,
        },
    },
}


def handle(msg):
    method = msg.get("method")
    params = msg.get("params") or {}
    if method == "initialize":
        return {
            "protocolVersion": params.get("protocolVersion") or DEFAULT_PROTOCOL,
            "capabilities": {"tools": {"listChanged": False}},
            "serverInfo": {"name": SERVER_NAME, "version": SERVER_VERSION},
            "instructions": ("Files feature-request issues in the GitHub repository of the "
                             "project where the server was launched. After creating an issue, "
                             "create a feature/ branch with the feature-branch skill before "
                             "adding any code."),
        }
    if method == "ping":
        return {}
    if method == "tools/list":
        return {"tools": [{"name": n, "description": t["description"], "inputSchema": t["inputSchema"]}
                          for n, t in TOOLS.items()]}
    if method == "tools/call":
        name = params.get("name")
        tool = TOOLS.get(name) if isinstance(name, str) else None
        if not tool:
            raise LookupError(f"Unknown tool: {name}")
        try:
            text = tool["fn"](params.get("arguments") or {})
            return {"content": [{"type": "text", "text": text}], "isError": False}
        except ToolError as e:
            return {"content": [{"type": "text", "text": str(e)}], "isError": True}
    raise NotImplementedError(method)


def main():
    log(f"started for {project_dir()}")
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except json.JSONDecodeError:
            reply = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "Parse error"}}
            print(json.dumps(reply), flush=True)
            continue
        if "id" not in msg:  # notification (e.g. notifications/initialized)
            continue
        reply = {"jsonrpc": "2.0", "id": msg["id"]}
        try:
            reply["result"] = handle(msg)
        except NotImplementedError as e:
            reply["error"] = {"code": -32601, "message": f"Method not found: {e}"}
        except LookupError as e:
            reply["error"] = {"code": -32602, "message": str(e)}
        except Exception as e:  # keep the server alive
            log(f"error: {e!r}")
            reply["error"] = {"code": -32603, "message": f"Internal error: {e}"}
        print(json.dumps(reply), flush=True)


if __name__ == "__main__":
    main()
