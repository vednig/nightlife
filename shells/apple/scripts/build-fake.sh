#!/bin/sh
# Builds the TEST-ONLY core double for macOS and the iOS simulator into build/fake/<sdk>/.
set -eu
cd "$(dirname "$0")/.."
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
build() { # sdk, target triple
    out="build/fake/$1"
    mkdir -p "$out"
    xcrun --sdk "$1" clang++ -std=c++20 -O1 -Wall -target "$2" -c testsupport/nightlife_FAKE_core.cpp -o "$out/fake.o"
    rm -f "$out/libnightlife_core_FAKE.a"
    xcrun --sdk "$1" libtool -static -o "$out/libnightlife_core_FAKE.a" "$out/fake.o"
}
build macosx arm64-apple-macos15.0 &
build iphonesimulator arm64-apple-ios17.4-simulator &
wait
ls build/fake/macosx/libnightlife_core_FAKE.a build/fake/iphonesimulator/libnightlife_core_FAKE.a
