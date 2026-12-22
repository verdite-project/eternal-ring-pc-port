#!/usr/bin/env bash
# The version a package is called by: ER_VERSION when set (a release's MAJOR.MINOR.PATCH), else the commit's short id,
# with -dirty when the checkout has changes. There are no releases yet.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
if [ -n "${ER_VERSION:-}" ]; then
    [[ "$ER_VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "ER_VERSION is $ER_VERSION, not MAJOR.MINOR.PATCH" >&2; exit 1; }
    echo "$ER_VERSION"
else
    git -C "$root" describe --always --dirty --abbrev=8 --exclude '*'
fi
