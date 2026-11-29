#!/usr/bin/env bash
set -euo pipefail

die() {
  echo "release-gate: $*" >&2
  exit 1
}

operation="${1:-}"
[[ "$operation" == prepare || "$operation" == publish ]] ||
  die "expected prepare or publish"
[[ "${GITHUB_REF:-}" == refs/heads/main ]] || die "run this workflow on main"
[[ "${EXPECTED_SHA:-}" =~ ^[a-f0-9]{40}$ ]] || die "a full main commit SHA is required"
[[ "$EXPECTED_SHA" == "${GITHUB_SHA:-}" && "$EXPECTED_SHA" == "$(git rev-parse HEAD)" ]] ||
  die "the workflow checkout does not match the requested commit"

main_sha="$(gh api "repos/$GITHUB_REPOSITORY/git/ref/heads/main" --jq '.object.sha')"
[[ "$main_sha" == "$EXPECTED_SHA" ]] || die "main has moved to $main_sha"

if [[ "$operation" == prepare ]]; then
  exit 0
fi

version="$(tr -d '[:space:]' < version.txt)"
[[ "$version" =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]] ||
  die "version.txt must contain a semantic version"
bash scripts/release.sh --check-notes "$version"
version_pattern="${version//./\\.}"
grep -Eq "^### v$version_pattern \([0-9]{4}-[0-9]{2}-[0-9]{2}\)$" README.md ||
  die "the release notes must have a dated heading before publishing"

ci="$(gh run list --repo "$GITHUB_REPOSITORY" --workflow ci.yml \
  --branch main --event push --commit "$EXPECTED_SHA" --limit 1 \
  --json headSha,status,conclusion,url \
  --jq '.[0] | select(. != null) | [.headSha, .status, .conclusion, .url] | join(" ")')"
read -r ci_sha status conclusion url <<< "$ci"
[[ "$ci_sha" == "$EXPECTED_SHA" && "$status" == completed && "$conclusion" == success ]] ||
  die "required main CI is not green for $EXPECTED_SHA (${ci:-no matching run})"

printf 'Verified CI for %s %s\n' "$EXPECTED_SHA" "$url"
if [[ -n "${GITHUB_OUTPUT:-}" ]]; then
  printf 'tag=v%s\n' "$version" >> "$GITHUB_OUTPUT"
fi
