#!/bin/sh
# Test-only: kill the app at chosen points and check what the next start offers. Needs the debug and
# test APKs installed. Takes the adb serial from ANDROID_SERIAL.
set -u
run() { # phase, test, then any further `am instrument` arguments
    phase=$1 test=$2
    shift 2
    adb shell am instrument -w -r -e death "$phase" "$@" -e class "org.nightlife.nightword.ProcessDeathTest#$test" \
        org.nightlife.nightword.test/androidx.test.runner.AndroidJUnitRunner
}
kill_then_check() { # label, phase, test, argument name, argument value, checking phase, checking test
    first=$(run "$2" "$3" -e "$4" "$5")
    echo "$first"
    echo "$first" | grep -q "Process crashed" || { echo "FAILED $1: the app was not killed"; exit 1; }
    second=$(run "$6" "$7")
    echo "$second"
    echo "$second" | grep -q "^OK (1 test)" || { echo "FAILED $1: not recovered"; exit 1; }
    echo "PASSED $1"
}
# An edit, killed at once and at points up to well past the sync delay.
for after in 0 20 100 500 1500; do
    kill_then_check "edit, killed after $after ms" type typeAndBeKilled after "$after" recover relaunchAndRecover
done
# A save, killed with the file truncated and with part of the new bytes in it.
for keep in 0 50 100; do
    kill_then_check "save killed with $keep% written, restore" save saveAndBeKilled keep "$keep" restore relaunchAndRestore
done
kill_then_check "save killed with 0% written, keep new" save saveAndBeKilled keep 0 keep relaunchAndKeepTheNewVersion
echo "PASSED: all process-death cases"
