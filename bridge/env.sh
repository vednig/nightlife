# Source this before any Blood command (values from docs/ORCHESTRATION.md; existing ones win).
export PATH="$HOME/.local/blood:/opt/homebrew/opt/lld/bin:/opt/homebrew/opt/llvm/bin:$PATH"
export BLOOD_LLVM_BIN="${BLOOD_LLVM_BIN:-/opt/homebrew/opt/llvm/bin}"
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
export ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/29.0.13846066}"

# Blood, one command at a time for all scripts and checkouts of this user: builds share ~/.cache/blood, and two at once
# can fail with "refusing build cursor lock". A command that meets one started by hand waits and tries again.
blood_alone() {
    blood_out=$(mktemp "${TMPDIR:-/tmp}/nightlife-blood.XXXXXX") || return 1
    for blood_try in 1 2 3 4 5 6; do
        blood_status=0
        if [ -x /usr/bin/lockf ]; then
            /usr/bin/lockf -k "${TMPDIR:-/tmp}/nightlife-blood.lock" blood "$@" > "$blood_out" 2>&1 || blood_status=$?
        else
            blood "$@" > "$blood_out" 2>&1 || blood_status=$?
        fi
        [ $blood_status -ne 0 ] && grep -q "refusing .* cursor" "$blood_out" || break
        echo "another build holds the cache, try $blood_try"
        sleep $((blood_try * 5))
    done
    cat "$blood_out"
    rm -f "$blood_out"
    return $blood_status
}
