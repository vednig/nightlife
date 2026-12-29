#!/bin/sh
# build-app.sh macos|ios-sim|ios Debug|Release|Debug-FAKE [xcodebuild action, default build]
set -eu
cd "$(dirname "$0")/.."
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
platform=${1:?} config=${2:?} action=${3:-build}
case $platform in
    macos) scheme=NightWord destination="platform=macOS,arch=arm64" ;;
    ios-sim) scheme=NightWordMobile destination="generic/platform=iOS Simulator" ;;
    ios) scheme=NightWordMobile destination="generic/platform=iOS"
        export CODE_SIGNING_ALLOWED=NO ;; # signing for a device needs a developer team
    *) echo "unknown platform $platform" >&2; exit 64 ;;
esac
mkdir -p build
xcodegen generate --quiet --use-cache --cache-path build/xcodegen.cache
exec xcodebuild -project NightWord.xcodeproj -scheme "$scheme" -configuration "$config" \
    -destination "$destination" -derivedDataPath "${NL_DERIVED_DATA:-build/xcode}" \
    MODULE_CACHE_DIR="$PWD/build/ModuleCache.noindex" \
    COMPILER_INDEX_STORE_ENABLE=NO ${CODE_SIGNING_ALLOWED:+CODE_SIGNING_ALLOWED=$CODE_SIGNING_ALLOWED} "$action"
