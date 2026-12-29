#!/bin/bash
# guard.sh LOG SECONDS CMD...  Runs CMD, stopping it on timeout or when under 1 GB of disk is left.
log=$1; limit=$2; shift 2
set -m
"$@" > "$log" 2>&1 & pid=$!
start=$SECONDS
free() { df -m /System/Volumes/Data | awk 'NR==2{print $4}'; }
while kill -0 $pid 2>/dev/null; do
    sleep 0.5
    if [ "$(free)" -lt 1024 ] || [ $((SECONDS - start)) -gt "$limit" ]; then
        echo "GUARD stopped it: free $(free) MB, $((SECONDS - start))s"; kill -TERM -- -$pid; sleep 1; kill -KILL -- -$pid 2>/dev/null; exit 99
    fi
done
wait $pid; status=$?
echo "exit $status after $((SECONDS - start))s, free $(free) MB"; exit $status
