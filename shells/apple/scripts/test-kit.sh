#!/bin/sh
# Runs the NightlifeKit tests against a core: `test-kit.sh fake` or `test-kit.sh real`.
set -eu
cd "$(dirname "$0")/.."
export DEVELOPER_DIR="${DEVELOPER_DIR:-/Applications/Xcode.app/Contents/Developer}"
case "${1:-real}" in
    fake) dir="$PWD/build/fake/macosx" lib=nightlife_core_FAKE extra="-Xlinker -lz -Xlinker -lc++" ;;
    real) dir="$PWD/build/core/macosx" lib=nightlife_core extra="-Xlinker -U -Xlinker _nl_doc_layout_range" ;;
    *) echo "usage: $0 fake|real" >&2; exit 64 ;;
esac
export NL_CORE_UNDER_TEST="${1:-real}"
exec xcrun swift test --package-path NightlifeKit --scratch-path "build/kit-${1:-real}" \
    --disable-index-store -debug-info-format none \
    -Xswiftc -module-cache-path -Xswiftc "$PWD/build/ModuleCache.noindex" \
    -Xlinker "-L$dir" -Xlinker "-l$lib" $extra
