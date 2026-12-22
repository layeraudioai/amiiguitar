#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ -n "${DEVKITPRO:-}" ] && [ -f "$DEVKITPRO/libnx/switch_rules" ]; then
    exec make -j4 package
fi
if command -v docker >/dev/null 2>&1; then
    exec docker run --rm --network none --user "$(id -u):$(id -g)" -v "$PWD:/work" -w /work devkitpro/devkita64:latest make -j4 package
fi
echo 'Install devkitPro with devkitA64 and libnx, or Docker.' >&2
exit 1
