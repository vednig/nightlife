# Source this before any Blood command (values from docs/ORCHESTRATION.md; existing ones win).
export PATH="$HOME/.local/blood:/opt/homebrew/opt/lld/bin:/opt/homebrew/opt/llvm/bin:$PATH"
export BLOOD_LLVM_BIN="${BLOOD_LLVM_BIN:-/opt/homebrew/opt/llvm/bin}"
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
export ANDROID_NDK_HOME="${ANDROID_NDK_HOME:-$HOME/Library/Android/sdk/ndk/29.0.13846066}"
