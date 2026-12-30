"""Hostile files must cost time and memory in proportion: opened or refused, never a hang or a flood. And
whatever opens must save and open again, whether an edit was accepted or refused.

usage: python3 -I limits.py LIMITS_BINARY HOSTILE_DIR
Each run gets a process of its own, three side by side. Times are CPU time, but neighbours still slow a run
down through caches and clock speed: one that misses nothing but a time is repeated alone, once, and that counts.
"""
import concurrent.futures
import pathlib
import subprocess
import sys

OK, FORMAT, UNSUPPORTED = 0, 4, 5
OPEN_MS, PEAK_MB = 2000, 512
# Status that a step may have besides 0: an edit may be refused, and so may a layout of the whole document.
MAY_REFUSE = {"letter", "keys", "type", "paste", "delete", "bold", "layout", "enter", "clear"}
# ms for a step on any file; `keys` is the slowest of its keystrokes, each with the layout of one screen.
STEP_MS = {"letter": 100, "keys": 100, "type": 100, "paste": 500, "delete": 200, "bold": 200, "layout": 2000, "range": 500,
           "save": 1000, "report": 500, "undo": 100, "reopen": OPEN_MS, "enter": 200, "clear": 500, "halve": 200}
KEYS = "keys:100 save reopen"
# Runs besides the usual one, from the findings' reproductions.
MORE = {
    "sec14-insertion-fits": [KEYS],
    "sec15-empty-200k": ["delete:1:200000 save reopen"],
    "sec16-drawings-200k": [KEYS],
    "sec16-drawings-fit": [KEYS],
    "sec16-text-2m": [KEYS],
    "sec16-text-6m": [KEYS],
    "sec02-text-16m": [KEYS],
    "sec17-style-1m": ["paste:4000:3 save reopen", "paste:20:3 save reopen"],
    "sec17-alias-1m": ["paste:4000:3 save reopen"],
    "sec18-part-64m": ["type:200 save reopen"],
    "sec18-nodes-4m": ["bold save reopen"],
    "sec18-paragraphs-300k": ["paste:2:0 save reopen"],
    "sec18-ampersands-2m": [KEYS],
    "sec21-fat-runs": ["bold", "delete:0:1", "paste:1:1", "enter:1", "clear save reopen"],
    "sec21-fat-paragraphs": ["bold delete:0:1 enter:1 save reopen", "clear letter save reopen"],
    "sec21-fat-fits": ["bold undo delete:0:1 undo enter:1 undo paste:1:1 undo clear letter save reopen"],
    "sec28-beside-fat": ["letter save reopen", "letter report", "enter:5 bold undo keys:20 save reopen"],
    "sec32-root60": ["enter:1 save"],
    "sec32-rootfat100": ["enter:1 save"],
    "sec32-root-fits": ["enter:1 letter save reopen"],
    "sec32-names-fit": ["enter:1 letter save reopen"],
    "sec23-proof-5000": ["clear letter keys:100 save reopen", "clear undo save reopen"],
    "sec23-pictures-1800": ["clear letter keys:100 save reopen", "clear undo save reopen"],
    "sec24-text-7m": ["enter:2000000 enter:1000 enter:1 save reopen", "enter:3000000 save reopen", "halve save reopen"],
    "joined-names": ["delete:1:1 save report undo reopen"],
    "ff18-ends-many": ["enter:0 letter save reopen"],
    "ff18-ends-each": ["delete:0:1 enter:0 save report undo reopen"],
    "ff16-runs": ["enter:1 delete:0:2 save report reopen"],
    "ff14-locked": [KEYS],
    "ff14-prompts": [KEYS],
    "ff14-prompts-deep": [KEYS],
    "ff15-ascii": [KEYS],
    "ff19-large": [KEYS, "enter:1 bold delete:0:1 save reopen"],
    "ff19-many": [KEYS],
    "ff19-fits": [KEYS, "enter:1 save reopen"],
}
# Other than the bounds above, tighter but for ff19-many: {step: ms}, "peak": MB, "open": ms, "status": what open must return.
TIGHT = {
    "perf002-names-100k": {"open": 200},
    "perf002-names-200k": {"open": 400},
    "perf003-runs-40k": {"open": 300, "letter": 10, "peak": 128},
    "sec05-runs-200k": {"status": OK, "peak": 256},
    "sec02-letters-200k": {"status": OK},
    "sec13-settings": {"status": OK, "peak": 256},
    "sec14-insertion-fits": {"status": OK, "report": 200, "edits": True},
    "sec14-insertion-long": {"report": 200},
    "sec14-insertion-many": {"report": 200},
    "sec15-empty-200k": {"status": OK, "edits": True},
    "sec16-drawings-fit": {"status": OK, "edits": True},
    "sec16-text-2m": {"status": OK, "edits": True},
    "sec17-style-1m": {"status": OK, "letter": 20},
    "sec17-alias-1m": {"status": OK, "letter": 20},
    "sec18-paragraphs-300k": {"status": OK, "edits": True},
    "sec18-ampersands-2m": {"status": OK, "edits": True},
    "sec21-fat-runs": {"status": OK},
    "sec21-fat-paragraphs": {"status": OK},
    "sec21-fat-fits": {"status": OK, "edits": True},
    "sec28-beside-fat": {"status": OK, "edits": True},
    "sec22-scopes": {"status": UNSUPPORTED, "peak": 450},
    "sec32-root60": {"status": UNSUPPORTED},
    "sec32-rootfat100": {"status": UNSUPPORTED},
    "sec32-body60": {"status": UNSUPPORTED},
    "sec32-root-fits": {"status": OK, "edits": True},
    "sec32-names-fit": {"status": OK, "edits": True},
    "sec23-proof-5000": {"status": OK, "edits": True, "peak": 128},
    "sec23-pictures-1800": {"status": OK, "edits": True, "peak": 128},
    "sec24-text-7m": {"status": OK, "peak": 200},
    "joined-names": {"status": OK, "edits": True},
    "ba01-spaces-2m": {"status": OK, "edits": True},
    "ff18-ends-each": {"status": OK},
    "ff16-runs": {"status": OK},
    "ff14-locked": {"status": OK},
    "ff14-prompts": {"status": OK, "edits": True},
    "ff13-spaces": {"status": OK, "edits": True},
    "ff15-ascii": {"status": OK, "edits": True},
    # Wider: 100,000 prefixes with two meanings each. A commit reads the whole file again there, so it costs what opening costs.
    "ff19-many": {"status": OK, "edits": True, "letter": 300, "keys": 300},
    "ff19-large": {"status": OK, "edits": True},
    "ff19-fits": {"status": OK, "edits": True},
}
FILES = 89


def run(binary, path, steps):
    try:
        done = subprocess.run([binary, path, *steps.split()], capture_output=True, text=True, timeout=60)
    except subprocess.TimeoutExpired:
        return None, "no answer in 60 s"
    out = dict(p.split("=") for p in done.stdout.split())
    got = {k: tuple(float(x) for x in v.split(",")) for k, v in out.items()}
    if done.returncode == 3:
        return got, "stopped: over 1.5 GB or 20 s"
    return got, f"exit status {done.returncode}: {done.stderr[-300:]}" if done.returncode else None


def judge(name, got):
    tight = TIGHT.get(name, {})
    status = got["open"][0]
    if name.startswith("sec06"):
        return [] if status == FORMAT else ["a hostile part name was accepted"]
    bad = []
    if status != tight["status"] if "status" in tight else status not in (OK, FORMAT, UNSUPPORTED):
        bad.append(f"open status {status:.0f}")
    for step, (result, ms, peak) in got.items():
        kind = step.split(":")[0]
        refused = result == UNSUPPORTED and kind in MAY_REFUSE and not (tight.get("edits") and kind != "layout")
        if kind != "open" and result != OK and not refused:
            bad.append(f"{step} status {result:.0f}")
        limit = tight.get(kind, STEP_MS.get(kind, OPEN_MS))
        if ms > limit:
            bad.append(f"{step} took over {limit} ms")
        if peak > tight.get("peak", PEAK_MB):
            bad.append(f"{step}: peak memory over {tight.get('peak', PEAK_MB)} MB")
    return bad


binary, folder = sys.argv[1], pathlib.Path(sys.argv[2])
paths = sorted(folder.glob("*.docx"))
known = {p.stem for p in paths}
failed = len(paths) != FILES or bool((set(MORE) | set(TIGHT)) - known)
jobs = [(p, s) for p in paths for s in ["letter layout range save report undo reopen", *MORE.get(p.stem, [])]]
with concurrent.futures.ThreadPoolExecutor(3) as pool:
    results = list(pool.map(lambda j: run(binary, *j), jobs))
for (path, steps), (got, error) in zip(jobs, results):
    bad = [error] if error else judge(path.stem, got)
    again = not error and bad and all(" took over " in b for b in bad)
    if again:
        got, error = run(binary, path, steps)
        bad = [error] if error else judge(path.stem, got)
    failed |= bool(bad)
    shown = " ".join(f"{k}={v[0]:.0f},{v[1]:.1f}ms,{v[2]:.0f}MB" for k, v in (got or {}).items())
    print(f"{'FAIL' if bad else 'ok  '} {path.stem} ({path.stat().st_size} bytes){' alone' if again else ''}: {shown}{' -- ' if bad else ''}{'; '.join(bad)}")
print(f"limits: {len(paths)} hostile files, {len(jobs)} runs, {'FAILED' if failed else 'all within bounds'}")
sys.exit(failed)
