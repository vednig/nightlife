#!/bin/sh
# The contract test on Android arm64: on the device or emulator adb sees, or else on an emulator that
# this script starts without a window, without keeping any change to it, and stops again.
# Needs bridge/out/android-arm64 (bridge/build_all.sh android-arm64).
# usage: bridge/tests/android.sh [AVD name]
set -eu
cd "$(dirname "$0")/../.."
. bridge/env.sh
sdk=${ANDROID_HOME:-$HOME/Library/Android/sdk}
adb=$sdk/platform-tools/adb
t=bridge/out/test/android
pid=
free_mb() { df -m . | awk 'NR == 2 {print $4}'; }
stop() {
    [ -z "$pid" ] || { kill "$pid" 2> /dev/null; wait "$pid" 2> /dev/null; } || true
    rm -rf "$t"
}
trap stop EXIT
mkdir -p "$t"
clang=$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/darwin-x86_64/bin/clang
"$clang" --target=aarch64-linux-android28 -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Ibridge/include bridge/tests/contract_test.c \
    bridge/out/android-arm64/libnightlife_core.so -Wl,-rpath,'$ORIGIN' -o "$t/contract_test"
serial=$("$adb" devices | awk '$2 == "device" {print $1; exit}')
if [ -z "$serial" ]; then
    avd=${1:-$("$sdk/emulator/emulator" -list-avds | grep -v ' ' | head -1)}
    [ -n "$avd" ] || { echo "no device and no emulator image"; exit 1; }
    [ "$(free_mb)" -gt 1500 ] || { echo "$(free_mb) MB free; an emulator needs more"; exit 1; }
    serial=emulator-5584
    "$sdk/emulator/emulator" -avd "$avd" -port 5584 -read-only -no-window -no-audio -no-boot-anim -no-snapshot-save -memory 1536 > "$t/emulator.log" 2>&1 &
    pid=$!
    n=0
    until [ "$("$adb" -s $serial shell getprop sys.boot_completed 2> /dev/null | tr -d '\r')" = 1 ]; do
        n=$((n + 1))
        kill -0 "$pid" 2> /dev/null && [ $n -lt 90 ] && [ "$(free_mb)" -gt 700 ] || { tail -5 "$t/emulator.log"; echo "the emulator did not start; $(free_mb) MB free"; exit 1; }
        sleep 2
    done
fi
dir=/data/local/tmp/nightlife_contract
"$adb" -s "$serial" shell "rm -rf $dir && mkdir -p $dir"
"$adb" -s "$serial" push "$t/contract_test" bridge/out/android-arm64/libnightlife_core.so tests/corpus/docx tests/corpus/refused-commit.docx "$dir/" > /dev/null
status=0
"$adb" -s "$serial" shell "cd $dir && ./contract_test docx" > "$t/log" || status=$?
cat "$t/log"
# run_tests.sh leaves what this Mac got.
if [ -f bridge/out/test/contract.log ]; then
    if [ "$(grep '^digest' "$t/log" | tr -d '\r')" = "$(grep '^digest' bridge/out/test/contract.log)" ]; then echo "same bytes as on this Mac"; else echo "other bytes than on this Mac"; status=1; fi
fi
echo "$("$adb" -s "$serial" shell 'echo "Android $(getprop ro.build.version.release), $(getprop ro.product.cpu.abi), $(getprop ro.product.model)"')"
"$adb" -s "$serial" shell "rm -rf $dir"
exit $status
