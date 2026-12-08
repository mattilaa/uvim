#!/usr/bin/env python3
"""Claude Code PreToolUse hook: no agent writes to the main branch.

Blocks (exit 2, reason on stderr) Bash commands that would change `main`
locally or on GitHub:

- git push to main (explicit refspec, --all/--mirror, or a bare push while on main)
- git commit / merge / cherry-pick / revert / am / rebase / reset / non-ff pull
  while on main
- moving or deleting the main ref (branch -f/-D/-M, update-ref, checkout -B, switch -C)
- scripts/release.sh --bump while on main
- gh api write calls on refs, merges or contents; gh repo sync
- posting an approval: `/approve` comments and `gh pr review --approve`

`gh pr merge` into main is allowed only with --match-head-commit <sha>, without
--admin/--auto, and only when the PR's head is approved by the owner (a
`/approve` comment newer than the head commit, or an APPROVED review from
another human on that commit) with no outstanding change requests.
"""

import json
import os
import re
import shlex
import subprocess
import sys
from typing import NoReturn

MAIN = "main"
MAIN_REFS = {MAIN, f"refs/heads/{MAIN}"}

LOCAL_WRITES = {"commit", "merge", "cherry-pick", "revert", "am", "rebase", "reset"}


def block(reason: str) -> NoReturn:
    print(f"Blocked by protect-main hook: {reason}\n"
          "Agents must not write to the main branch. Work on a branch and "
          "merge through an owner-approved pull request (release agent).",
          file=sys.stderr)
    sys.exit(2)


def run(args, cwd):
    try:
        out = subprocess.run(args, cwd=cwd, capture_output=True, text=True, timeout=30)
        return out.returncode, out.stdout.strip()
    except Exception:
        return 1, ""


def current_branch(cwd):
    code, out = run(["git", "symbolic-ref", "--quiet", "--short", "HEAD"], cwd)
    return out if code == 0 else ""


def segments(command: str):
    # Split compound commands; good enough for agent-written shell.
    for part in re.split(r"&&|\|\||;|\||\n", command):
        part = part.strip()
        if not part:
            continue
        try:
            yield shlex.split(part, posix=True)
        except ValueError:
            yield part.split()


def strip_env(tokens):
    while tokens and re.match(r"^[A-Za-z_][A-Za-z0-9_]*=", tokens[0]):
        tokens = tokens[1:]
    while tokens and tokens[0] in ("sudo", "command", "exec", "env", "nohup", "time"):
        tokens = tokens[1:]
    return tokens


def refspec_targets_main(spec: str, branch: str) -> bool:
    spec = spec.lstrip("+")
    dst = spec.split(":", 1)[1] if ":" in spec else spec
    if dst == "HEAD":
        dst = branch
    return dst in MAIN_REFS


def check_git(args, cwd):
    # Global options before the subcommand.
    i = 0
    while i < len(args) and args[i].startswith("-"):
        if args[i] in ("-C",) and i + 1 < len(args):
            cwd = os.path.join(cwd, os.path.expanduser(args[i + 1]))
            i += 2
            continue
        if args[i] in ("-c", "--git-dir", "--work-tree", "--namespace") and i + 1 < len(args):
            i += 2
            continue
        i += 1
    if i >= len(args):
        return
    sub, rest = args[i], args[i + 1:]
    branch = current_branch(cwd)
    on_main = branch == MAIN

    if sub == "push":
        if any(a in ("--all", "--mirror") for a in rest):
            block("git push --all/--mirror would update main.")
        positional = []
        skip_next = False
        for a in rest:
            if skip_next:
                skip_next = False
                continue
            if a in ("-o", "--push-option", "--repo", "--receive-pack", "--exec"):
                skip_next = True
                continue
            if a.startswith("-"):
                continue
            positional.append(a)
        specs = positional[1:]  # first positional is the remote
        if "--delete" in rest or "-d" in rest:
            if any(s.lstrip(":") in MAIN_REFS for s in specs):
                block("deleting main on the remote.")
        if not specs:
            if on_main:
                block("git push while on main.")
            return
        for s in specs:
            if refspec_targets_main(s, branch):
                block(f"git push to main ({s}).")
        return

    if sub in LOCAL_WRITES and on_main:
        block(f"git {sub} while on main.")

    if sub == "pull" and on_main and "--ff-only" not in rest:
        block("git pull on main without --ff-only (could create a merge commit).")

    if sub == "branch":
        moving = any(a in ("-f", "--force", "-D", "-d", "--delete", "-M", "-m", "--move", "-C", "-c") for a in rest)
        if moving and any(a in MAIN_REFS for a in rest if not a.startswith("-")):
            block("moving, copying over or deleting the main branch.")
    if sub == "update-ref" and any(a in MAIN_REFS for a in rest):
        block("git update-ref on main.")
    if sub in ("checkout", "switch"):
        for flag in ("-B", "-C", "--force-create"):
            if flag in rest:
                idx = rest.index(flag)
                if idx + 1 < len(rest) and rest[idx + 1] in MAIN_REFS:
                    block(f"git {sub} {flag} main resets the main branch.")


def gh_json(args, cwd):
    code, out = run(["gh", *args], cwd)
    if code != 0 or not out:
        return None
    try:
        return json.loads(out)
    except json.JSONDecodeError:
        return None


def check_pr_merge(rest, cwd):
    if "--admin" in rest:
        block("gh pr merge --admin bypasses review.")
    if "--auto" in rest:
        block("gh pr merge --auto merges without a final check.")
    sha = None
    for j, a in enumerate(rest):
        if a == "--match-head-commit" and j + 1 < len(rest):
            sha = rest[j + 1]
        elif a.startswith("--match-head-commit="):
            sha = a.split("=", 1)[1]
    flags_with_values = {"--match-head-commit", "-b", "--body", "-F", "--body-file",
                         "-t", "--subject", "-A", "--author-email", "-R", "--repo"}
    target = None
    skip = False
    for a in rest:
        if skip:
            skip = False
            continue
        if a in flags_with_values:
            skip = True
            continue
        if not a.startswith("-"):
            target = a
            break

    repo_args = []
    for j, a in enumerate(rest):
        if a in ("-R", "--repo") and j + 1 < len(rest):
            repo_args = ["--repo", rest[j + 1]]

    pr = gh_json(["pr", "view", *([target] if target else []), *repo_args, "--json",
                  "number,baseRefName,headRefOid,author,comments,reviews,commits"], cwd)
    if pr is None:
        block("could not read the pull request to verify the owner's approval.")
    if pr.get("baseRefName") != MAIN:
        return  # not a write to main
    head = pr.get("headRefOid", "")
    if not sha:
        block("gh pr merge into main needs --match-head-commit <approved head SHA>.")
    if not head.startswith(sha) or len(sha) < 7:
        block(f"--match-head-commit {sha} is not the PR's current head {head[:12]}.")

    repo = gh_json(["repo", "view", *(repo_args[1:] if repo_args else []), "--json", "owner"], cwd)
    owner = (repo or {}).get("owner", {}).get("login")
    author = (pr.get("author") or {}).get("login")
    commits = pr.get("commits") or []
    head_date = commits[-1].get("committedDate", "") if commits else ""

    approved = False
    for c in pr.get("comments") or []:
        who = (c.get("author") or {}).get("login")
        if who == owner and (c.get("body") or "").strip() == "/approve" \
                and c.get("createdAt", "") > head_date:
            approved = True
    latest = {}
    for r in pr.get("reviews") or []:
        who = (r.get("author") or {}).get("login")
        if who and who != author:
            latest[who] = r
    for who, r in latest.items():
        state = r.get("state")
        if state == "CHANGES_REQUESTED":
            block(f"{who} has requested changes on the PR.")
        if state == "APPROVED" and (r.get("commit") or {}).get("oid") == head:
            approved = True
    if not approved:
        block(f"PR #{pr.get('number')} head {head[:12]} has no owner approval "
              f"(a `/approve` comment by {owner} after the last commit, or an "
              "APPROVED review on that commit).")


def body_is_approve(rest, cwd):
    for j, a in enumerate(rest):
        val = None
        if a in ("-b", "--body") and j + 1 < len(rest):
            val = rest[j + 1]
        elif a.startswith("--body="):
            val = a.split("=", 1)[1]
        elif a in ("-F", "--body-file") and j + 1 < len(rest):
            try:
                with open(os.path.join(cwd, rest[j + 1])) as f:
                    val = f.read()
            except OSError:
                val = None
        elif re.match(r"^(-f|-F|--field|--raw-field)$", a) and j + 1 < len(rest):
            val = rest[j + 1].split("=", 1)[1] if "=" in rest[j + 1] else None
        if val and any(line.strip() == "/approve" for line in val.splitlines()):
            return True
    return False


def check_gh(args, cwd):
    if not args:
        return
    if args[:2] == ["pr", "merge"]:
        check_pr_merge(args[2:], cwd)
    elif args[:2] == ["pr", "review"] and any(a in ("--approve", "-a") for a in args):
        block("agents must not approve pull requests; the owner gives the final approval.")
    elif args[:2] in (["pr", "comment"], ["issue", "comment"], ["pr", "edit"]) and body_is_approve(args[2:], cwd):
        block("agents must not post `/approve`; only the owner approves.")
    elif args[:2] == ["repo", "sync"]:
        block("gh repo sync can update main.")
    elif args[0] == "api":
        rest = args[1:]
        method = "GET"
        for j, a in enumerate(rest):
            if a in ("-X", "--method") and j + 1 < len(rest):
                method = rest[j + 1].upper()
            elif a.startswith("--method="):
                method = a.split("=", 1)[1].upper()
            elif a.startswith("-X") and len(a) > 2:
                method = a[2:].upper()
        if method == "GET" and any(a in ("-f", "-F", "--field", "--raw-field", "--input") for a in rest):
            method = "POST"
        if method != "GET":
            path = " ".join(a for a in rest if not a.startswith("-"))
            if re.search(r"git/refs|/merges\b|/contents/|/pulls/\d+/merge|branches/" + MAIN, path):
                block(f"gh api {method} on refs, merges or contents can write to main.")
            if body_is_approve(rest, cwd):
                block("agents must not post `/approve`; only the owner approves.")


def main():
    try:
        data = json.load(sys.stdin)
    except json.JSONDecodeError:
        return
    if data.get("tool_name") != "Bash":
        return
    command = (data.get("tool_input") or {}).get("command", "")
    cwd = data.get("cwd") or os.getcwd()
    for tokens in segments(command):
        tokens = strip_env(tokens)
        if not tokens:
            continue
        if tokens[0] == "cd" and len(tokens) > 1:
            cwd = os.path.join(cwd, os.path.expanduser(tokens[1]))
            continue
        name = os.path.basename(tokens[0])
        if name == "git":
            check_git(tokens[1:], cwd)
        elif name == "gh":
            check_gh(tokens[1:], cwd)
        elif name == "release.sh" and "--bump" in tokens and current_branch(cwd) == MAIN:
            block("scripts/release.sh --bump commits; run it on a release branch, not main.")


if __name__ == "__main__":
    main()
