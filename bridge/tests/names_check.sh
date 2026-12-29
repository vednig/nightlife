#!/bin/sh
# No text that a user can see may name a product of another company (docs/BRIDGE.md, "User-visible
# strings"). Looks at every string literal of the core and of nightlife.h, except in tests, and at all text
# in the built libraries given: an old library can hold what the source no longer says.
# usage: bridge/tests/names_check.sh [library...]
set -eu
cd "$(dirname "$0")/../.."
names='Microsoft|MICROSOFT|Word|WORD|Excel|EXCEL|PowerPoint|POWERPOINT|Office|OFFICE|365'
found() { grep -nE "\"[^\"]*(^|[^A-Za-z0-9])($names)([^A-Za-z0-9]|\$)[^\"]*\"" "$@"; }
# The check itself: it must see a name when there is one.
echo 'fail bad(E_FORMAT, "not a Word document")' | found > /dev/null
files=$(find core bridge/include -name .blood -prune -o -path core/tools -prune -o \( -name '*.blood' -o -name '*.h' \) ! -name '*_tests.blood' -print)
# shellcheck disable=SC2086  # a list of paths without spaces
if found $files; then echo "a string names a product of another company"; exit 1; fi
# Traps carry source positions, and a line 365 is no product.
in_library() { strings -a "$1" | grep -E "(^|[^A-Za-z0-9])($names)([^A-Za-z0-9]|\$)" | grep -vE '^[A-Za-z0-9_./-]+\.blood:365$'; }
for lib; do
    strings -a "$lib" | grep -q 'legacy .doc format' || { echo "$lib: the messages of the core are not in it"; exit 1; }
    if in_library "$lib"; then echo "$lib names a product of another company"; exit 1; fi
done
echo "names: OK, $(echo "$files" | wc -l | tr -d ' ') files, $# libraries"
