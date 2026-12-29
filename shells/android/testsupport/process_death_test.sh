#!/bin/sh
# Test-only: kill the app with unsaved text and check it is offered back. Needs the debug and test APKs
# installed. Takes the adb serial from ANDROID_SERIAL.
set -u
run() {
    adb shell am instrument -w -r -e death "$1" -e class "org.nightlife.nightword.ProcessDeathTest#$2" \
        org.nightlife.nightword.test/androidx.test.runner.AndroidJUnitRunner
}
first=$(run kill typeAndBeKilled)
echo "$first"
echo "$first" | grep -q "Process crashed" || { echo "FAILED: the app was not killed with a draft written"; exit 1; }
second=$(run recover relaunchAndRecover)
echo "$second"
echo "$second" | grep -q "^OK (1 test)" || { echo "FAILED: the text was not recovered"; exit 1; }
echo "PASSED: unsaved text survived force-stop"
