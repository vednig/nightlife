#!/usr/bin/env python3
"""What may go into a committed log, and the check that nothing else did.

    log_hygiene.py sanitize RAW_LOGCAT OUT    keep only allowlisted lines of a `logcat -v threadtime`, redacted
    log_hygiene.py redact FILE...             redact other logs (instrumentation output and the like) in place
    log_hygiene.py check [FILE...]            fail on any line outside the allowlist or with a value to redact;
                                              with no files, every log tracked under reports/g1/android

A raw logcat is system-wide: never commit one. Findings name the file, line and rule, never the value.
"""
import gzip
import pathlib
import re
import subprocess
import sys

PACKAGE = "org.nightlife.nightword"
THREADTIME = re.compile(r"^(\d\d-\d\d \d\d:\d\d:\d\d\.\d{3})\s+(\d+)\s+(\d+)\s+([VDIWEF])\s+(.*?)\s*: (.*)$")
# Tags kept from any process, from ActivityManager when about the app, and from the app's own process.
ANY_PROCESS = {"NightWord", "TestRunner"}
ABOUT_THE_APP = {"ActivityManager", "ActivityTaskManager"}
APP_PROCESS = {"AndroidRuntime", "ImeTracker", "InsetsController"}

# In order: an earlier rule may take what a later one would.
RULES = [
    ("document xml", re.compile(r"(<\?xml|<w:).*"), "<xml>"),
    ("uri", re.compile(r"\b[a-zA-Z][a-zA-Z0-9+.-]*://[^\s\"')\]}]*"), "<uri>"),
    ("uri", re.compile(r"\b(?:content|file|mailto|tel):[^\s\"')\]}<]+"), "<uri>"),
    ("account", re.compile(r"[\w.+-]+@[\w-]+(?:\.[\w-]+)*\.[A-Za-z]{2,}"), "<account>"),
    ("account", re.compile(r"(?i)\b(account(?:name)?|username|email)(\s*[=:]\s*)(?!<)[^\s,}]+"), r"\1\2<redacted>"),
    ("credential", re.compile(r"\beyJ[\w-]{6,}\.[\w-]+(?:\.[\w-]*)?"), "<token>"),
    ("credential", re.compile(r"\b(?:sk|pk|ghp|gho|ghs|ya29|AIza|AKIA|xox[abprs])[-_.][\w-]{8,}|\b(?:AIza|AKIA)[\w-]{12,}"), "<token>"),
    ("credential", re.compile(r"(?i)\b(bearer)(\s+)(?!<)\S+"), r"\1\2<redacted>"),
    ("credential",
     re.compile(r"(?i)\b(token|secret|password|passwd|authorization|api[_-]?key|cookie|session_?id)(\s*[=:]\s*)(?!<)\S+"),
     r"\1\2<redacted>"),
    ("path", re.compile(r"(?<![\w<./-])/(?:[\w.@%+=~$-]+/)*[\w.@%+=~$-]+/?"), "<path>"),
    # Commit ids and checksums are written "commit <hex>" and "SHA-256 <hex>".
    ("object id", re.compile(r"(\{)(?!<)[0-9a-f]{5,10}(?= )"), r"\1<id>"),
    ("object id", re.compile(r"@[0-9a-f]{5,10}\b"), "@<id>"),
    ("object id",
     re.compile(r"(?<!commit )(?<!SHA-256 )\b(?=[0-9a-fA-F]*\d)(?=[0-9a-fA-F]*[a-fA-F])[0-9a-fA-F]{7,}\b(?!\.(?:log|txt))"), "<id>"),
    ("object id", re.compile(r"(?<=system_server:)[0-9a-f]{8}\b|(?<=nightword:)[0-9a-f]{8}\b"), "<id>"),
    ("token",
     re.compile(r"(?<![\w$.+-])(?=(?:[A-Za-z_+-]*\d){3})(?=[\w+-]*[a-z])(?=[\w+-]*[A-Z])[\w+-]{24,}={0,2}(?![\w$.])"), "<token>"),
    # What a test says it saw in the document.
    ("document text", re.compile(r"\btext([ =])<(?!redacted>|>)[^>]*(>|$)"), r"text\1<redacted>"),
    ("document text", re.compile(r"(expected:|but was:)<(?!redacted>|-?\d+>)[^>]*(>|$)"), r"\1<redacted>"),
]


def redact(line):
    for _, pattern, replacement in RULES:
        line = pattern.sub(replacement, line)
    return line


def app_processes(lines):
    """The app's process ids: those Android says it started for the package, and those the tests ran in."""
    pids = set()
    for line in lines:
        match = THREADTIME.match(line)
        if not match:
            continue
        pid, tag, message = match.group(2), match.group(5), match.group(6)
        if tag in ANY_PROCESS:
            pids.add(pid)
        started = re.search(r"Start proc (\d+):" + re.escape(PACKAGE) + r"[/:]", message)
        if tag == "ActivityManager" and started:
            pids.add(started.group(1))
    return pids


def allowed(line, pids):
    match = THREADTIME.match(line)
    if not match:
        return False
    pid, tag, message = match.group(2), match.group(5), match.group(6)
    return (tag in ANY_PROCESS
            or (tag in ABOUT_THE_APP and PACKAGE in message)
            or (tag in APP_PROCESS and pid in pids))


def sanitize(lines):
    pids = app_processes(lines)
    kept = []
    for line in lines:
        if not allowed(line, pids):
            continue
        match = THREADTIME.match(line)
        start = match.start(6)
        kept.append(line[:start] + redact(line[start:]))
    return kept


def read(path):
    opener = gzip.open if str(path).endswith(".gz") else open
    with opener(path, "rt", encoding="utf-8", errors="replace") as stream:
        return stream.read().split("\n")


def findings(path):
    lines = read(path)
    logcat = pathlib.Path(path).name.startswith("logcat") or any(THREADTIME.match(line) for line in lines)
    pids = app_processes(lines) if logcat else set()
    for number, line in enumerate(lines, 1):
        if not line:
            continue
        text = line
        if logcat:
            if not allowed(line, pids):
                yield number, "line outside the allowlist"
                continue
            text = line[THREADTIME.match(line).start(6):]
        for name, pattern, replacement in RULES:
            changed = pattern.sub(replacement, text)
            if changed != text:
                yield number, name
                text = changed


def tracked_logs():
    here = str(pathlib.Path(__file__).resolve().parent)
    top = subprocess.run(["git", "-C", here, "rev-parse", "--show-toplevel"],
                         check=True, capture_output=True, text=True).stdout.strip()
    names = subprocess.run(["git", "-C", top, "ls-files", "reports/g1/android"],
                           check=True, capture_output=True, text=True).stdout.split("\n")
    return [pathlib.Path(top, name) for name in names if name.endswith((".log", ".txt", ".gz"))]


def main(argv):
    command, arguments = (argv[0], argv[1:]) if argv else ("", [])
    if command == "sanitize" and len(arguments) == 2:
        kept = sanitize(read(arguments[0]))
        data = ("\n".join(kept) + "\n").encode()
        if arguments[1].endswith(".gz"):
            data = gzip.compress(data, 9, mtime=0)
        pathlib.Path(arguments[1]).write_bytes(data)
        print(f"{arguments[1]}: {len(kept)} lines kept")
        return 0
    if command == "redact" and arguments:
        for name in arguments:
            path = pathlib.Path(name)
            path.write_text("\n".join(redact(line) for line in read(path)), encoding="utf-8")
        return 0
    if command == "check":
        paths = [pathlib.Path(name) for name in arguments] or tracked_logs()
        bad = 0
        for path in paths:
            for number, rule in findings(path):
                bad += 1
                if bad <= 40:
                    print(f"{path}:{number}: {rule}")
        print(f"checked {len(paths)} log files: {bad} finding(s)")
        return 1 if bad else 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
