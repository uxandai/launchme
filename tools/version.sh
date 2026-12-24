#!/bin/bash
# Launchme's version from CMakeLists.txt: project()'s x.y.z, with "-beta" (LAUNCHME_PRERELEASE) for a pre-release.
# Usage: version.sh [source folder]
set -euo pipefail
file="${1:-$(dirname "$0")/..}/CMakeLists.txt"
version=$(sed -n 's/^project(launchme VERSION \([0-9.]*\).*/\1/p' "$file")
suffix=$(sed -n 's/^set(LAUNCHME_PRERELEASE "\([a-z0-9.]*\)").*/\1/p' "$file")
[ -n "$version" ] || { echo "no version in $file" >&2; exit 1; }
echo "$version${suffix:+-$suffix}"
