#!/usr/bin/env bash
# The Linux package on a machine other than Ubuntu 22.04: packaging/linux/build.sh in a container of it, with podman or
# docker. The build and SDL3 stay in out/container/ for the next time; the package comes in dist/. After Zeptar's
# scripts/package-linux.sh.
set -euo pipefail
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
engine="$(command -v podman || command -v docker)" || { echo "podman or docker is needed" >&2; exit 1; }
"$engine" build -q -t eternal-ring-linux-package -f "$root/packaging/linux/Containerfile" "$root/packaging/linux"
out="$root/out/container"
mkdir -p "$out" "$root/dist"
# (the checkout and git's own folder where they are: a worktree's and the submodule's .git files name them so)
common="$(git -C "$root" rev-parse --path-format=absolute --git-common-dir)"
"$engine" run --rm --security-opt label=disable -v "$root:$root:ro" -v "$common:$common:ro" -v "$out:/out" \
    -v "$root/dist:/dist" -e OUT=/out -e DIST=/dist -e JOBS -e ER_VERSION \
    eternal-ring-linux-package "$root/packaging/linux/build.sh" "$@"
