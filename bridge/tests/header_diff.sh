#!/bin/sh
# The prototypes in nightlife.h, the ones Blood emits and the ones in docs/BRIDGE.md must be identical.
set -eu
cd "$(dirname "$0")/../.."
. bridge/env.sh
out=bridge/out/header
mkdir -p "$out"
(cd core && blood build . --emit staticlib --emit-header "../$out/generated.h" -o "../$out/libheader.a") >/dev/null

# Print each nl_* prototype on one line, without comments, `extern` or varying white space, sorted.
prototypes() {
    python3 -I - "$1" <<'PY'
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
if sys.argv[1].endswith(".md"):
    text = "\n".join(b for b in re.findall(r"```c\n(.*?)```", text, re.S) if "nl_abi_version" in b)
text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
found = re.findall(r"\b(u?int32_t)\s+(nl_\w+)\s*\(([^)]*)\)\s*;", text)
for ret, name, args in sorted(found, key=lambda f: f[1]):
    args = re.sub(r"\s+", " ", args).strip()
    args = re.sub(r"\s*\*\s*", " *", args)
    print(f"{ret} {name}({args});")
PY
}
prototypes "$out/generated.h" > "$out/generated.txt"
prototypes bridge/include/nightlife.h > "$out/normative.txt"
prototypes docs/BRIDGE.md > "$out/contract.txt"
diff -u "$out/normative.txt" "$out/generated.txt"
diff -u "$out/contract.txt" "$out/normative.txt"
n=$(wc -l < "$out/normative.txt" | tr -d ' ')
[ "$n" -eq 25 ] || { echo "expected 25 prototypes, found $n"; exit 1; }
echo "header_diff: OK, $n prototypes identical in BRIDGE.md, nightlife.h and the generated header"
