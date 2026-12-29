#!/bin/sh
# Every check of the core and its C ABI, on this Mac. Independent steps run side by side; logs are in
# bridge/out/test/*.log. Exit status 1 if any step failed.
# usage: bridge/tests/run_tests.sh [fuzz ops per seed]
set -u
cd "$(dirname "$0")/../.."
root=$PWD
. bridge/env.sh
export BLOOD_JOBS="${BLOOD_JOBS:-3}"
ops=${1:-100000}
t=$root/bridge/out/test
llvm=$BLOOD_LLVM_BIN
sdk=$(xcrun --show-sdk-path)
san="-fsanitize=address,undefined -fno-sanitize-recover=all"
warn="-std=c11 -Wall -Wextra -Werror -Ibridge/include"
corpus=tests/corpus/docx
mkdir -p "$t"
rm -f "$t"/*.log "$t"/*.status "$t"/*.ended "$t"/*.a

step() { # step NAME COMMAND...   NAME.status appears only once the command has ended
    name=$1
    shift
    if "$@" > "$t/$name.log" 2>&1; then echo ok; else echo FAILED; fi > "$t/$name.ended"
    mv "$t/$name.ended" "$t/$name.status"
}
after() { # wait for another step, and fail if it did
    until [ -f "$t/$1.status" ]; do sleep 0.1; done
    grep -q '^ok' "$t/$1.status" || { echo "$1 failed"; return 1; }
}
core() { (cd core && blood build . --emit staticlib "$@") | tail -3; }

blood_tests() { (cd core && blood test); }
corpus_current() { python3 -I tests/corpus/build_corpus.py --check; }
library() { core --release -o "$t/libcore.a"; }
contract() {
    # shellcheck disable=SC2086
    after library &&
        xcrun clang $warn bridge/tests/contract_test.c "$t/libcore.a" -o "$t/contract_test" &&
        "$t/contract_test" "$corpus" || return 1
    # shellcheck disable=SC2086
    xcrun clang $warn bridge/tests/roundtrip.c "$t/libcore.a" -o "$t/roundtrip" &&
        python3 -I bridge/tests/roundtrip.py "$t/roundtrip" "$corpus" "$t" || return 1
    # shellcheck disable=SC2086
    xcrun clang $warn -O1 -g0 bridge/tests/fuzz_api.c "$t/libcore.a" -lz -o "$t/fuzz_plain" &&
        "$t/fuzz_plain" "$corpus" $((ops * 5)) 5
}
# Widths of the core against CoreText, and files made to exhaust a reader.
native() {
    # shellcheck disable=SC2086
    after library &&
        xcrun clang $warn -framework CoreText -framework CoreFoundation bridge/tests/native_width.c "$t/libcore.a" -o "$t/native_width" &&
        "$t/native_width" core/fonts &&
        xcrun clang $warn -D_DARWIN_C_SOURCE bridge/tests/limits.c "$t/libcore.a" -o "$t/limits" &&
        python3 -I tests/corpus/hostile.py "$t/hostile" && python3 -I bridge/tests/limits.py "$t/limits" "$t/hostile"
}
# The same contract test against a scratch copy of the core that also exports a function that traps.
trap_probe() {
    mkdir -p "$t/probe/tests" && rsync -a --delete --exclude .blood core/ "$t/probe/core/" &&
        cp bridge/tests/trap_probe.blood "$t/probe/core/bridge/" && cp bridge/tests/save_probe.blood "$t/probe/core/codecs/docx/" &&
        (cd "$t/probe/core" && blood build . --emit staticlib -o "$t/libprobe.a") &&
        xcrun clang $warn -DNL_TRAP_PROBE bridge/tests/contract_test.c "$t/libprobe.a" -o "$t/contract_probe" &&
        "$t/contract_probe" "$corpus"
}
# The shared library of this Mac, which is not shipped: a call that only Windows has breaks its build.
dylib() {
    mkdir -p "$t/dylib" && (cd core && blood build . --release --emit cdylib -o "$t/dylib/libcore.dylib") | tail -1 &&
        install_name_tool -id "$t/dylib/libcore.dylib" "$t/dylib/libcore.dylib" 2> /dev/null &&
        codesign --force --sign - "$t/dylib/libcore.dylib" 2> /dev/null &&
        xcrun clang $warn bridge/tests/contract_test.c "$t/dylib/libcore.dylib" -o "$t/dylib/contract_test" &&
        "$t/dylib/contract_test" "$corpus"
}
# The contract test in an iOS simulator. A device that is shut down stays so: the test needs no services.
ios_sim() {
    device=$(xcrun simctl list devices available | sed -nE 's/^ +iPhone 1[0-9e]+ \(([0-9A-F-]{36})\).*/\1/p' | head -1)
    [ -n "$device" ] || { echo "no iPhone simulator is installed"; return 1; }
    mkdir -p "$t/ios" && core --release --target ios-sim-arm64 -o "$t/ios/libcore.a" &&
        xcrun --sdk iphonesimulator clang -target arm64-apple-ios17.4-simulator $warn bridge/tests/contract_test.c "$t/ios/libcore.a" -o "$t/ios/contract_test" &&
        xcrun simctl spawn --standalone "$device" "$t/ios/contract_test" "$root/$corpus" || return 1
    xcrun simctl list devices | grep "$device"
}
# ASan and UBSan in the harness, ASan in the Blood code too. Needs the LLVM that Blood uses.
fuzz() {
    core --asan -o "$t/libcore_asan.a" &&
        "$llvm/clang" -isysroot "$sdk" $warn $san -O1 -g bridge/tests/fuzz_api.c "$t/libcore_asan.a" -lz -o "$t/fuzz_asan" &&
        "$llvm/clang" -isysroot "$sdk" $warn $san -DNL_LEAK -O1 bridge/tests/fuzz_api.c "$t/libcore_asan.a" -lz -o "$t/fuzz_leak" || return 1
    # One byte lost per save must be noticed.
    if "$t/fuzz_leak" "$corpus" 0 > "$t/fuzz.leak" 2>&1; then echo "the leak check misses a leak"; return 1; fi
    grep "heap grows" "$t/fuzz.leak" | sed "s/^/planted leak found: /" || return 1
    pids=
    for seed in 1 2 3; do
        "$t/fuzz_asan" "$corpus" "$ops" $seed > "$t/fuzz.$seed" 2>&1 &
        pids="$pids $!"
    done
    bad=0
    for p in $pids; do wait "$p" || bad=1; done
    cat "$t"/fuzz.[123]
    rm -f "$t"/fuzz.[123]
    return $bad
}

step corpus corpus_current &
step names sh bridge/tests/names_check.sh &
step commands python3 -I core/tools/gen_commands.py --check &
step header_diff sh bridge/tests/header_diff.sh &
step blood_test blood_tests &
step library library &
step contract contract &
step trap_probe trap_probe &
step fuzz fuzz &
step native native &
step dylib dylib &
step ios_sim ios_sim &
wait
status=0
for name in corpus names commands header_diff blood_test library contract trap_probe dylib ios_sim fuzz native; do
    echo "== $name: $(cat "$t/$name.status")"
    cat "$t/$name.log"
    grep -q '^ok' "$t/$name.status" || status=1
done
rm -rf "$t/probe" "$t/hostile" "$t/dylib" "$t/ios" "$t"/*.dSYM
exit $status
