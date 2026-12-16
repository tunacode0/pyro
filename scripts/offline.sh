#!/bin/sh
# Enter a macOS per-process sandbox before running any build or test tool.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
dev="$root/offline/tools/CommandLineTools"
test "$(uname -sm)" = 'Darwin arm64' || { echo "Requires macOS arm64" >&2; exit 1; }
test -x "$dev/usr/bin/python3" || { echo "Restore the offline/ cache first" >&2; exit 1; }
exec /usr/bin/sandbox-exec -p '(version 1)(allow default)(deny network*)' \
    /usr/bin/env -i PATH="$dev/usr/bin:/usr/bin:/bin:/usr/sbin:/sbin" \
    DEVELOPER_DIR="$dev" SDKROOT="$dev/SDKs/MacOSX.sdk" \
    PYTHONDONTWRITEBYTECODE=1 PYTHONNOUSERSITE=1 LC_ALL=C \
    "$dev/usr/bin/python3" -I -B scripts/offline.py "$@"
