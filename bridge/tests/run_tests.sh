#!/bin/sh
# Every check of the core and its C ABI, on this Mac. Independent steps run side by side, but for the Blood builds,
# which take turns; with --serial everything runs one after the other. With --no-device the iOS test is built, but no
# simulator is used: the step says NOT RUN. Logs are in bridge/out/test/*.log. Exit status 1
# if any step failed.
# usage: bridge/tests/run_tests.sh [--serial] [--no-device] [fuzz ops per seed]
set -u
cd "$(dirname "$0")/../.."
root=$PWD
. bridge/env.sh
serial=
nodevice=
while :; do
    case ${1:-} in
        --serial) serial=1 ;;
        --no-device) nodevice=1 ;;
        *) break ;;
    esac
    shift
done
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
    if ("$@") > "$t/$name.log" 2>&1; then
        if [ "$name" = ios_sim ] && [ -n "$nodevice" ]; then echo "NOT RUN"; else echo ok; fi
    else echo FAILED; fi > "$t/$name.ended"
    mv "$t/$name.ended" "$t/$name.status"
}
after() { # wait for another step, and fail if it did
    until [ -f "$t/$1.status" ]; do sleep 0.1; done
    grep -qE '^(ok|NOT RUN)' "$t/$1.status" || { echo "$1 failed"; return 1; }
}
core() {
    (cd core && blood_alone build . --emit staticlib "$@") > "$t/build.$name" 2>&1
    built=$?
    tail -3 "$t/build.$name"
    rm -f "$t/build.$name"
    return $built
}

blood_tests() { (cd core && blood_alone test); }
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
# In the source, and in the library just built.
names() { after library && sh bridge/tests/names_check.sh "$t/libcore.a"; }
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
        (cd "$t/probe/core" && blood_alone build . --emit staticlib -o "$t/libprobe.a") &&
        xcrun clang $warn -DNL_TRAP_PROBE bridge/tests/contract_test.c "$t/libprobe.a" -o "$t/contract_probe" &&
        "$t/contract_probe" "$corpus"
}
# The shared libraries for Macs, arm64 (not shipped: a call that only Windows has breaks its build) and
# x86_64 (through Rosetta). The library is found through an rpath in the test: a full path as its name need not fit into it.
mac_dylib() { # mac_dylib TARGET ARCH
    d=$t/$1
    mkdir -p "$d" && (cd core && blood_alone build . --release --target "$1" --emit cdylib -o "$d/libcore.dylib") &&
        install_name_tool -id @rpath/libcore.dylib "$d/libcore.dylib" &&
        codesign --force --sign - "$d/libcore.dylib" 2> /dev/null &&
        xcrun clang -arch "$2" $warn bridge/tests/contract_test.c "$d/libcore.dylib" -Wl,-rpath,"$d" -o "$d/contract_test" &&
        "$d/contract_test" "$corpus"
}
# Every platform lays out, reports and saves the same bytes.
same_bytes() {
    all="contract trap_probe dylib macos_x64"
    want=4
    [ -n "$nodevice" ] || { all="$all ios_sim"; want=5; }
    for other in $all; do after $other || return 1; done
    for other in $all; do echo "$other: $(grep '^digest' "$t/$other.log")"; done
    [ "$(for other in $all; do grep '^digest' "$t/$other.log"; done | sort | uniq -c | awk '{print $1}')" = $want ]
}
# The contract test in an iOS simulator. A device that is shut down stays so: the test needs no services.
ios_sim() {
    device=none
    [ -n "$nodevice" ] || device=$(xcrun simctl list devices available | sed -nE 's/^ +iPhone 1[0-9e]+ \(([0-9A-F-]{36})\).*/\1/p' | head -1)
    [ -n "$device" ] || { echo "no iPhone simulator is installed"; return 1; }
    mkdir -p "$t/ios" && core --release --target ios-sim-arm64 -o "$t/ios/libcore.a" &&
        xcrun --sdk iphonesimulator clang -target arm64-apple-ios17.4-simulator $warn bridge/tests/contract_test.c "$t/ios/libcore.a" -o "$t/ios/contract_test" || return 1
    [ -z "$nodevice" ] || { echo "built, but not run (--no-device)"; return 0; }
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

go() { if [ -n "$serial" ]; then step "$@"; else step "$@" & fi; }
# Each after those it waits for.
go corpus corpus_current
go commands python3 -I core/tools/gen_commands.py --check
go header_diff sh bridge/tests/header_diff.sh
go library library
go names names
go contract contract
go blood_test blood_tests
go trap_probe trap_probe
go dylib mac_dylib macos-arm64 arm64
go macos_x64 mac_dylib macos-x64 x86_64
go ios_sim ios_sim
go same_bytes same_bytes
go fuzz fuzz
go native native
wait
status=0
for name in corpus names commands header_diff blood_test library contract trap_probe dylib macos_x64 ios_sim same_bytes fuzz native; do
    echo "== $name: $(cat "$t/$name.status")"
    cat "$t/$name.log"
    grep -qE '^(ok|NOT RUN)' "$t/$name.status" || status=1
done
rm -rf "$t/probe" "$t/hostile" "$t/macos-arm64" "$t/macos-x64" "$t/ios" "$t"/*.dSYM
exit $status
