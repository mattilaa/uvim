#!/usr/bin/env bash
# Publish the packed npm packages of one release.
#
#   scripts/npm_publish.sh DIRECTORY github|npmjs
#
# DIRECTORY holds the npm-packages artifact of publish-npm.yml, with the .tgz
# files for each registry in a subdirectory. The platform packages go
# first, so the main package never refers to a missing version. Versions that
# are already published are skipped, which makes an interrupted run repeatable.
set -euo pipefail

if [[ $# -ne 2 ]]; then
  echo "usage: $0 DIRECTORY github|npmjs" >&2
  exit 2
fi
case "$2" in
  # GitHub Packages accepts only the repository owner as the scope. That name
  # belongs to someone else on npmjs.com.
  github) scope=mattilaa url=https://npm.pkg.github.com ;;
  npmjs) scope=mla78 url=https://registry.npmjs.org ;;
  *) echo "unknown registry: $2" >&2; exit 2 ;;
esac
directory="$(cd "$1/$2" && pwd)"
# A scope setting in .npmrc overrides --registry, so set both.
registry=("--registry=$url" "--@$scope:registry=$url")

platform_packages=("$directory"/"$scope"-uvim-*-*-*.tgz)
main_package=("$directory"/"$scope"-uvim-[0-9]*.tgz)
if [[ ${#platform_packages[@]} -ne 4 || ${#main_package[@]} -ne 1 ||
      ! -f "${main_package[0]}" ]]; then
  echo "expected four platform packages and one main package in $1/$2" >&2
  exit 1
fi

for package in "${platform_packages[@]}" "${main_package[@]}"; do
  spec="$(tar -xOzf "$package" package/package.json |
    node -p 'const p = JSON.parse(require("fs").readFileSync(0)); `${p.name}@${p.version}`')"
  if npm view "$spec" version "${registry[@]}" 2>/dev/null | grep -q .; then
    echo "$spec is already published"
  else
    npm publish "$package" --access public "${registry[@]}"
  fi
done
