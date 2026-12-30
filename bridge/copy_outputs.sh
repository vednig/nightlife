#!/bin/sh
# Copy the built libraries, the header, the Android library, the contract and the file for testing a refused commit into
# another checkout. Copies nothing if the header or the contract there has changes that this branch never had.
# usage: bridge/copy_outputs.sh CHECKOUT
set -eu
cd "$(dirname "$0")/.."
to=$1
[ -d "$to/shells" ] || { echo "$to is not a checkout"; exit 1; }
for f in bridge/include/nightlife.h docs/BRIDGE.md; do
    [ -f "$to/$f" ] && ! cmp -s "$f" "$to/$f" || continue
    [ -n "$(git log --format=%h --find-object="$(git hash-object "$to/$f")" HEAD -- "$f" 2> /dev/null)" ] ||
        { echo "$to/$f has changes that are not in this branch; nothing was copied"; exit 1; }
done
mkdir -p "$to/bridge/out" "$to/bridge/include" "$to/bridge/corpus" "$to/docs" "$to/shells/android/app/src/main/jniLibs/arm64-v8a"
rsync -a --delay-updates --exclude /logs --exclude /test --exclude /header --exclude /perf bridge/out/ "$to/bridge/out/"
cp bridge/include/nightlife.h "$to/bridge/include/nightlife.h"
cp docs/BRIDGE.md "$to/docs/BRIDGE.md"
cp tests/corpus/refused-commit.docx "$to/bridge/corpus/refused-commit.docx"
cp bridge/out/android-arm64/libnightlife_core.so "$to/shells/android/app/src/main/jniLibs/arm64-v8a/"
(cd bridge/out && find . -type f ! -path './logs/*' ! -path './test/*' ! -path './header/*' ! -path './perf/*' -exec shasum -a 256 {} +) | (cd "$to/bridge/out" && shasum -a 256 -c --quiet)
cmp bridge/include/nightlife.h "$to/bridge/include/nightlife.h"
cmp docs/BRIDGE.md "$to/docs/BRIDGE.md"
cmp tests/corpus/refused-commit.docx "$to/bridge/corpus/refused-commit.docx"
cmp bridge/out/android-arm64/libnightlife_core.so "$to/shells/android/app/src/main/jniLibs/arm64-v8a/libnightlife_core.so"
echo "copied; checksums match"
