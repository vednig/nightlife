#!/bin/sh
# Fails if a tracked image or font is missing from PROVENANCE.md, or its SHA-256 differs from the one recorded.
set -eu
cd "$(dirname "$0")/.."
status=0 count=0
for file in $(git ls-files | grep -iE '\.(svg|png|jpe?g|gif|pdf|icns|ttf|otf|woff2?)$|/OFL\.txt$'); do
    count=$((count + 1))
    grep -qF "| \`$file\` | \`$(shasum -a 256 "$file" | cut -d' ' -f1)\` |" PROVENANCE.md || { echo "not recorded or changed: $file"; status=1; }
done
echo "$count assets checked"; exit $status
