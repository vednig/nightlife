#!/bin/sh
# Core timings on this Mac against the budgets of docs/BRIDGE.md v1.4 and docs/BENCHMARKS.md. A release
# build as shipped (no tuning to this machine). Leave the machine alone while it runs, about 30 s.
# Exit status 1 if a budget is missed.
set -eu
cd "$(dirname "$0")/../../.."
root=$PWD
. bridge/env.sh
out=$root/bridge/out/perf
mkdir -p "$out"
BLOOD_CPU=generic
export BLOOD_CPU
(cd core && blood_alone build . --release --target macos-arm64 --emit staticlib -o "$out/libcore.a") >/dev/null
xcrun clang -std=c11 -D_DARWIN_C_SOURCE -O2 -Wall -Wextra -Werror -Ibridge/include bridge/tests/perf/perf.c "$out/libcore.a" -o "$out/perf"
python3 -I bridge/tests/perf/fixtures.py "$out/fixtures"
echo "$(sysctl -n machdep.cpu.brand_string), macOS $(sw_vers -productVersion), $(git rev-parse --short HEAD)$(git diff --quiet HEAD -- core || echo ' + local changes'), $(pmset -g ps | sed -n "s/.*from '\(.*\)'.*/\1/p"), load$(uptime | sed 's/.*averages*://')"
"$out/perf" "$out"/fixtures/perf-*.docx > "$out/results.jsonl"
python3 -I - "$out/results.jsonl" <<'PY'
import json, sys
rows = [json.loads(line) for line in open(sys.argv[1])]
names = ["open", "open_and_first_view", "key_edit", "key", "enter", "join", "undo", "scroll", "full_layout", "copy_out", "save"]
print(f"{'ms: median / p95 / max':24}" + "".join(f"{r['pages']:>17} pages" for r in rows))
print(" " * 24 + "".join(f"{r['file'][5:-5]:>23}" for r in rows))
for k in names:
    print(f"{k:24}" + "".join(f"{r[k]['median']:9.2f} /{r[k]['p95']:6.2f} /{r[k]['max']:6.2f}" for r in rows))
print("viewport JSON, bytes    " + "".join(f"{r['key_bytes']:23}" for r in rows))
print("full layout JSON, bytes " + "".join(f"{r['full_bytes']:23}" for r in rows))
by = {r["file"][5:8]: r for r in rows}
checks = [("keystroke p95 on 101 pages <= 4 ms", by["101"]["key"]["p95"] <= 4),
          ("keystroke p95 on 202 pages <= 2 x 11 pages", by["202"]["key"]["p95"] <= 2 * by["011"]["key"]["p95"]),
          ("Enter p95 on 101 pages <= 4 ms", by["101"]["enter"]["p95"] <= 4),
          ("join and undo p95 on 101 pages <= 4 ms", max(by["101"]["join"]["p95"], by["101"]["undo"]["p95"]) <= 4),
          ("scroll p95 on 202 pages <= 4 ms", by["202"]["scroll"]["p95"] <= 4),
          ("copying the full layout of 101 pages out p95 <= 0.5 ms", by["101"]["copy_out"]["p95"] <= 0.5),
          ("keystroke p95 in a paragraph of 1 MB <= 4 ms", by["lon"]["key"]["p95"] <= 4),
          ("Enter, join and undo p95 in 100000 paragraphs <= 4 ms", max(by["man"][k]["p95"] for k in ("key", "enter", "join", "undo")) <= 4),
          ("open 101 pages p95 <= 1000 ms (B-02, core part)", by["101"]["open_and_first_view"]["p95"] <= 1000),
          ("save 101 pages p95 <= 800 ms (B-07, core part)", by["101"]["save"]["p95"] <= 800)]
for name, ok in checks:
    print("ok  " if ok else "FAIL", name)
sys.exit(not all(ok for _, ok in checks))
PY
rm -rf "$out/fixtures"
