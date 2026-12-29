#!/bin/sh
# Copy the built libraries, the header and the Android library into another checkout.
# usage: bridge/copy_outputs.sh CHECKOUT
set -eu
cd "$(dirname "$0")/.."
to=$1
[ -d "$to/shells" ] || { echo "$to is not a checkout"; exit 1; }
mkdir -p "$to/bridge/out" "$to/bridge/include" "$to/shells/android/app/src/main/jniLibs/arm64-v8a"
rsync -a --delay-updates --exclude /logs --exclude /test --exclude /header --exclude /perf bridge/out/ "$to/bridge/out/"
cp bridge/include/nightlife.h "$to/bridge/include/nightlife.h"
cp bridge/out/android-arm64/libnightlife_core.so "$to/shells/android/app/src/main/jniLibs/arm64-v8a/"
(cd bridge/out && find . -type f ! -path './logs/*' ! -path './test/*' ! -path './header/*' ! -path './perf/*' -exec shasum -a 256 {} +) | (cd "$to/bridge/out" && shasum -a 256 -c --quiet)
cmp bridge/include/nightlife.h "$to/bridge/include/nightlife.h"
echo "copied; checksums match"
