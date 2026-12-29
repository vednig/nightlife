#!/bin/sh
# use-core.sh [BRIDGE_DIR]  Takes the real core built by bridge/build_all.sh into build/core/<sdk>/.
# BRIDGE_DIR defaults to this checkout's bridge/.
set -eu
cd "$(dirname "$0")/.."
bridge=${1:-../../bridge}
for pair in macos-arm64:macosx ios-arm64:iphoneos ios-sim-arm64:iphonesimulator; do
    to="build/core/${pair#*:}"
    mkdir -p "$to"
    cp "$bridge/out/${pair%%:*}/libnightlife_core.a" "$to/"
    if nm "$to/libnightlife_core.a" 2>/dev/null | grep -q nightlife_FAKE_marker; then
        echo "$to holds the test double, not the core" >&2; exit 1
    fi
done
mkdir -p build/core/include
cp "$bridge/include/nightlife.h" build/core/include/
shasum -a 256 build/core/*/*.a build/core/include/nightlife.h
