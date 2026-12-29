#!/usr/bin/env python3
"""Validate one critic verdict against the Nightlife schema and calibration seed."""
import json
import re
import sys
from pathlib import Path

SCHEMA_PATH = Path(__file__).resolve().parents[2] / "critics/schema/verdict.schema.json"
EVIDENCE = re.compile(r"(?:[A-Za-z0-9_.-]+/[A-Za-z0-9_./-]+(?::[0-9]+)?|(?:test|spec|case)\s+[A-Za-z0-9_.:/-]+|(?:command|cmd)\s*[:=]?\s*[^\s]+)", re.I)
SEVERITIES = {"blocker", "major", "minor", "nit"}


def validate_schema(v):
    errors = []
    required = {"critic", "round", "target", "score", "verdict", "findings", "novel_probes"}
    missing = required - v.keys() if isinstance(v, dict) else required
    if missing: errors.append("missing required fields: " + ", ".join(sorted(missing)))
    if not isinstance(v, dict): return ["verdict must be an object"]
    if not isinstance(v.get("critic"), str) or not v["critic"]: errors.append("critic must be non-empty string")
    if type(v.get("round")) is not int or v["round"] < 0: errors.append("round must be integer >= 0 (0 = calibration)")
    if not isinstance(v.get("target"), str) or not v["target"]: errors.append("target must be non-empty string")
    if type(v.get("score")) is not int or not 0 <= v["score"] <= 100: errors.append("score must be integer 0..100")
    if v.get("verdict") not in {"PASS", "FAIL", "CANNOT_RUN"}: errors.append("verdict must be PASS, FAIL, or CANNOT_RUN")
    if not isinstance(v.get("findings"), list): errors.append("findings must be an array")
    else:
        fields = {"id", "severity", "area", "evidence", "expected", "actual", "repro", "required_fix", "acceptance_test"}
        for i, f in enumerate(v["findings"]):
            if not isinstance(f, dict): errors.append(f"findings[{i}] must be object"); continue
            if fields - f.keys(): errors.append(f"findings[{i}] missing: {', '.join(sorted(fields-f.keys()))}")
            if f.get("severity") not in SEVERITIES: errors.append(f"findings[{i}].severity invalid")
            for k in fields - {"severity"}:
                if not isinstance(f.get(k), str) or not f[k]: errors.append(f"findings[{i}].{k} must be non-empty string")
            if isinstance(f.get("evidence"), str) and not EVIDENCE.search(f["evidence"]): errors.append(f"findings[{i}].evidence must cite a path, test name, or command")
    probes = v.get("novel_probes")
    if not isinstance(probes, list) or len(probes) < 1 or any(not isinstance(p, str) or not p.strip() for p in probes): errors.append("novel_probes must contain at least one non-empty string")
    allowed = required
    if set(v) - allowed: errors.append("unexpected top-level fields: " + ", ".join(sorted(set(v)-allowed)))
    return errors


def validate_expected(v, expected):
    errors = []
    if not isinstance(expected, dict): return ["expected.json must be an object"]
    target = v.get("target", "")
    if "known-bad" in target:
        # DR-0004: critics are blind to seeded_defect_id, so an exact-id match is impossible.
        # Mechanical gate: >=1 finding at the required severity. The orchestrator then confirms
        # by hand that one of those findings describes the seed (recorded in reports/calibration/SUMMARY.md).
        seed = expected.get("seeded_defect_id")
        req = expected.get("required_severity")
        matches = [f for f in v.get("findings", []) if isinstance(f, dict) and (f.get("id") == seed or f.get("severity") == req)]
        if not matches: errors.append(f"known-bad fixture: no finding at required severity {req!r} (seed {seed!r} missed)")
        if v.get("verdict") == "PASS": errors.append("known-bad fixture must not receive PASS")
    elif "known-good" in target:
        if expected.get("known_good_must_have_zero_blockers") and any(f.get("severity") == "blocker" for f in v.get("findings", []) if isinstance(f, dict)):
            errors.append("known-good fixture produced a blocker")
    else: errors.append("target must identify known-bad or known-good fixture")
    return errors


def self_test():
    sample = {"critic":"calibration","round":1,"target":"known-bad","score":20,"verdict":"FAIL","findings":[{"id":"SEED","severity":"blocker","area":"fixture","evidence":"tests/calibration/example/bad.json","expected":"safe","actual":"unsafe","repro":"open fixture","required_fix":"correct it","acceptance_test":"rerun"}],"novel_probes":["try alternate input"]}
    exp = {"seeded_defect_id":"SEED","required_severity":"blocker","known_good_must_have_zero_blockers":True}
    assert not validate_schema(sample)
    assert not validate_expected(sample, exp)
    sample["findings"][0]["evidence"] = "looks fine"
    assert any("evidence" in e for e in validate_schema(sample))
    sample["findings"][0]["evidence"] = "tests/calibration/example/good.json"
    sample["target"] = "known-good"
    assert any("blocker" in e for e in validate_expected(sample, exp))
    print("SELF-TEST PASS: valid seeded failure accepted; vague evidence rejected; good-fixture blocker rejected")


def main(argv):
    if argv == ["--self-test"]: self_test(); return 0
    if len(argv) != 2:
        print("usage: python3 tests/calibration/validate_verdict.py <verdict.json> <expected.json>", file=sys.stderr); return 2
    try:
        verdict = json.loads(Path(argv[0]).read_text())
        expected = json.loads(Path(argv[1]).read_text())
        schema = json.loads(SCHEMA_PATH.read_text())
    except (OSError, json.JSONDecodeError) as e:
        print(f"INVALID: {e}"); return 1
    errors = validate_schema(verdict) + validate_expected(verdict, expected)
    print(f"Schema: {schema['$schema']}")
    if errors:
        print("INVALID: " + "; ".join(errors)); return 1
    print("VALID: schema and fixture expectation satisfied"); return 0

if __name__ == "__main__": raise SystemExit(main(sys.argv[1:]))
