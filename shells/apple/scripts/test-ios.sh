#!/bin/bash
# test-ios.sh SIMULATOR_UDID Debug|Debug-FAKE OUTPUT_DIR [Class/test ...]
# Runs the iOS UI and in-app (MobileHostedTests) tests on a booted simulator from an existing build-for-testing. Fixtures go in the
# app's Documents folder; NL_ITERATIONS repeats each test; screenshots attached by the tests are written to OUTPUT_DIR.
set -u
cd "$(dirname "$0")/.."
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
device=$1 config=$2 out=$3; shift 3
id=org.nightlife.nightword.mobile
app="build/xcode/Build/Products/$config-iphonesimulator/NightWord.app"
mkdir -p "$out"
xcrun simctl install "$device" "$app" || exit 1
documents="$(xcrun simctl get_app_container "$device" $id data)/Documents"
mkdir -p "$documents"
cp UITests/Fixtures/{sample,table,corrupt,long,refused-commit,content-controls,crowded-paragraph,tracked-ends}.docx "$documents/"
cp UITests/Fixtures/sample.docx "$documents/editing.docx" # the only one a test saves into
only=(); for test in "$@"; do case $test in MobileHostedTests*) bundle=NightWordMobileHostedTests ;; *) bundle=NightWordMobileUITests ;; esac
    only+=("-only-testing:$bundle/$test"); done
result="build/ios-$config-$$.xcresult"; rm -rf "$result"
xcodebuild test-without-building -project NightWord.xcodeproj -scheme NightWordMobile -configuration "$config" \
    -destination "platform=iOS Simulator,id=$device" -derivedDataPath build/xcode -resultBundlePath "$result" \
    -parallel-testing-enabled NO ${NL_ITERATIONS:+-test-iterations "$NL_ITERATIONS"} ${only[@]+"${only[@]}"} > "build/ui-$config-$device.log" 2>&1
status=$?
shots=$(mktemp -d "$PWD/build/shots.XXXX")
xcrun xcresulttool export attachments --path "$result" --output-path "$shots" > /dev/null
python3 -I - "$shots" "$out" <<'P'
import json, pathlib, re, shutil, sys
source, out = map(pathlib.Path, sys.argv[1:])
for test in json.loads((source / "manifest.json").read_text()):
    for item in test["attachments"]:
        name = re.sub(r"_\d+_[0-9A-F-]{36}(?=\.)", "", item["suggestedHumanReadableName"])
        if name.endswith(".png"): shutil.copy(source / item["exportedFileName"], out / name)
P
rm -rf "$shots" "$result"
grep -E "Test Case.*(passed|failed)|error:|Executed|NOTE " "build/ui-$config-$device.log" | sort -u
exit $status
