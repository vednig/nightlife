#!/bin/bash
# test-app.sh Debug|Debug-FAKE OUTPUT_DIR [Class/test ...]
# Runs the hosted macOS tests from an existing build-for-testing and captures the windows they ask for.
set -u
cd "$(dirname "$0")/.."
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
config=$1 out=$2; shift 2
mkdir -p "$out" build
log="$PWD/build/hosted-$config.log"; : > "$log"
only=(-only-testing:NightWordHostedTests); [ $# -gt 0 ] && only=("${@/#/-only-testing:NightWordHostedTests/}")
( tail -n +1 -F "$log" 2>/dev/null | while read -r line; do
    case $line in *"SNAP "*) set -- ${line##*SNAP }; screencapture -x -o -l "$2" "$out/$1.png" ;;
        ACTIVATE*) open "$PWD/build/xcode/Build/Products/$config/NightWord.app"; echo "NOTE open: $?, front: $(lsappinfo info -only name "$(lsappinfo front)")" ;; esac
  done ) > "$log.watch" 2>&1 & watcher=$!
xcodebuild test-without-building -project NightWord.xcodeproj -scheme NightWord -configuration "$config" \
    -destination platform=macOS,arch=arm64 -derivedDataPath build/xcode "${only[@]}" > "$log" 2>&1
status=$?
sleep 1; pkill -P $watcher; kill $watcher 2>/dev/null; wait $watcher 2>/dev/null
grep -E "Test Case.*(passed|failed)|error:|Executed|TIMING|CORRUPT|MENUS|NOTE " "$log" | sort -u
exit $status
