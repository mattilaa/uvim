#!/usr/bin/env bash
# Build the static Linux release archive with musl inside an Alpine container.
#
# musl is MIT licensed, so unlike a static glibc build the executable contains
# no LGPL code. Needs Docker. The archive is for the host's architecture.
# Options are passed on to scripts/build_portable.sh, for example:
#
#   scripts/build_linux_musl.sh --version v0.3.9 --archive-format zip --jobs 3
set -euo pipefail

# alpine:3.22
image="alpine@sha256:49340b346798875b5592e5d420241f2f9cfba5f47e62ebb1446a1b34734e898f"

case "${1:-}" in
  -h|--help) sed -n '2,/^set -euo/p' "$0" | sed '$d; s/^# \{0,1\}//'; exit 0 ;;
esac
for argument in "$@"; do
  if [[ "$argument" == "--dynamic" ]]; then
    echo "error: --dynamic cannot be used for the static musl build" >&2
    exit 2
  fi
done
command -v docker >/dev/null 2>&1 || { echo "error: docker was not found" >&2; exit 1; }

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# fortify-headers (part of build-base) breaks link-time optimization of static
# executables, so the compiler is installed without it.
docker run --rm \
  --volume "$repo_root:/src" --workdir /src \
  --env OWNER="$(id -u):$(id -g)" \
  "$image" sh -euc '
    apk add --no-cache --quiet bash binutils cmake file g++ git musl-dev ninja zip
    git config --global --add safe.directory "*"
    trap "chown -R \"$OWNER\" /src/build-portable /src/dist 2>/dev/null || true" EXIT
    ./scripts/build_portable.sh --require-musl "$@"
  ' sh "$@"
