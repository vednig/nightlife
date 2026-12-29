"""Hostile files must cost time and memory in proportion: opened or refused, never a hang or a flood.

usage: python3 -I limits.py LIMITS_BINARY HOSTILE_DIR
Each file gets a process of its own. Bounds are CPU time, which other programs disturb little.
"""
import concurrent.futures
import pathlib
import subprocess
import sys

FORMAT, UNSUPPORTED = 4, 5
# file: (statuses allowed at open, ms to open, ms to insert, peak MB)
BOUNDS = {
    "sec01-declarations": ({0, UNSUPPORTED}, 1000, 100, 256),
    "sec01-few-declarations": ({0, UNSUPPORTED}, 1000, 100, 256),
    "sec02-paragraphs-4m": ({UNSUPPORTED}, 1500, 0, 512),
    "sec02-paragraphs-10m": ({UNSUPPORTED}, 1500, 0, 512),
    # Under the paragraph limit, so it opens. While saving, the copy that is read back exists as well.
    "sec02-paragraphs-400k": ({0}, 1500, 100, 640),
    "sec02-big-parts": ({UNSUPPORTED}, 1500, 0, 512),
    "sec03-names": ({0, UNSUPPORTED}, 1500, 100, 512),
    "perf002-names-100k": ({0}, 200, 100, 256),
    "perf002-names-200k": ({0}, 400, 100, 256),
    "sec04-overrides": ({0, UNSUPPORTED}, 1000, 100, 256),
    "sec05-runs-200k": ({0}, 1000, 100, 256),
    "perf003-runs-40k": ({0}, 300, 10, 128),
    "ba01-spaces-2m": ({0}, 1000, 100, 512),
    "deep-nesting": ({0, FORMAT, UNSUPPORTED}, 1000, 100, 512),
}


def run(binary, path):
    try:
        done = subprocess.run([binary, path], capture_output=True, text=True, timeout=50)
    except subprocess.TimeoutExpired:
        return None, "no answer in 50 s"
    if done.returncode:
        return None, f"exit status {done.returncode}: {done.stdout[-300:]}{done.stderr[-300:]}"
    return {k: float(v) for k, v in (p.split("=") for p in done.stdout.split())}, None


def judge(name, got):
    if name.startswith("sec06"):
        return [] if got["open_status"] == FORMAT else ["a hostile part name was accepted"]
    allowed, open_ms, insert_ms, peak = BOUNDS[name]
    bad = []
    if got["open_status"] not in allowed:
        bad.append(f"open status {got['open_status']:.0f}")
    if got["open_ms"] > open_ms:
        bad.append(f"open took over {open_ms} ms")
    if got.get("insert_ms", 0) > insert_ms:
        bad.append(f"the insertion took over {insert_ms} ms")
    if got["peak_mb"] > peak:
        bad.append(f"peak memory over {peak} MB")
    # Whatever opens must also lay out, save and report.
    if got["open_status"] == 0 and any(got.get(f"{s}_status") != 0 for s in ("insert", "commit", "layout", "save", "report")):
        bad.append("a later step failed")
    return bad


binary, folder = sys.argv[1], pathlib.Path(sys.argv[2])
paths = sorted(folder.glob("*.docx"))
missing = set(BOUNDS) - {p.stem for p in paths}
failed = bool(missing)
with concurrent.futures.ThreadPoolExecutor(3) as pool:
    for path, (got, error) in zip(paths, pool.map(lambda p: run(binary, p), paths)):
        bad = [error] if error else judge(path.stem, got)
        failed |= bool(bad)
        shown = " ".join(f"{k}={v:g}" for k, v in (got or {}).items())
        print(f"{'FAIL' if bad else 'ok  '} {path.stem} ({path.stat().st_size} bytes): {shown}{' -- ' if bad else ''}{'; '.join(bad)}")
print(f"limits: {len(paths)} hostile files{', missing: ' + ', '.join(sorted(missing)) if missing else ''}, {'FAILED' if failed else 'all within bounds'}")
sys.exit(failed)
