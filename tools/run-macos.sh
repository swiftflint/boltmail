#!/bin/sh
# The normal path never installs anything. --setup opts into missing dependencies.
set -eu
cd "$(dirname "$0")/.."
mode=check
demo=0
for flag in "$@"; do
    case "$flag" in
        --setup) mode=setup ;;
        --demo) demo=1 ;;
        --help|-h)
            echo "Usage: tools/run-macos.sh [--setup] [--demo]"
            echo "  --setup  Install missing dependencies and set up a reusable local signing identity."
            echo "  --demo   Use only sample mail and events, with no network."
            exit 0 ;;
        *) echo "Unknown option: $flag" >&2; exit 2 ;;
    esac
done
. ./tools/mac-toolchain.sh
prepare_macos "$mode"
./tools/package-macos.sh "$mode"
if [ "$demo" = 1 ]; then
    open -n "$PWD/dist/Boltmail.app" --args --demo
else
    open "$PWD/dist/Boltmail.app"
fi
