#!/bin/sh
# Test-only: build the JNI glue plus a core for this Mac and run the shared contract checks on the JVM.
#   testsupport/host_tests.sh fake                  uses nightlife_FAKE_core.c
#   testsupport/host_tests.sh real [REPO_ROOT]      builds REPO_ROOT/core with Blood (default: this repo)
#                                                   and walks REPO_ROOT/tests/corpus/docx if present
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
# No raw logcat and no token, URI, account or path in the committed logs.
python3 -I "$here/testsupport/log_hygiene_test.py"
python3 -I "$here/testsupport/log_hygiene.py" check
kind=${1:?usage: host_tests.sh fake|real [repo-root]}
repo=${2:-$here/../..}
out=$here/build/host/$kind
jh=${JAVA_HOME:-$(/usr/libexec/java_home -v 21)}
rm -rf "$out" && mkdir -p "$out"
jni="-I$jh/include -I$jh/include/darwin"
if [ "$kind" = fake ]; then
    inc=$here/testsupport/contract
    clang -shared -fPIC -I"$inc" -I"$here/testsupport" "$here/testsupport/nightlife_FAKE_core.c" -lz -o "$out/libnightlife_core.dylib"
else
    inc=$repo/bridge/include
    . "$repo/bridge/env.sh"
    (cd "$repo/core" && blood build . --emit cdylib -o "$out/libnightlife_core.dylib")
fi
install_name_tool -id @rpath/libnightlife_core.dylib "$out/libnightlife_core.dylib"
clang -shared -fPIC -Wall -Wextra -Werror -Wno-unused-parameter $jni -I"$inc" "$here/app/src/main/cpp/nightlife_jni.c" \
    -L"$out" -lnightlife_core -Wl,-rpath,@loader_path -o "$out/libnightlife_jni.dylib"
cd "$here"
corpus=""
[ "$kind" = real ] && [ -d "$repo/tests/corpus/docx" ] && corpus="-PnlCorpus=$repo/tests/corpus/docx"
JAVA_HOME=$jh ./gradlew testDebugUnitTest --rerun-tasks -PnlHostLib="$out" -PnlHostCore="$kind" $corpus
