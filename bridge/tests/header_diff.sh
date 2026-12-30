#!/bin/sh
# The prototypes in nightlife.h, the ones Blood emits and the ones in docs/BRIDGE.md must be identical.
set -eu
cd "$(dirname "$0")/../.."
. bridge/env.sh
out=bridge/out/header
mkdir -p "$out"
(cd core && blood_alone build . --emit staticlib --emit-header "../$out/generated.h" -o "../$out/libheader.a") >/dev/null

# Print each nl_* prototype on one line, without comments, `extern` or varying white space, sorted.
prototypes() {
    python3 -I - "$1" <<'PY'
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
if sys.argv[1].endswith(".md"):
    text = "\n".join(b for b in re.findall(r"```c\n(.*?)```", text, re.S) )
text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
found = re.findall(r"\b(u?int32_t)\s+(nl_\w+)\s*\(([^)]*)\)\s*;", text)
lines = set()
for ret, name, args in found:
    args = re.sub(r"\s+", " ", args).strip()
    args = re.sub(r"\s*\*\s*", " *", args)
    lines.add((name, f"{ret} {name}({args});"))
print("\n".join(line for _, line in sorted(lines)))
PY
}
prototypes "$out/generated.h" > "$out/generated.txt"
prototypes bridge/include/nightlife.h > "$out/normative.txt"
prototypes docs/BRIDGE.md > "$out/contract.txt"
diff -u "$out/normative.txt" "$out/generated.txt"
diff -u "$out/contract.txt" "$out/normative.txt"
n=$(wc -l < "$out/normative.txt" | tr -d ' ')
[ "$n" -eq 28 ] || { echo "expected 28 prototypes, found $n"; exit 1; }
echo "header_diff: OK, $n prototypes identical in BRIDGE.md, nightlife.h and the generated header"
