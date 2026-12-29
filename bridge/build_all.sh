#!/bin/sh
# Build the core for every target and check what came out. One target failing does not stop the others;
# the exit status is 1 if any failed. Logs: bridge/out/logs/<target>.log
# usage: bridge/build_all.sh [target...]
set -u
cd "$(dirname "$0")/.."
root=$PWD
. bridge/env.sh
export BLOOD_CPU=generic   # never tune a shipped library to the build machine
out=$root/bridge/out
lib=libnightlife_core
logs=$out/logs
android=$root/shells/android/app/src/main/jniLibs/arm64-v8a
readelf=$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-readelf
nm=$BLOOD_LLVM_BIN/llvm-nm
mkdir -p "$logs" "$out/headers"
cp bridge/include/nightlife.h "$out/headers/"
printf 'module NightlifeCore {\n    header "nightlife.h"\n    export *\n}\n' > "$out/headers/module.modulemap"
failed=

# exports FILE [nm flag]: the library must define exactly the functions of nightlife.h.
exports() {
    # shellcheck disable=SC2086  # $2 may be empty
    "$nm" --defined-only --extern-only $2 "$1" 2>/dev/null | awk '{print $NF}' | sed 's/^_//' | grep '^nl_' | sort -u > "$logs/exports.$target"
    grep -oE '\bnl_[a-z_]+\(' "$out/headers/nightlife.h" | tr -d '(' | grep -vE '^nl_(check|status_text)$' | sort -u | diff - "$logs/exports.$target" ||
        { echo "exported functions differ from nightlife.h"; return 1; }
    echo "exports: $(wc -l < "$logs/exports.$target" | tr -d ' ') nl_* functions, same as nightlife.h"
}

# build TARGET KIND FILE NMFLAG
build() {
    mkdir -p "$out/$1"
    (cd core && blood build . --release --target "$1" --emit "$2" -o "$out/$1/$3") || return 1
    file "$out/$1/$3" | sed "s|$root/||"
    exports "$out/$1/$3" "$4" && sh "$root/bridge/tests/names_check.sh" "$out/$1/$3"
}

target() {
    case $1 in
    macos-arm64 | ios-arm64 | ios-sim-arm64 | linux-x64) build "$1" staticlib $lib.a "" ;;
    macos-x64)
        build "$1" cdylib $lib.dylib "" || return 1
        install_name_tool -id @rpath/$lib.dylib "$out/$1/$lib.dylib" 2>/dev/null
        codesign --force --sign - "$out/$1/$lib.dylib" 2>/dev/null
        otool -D "$out/$1/$lib.dylib" | tail -1 ;;
    android-arm64)
        build "$1" cdylib $lib.so -D || return 1
        "$readelf" -dlW "$out/$1/$lib.so" | grep -E 'SONAME|NEEDED|LOAD'
        mkdir -p "$android" && cp "$out/$1/$lib.so" "$android/" && echo "copied to ${android#"$root"/}" ;;
    xcframework)
        rm -rf "$out/NightlifeCore.xcframework"
        set --
        for slice in ios-arm64 ios-sim-arm64 macos-arm64; do
            set -- "$@" -library "$out/$slice/$lib.a" -headers "$out/headers"
        done
        xcodebuild -create-xcframework "$@" -output "$out/NightlifeCore.xcframework" 2>&1 | sed "s|$root/||"
        ls "$out/NightlifeCore.xcframework" && [ -f "$out/NightlifeCore.xcframework/Info.plist" ] ;;
    *) echo "unknown target $1"; return 1 ;;
    esac
}

run() {
    target=$1
    start=$(date +%s)
    if target "$1" > "$logs/$1.log" 2>&1; then verdict=OK; else verdict=FAILED; fi
    echo "$verdict ($(($(date +%s) - start)) s)" > "$logs/$1.verdict"
    rm -f "$logs/exports.$1"
}

[ $# -gt 0 ] || set -- macos-arm64 macos-x64 ios-arm64 ios-sim-arm64 android-arm64 linux-x64 xcframework
rm -f "$logs"/*.verdict
# The targets are independent, except that the XCFramework packs three of them.
export BLOOD_JOBS="${BLOOD_JOBS:-2}"
for t in "$@"; do [ "$t" = xcframework ] || run "$t" & done
wait
for t in "$@"; do [ "$t" != xcframework ] || run "$t"; done
for t in "$@"; do
    echo "== $t: $(cat "$logs/$t.verdict")"
    cat "$logs/$t.log"
    grep -q '^OK' "$logs/$t.verdict" || failed="$failed $t"
done
[ -z "$failed" ] || { echo "failed:$failed"; exit 1; }
