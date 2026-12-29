# DR-0004 — Calibration seed matching is blind; orchestrator confirms semantically

- Status: Accepted
- Date: 2026-12-29

Problem: `validate_verdict.py` required critics to emit the exact `seeded_defect_id` from `expected.json`, but
critics are (correctly) forbidden to read `expected.json`, so no honest critic could pass. Evidence: the
format-fidelity calibration found the seed (table and footnote silently dropped, rated blocker) but
failed the validator on the id alone (`reports/calibration/format-fidelity/A.json`).
The schema also rejected `round: 0`, which the calibration procedure uses.

Decision: the mechanical gate is now ≥1 finding at the required severity, and a known-bad fixture must not get
PASS. The orchestrator then reads the finding and confirms it describes the seeded defect, recording the
result in `reports/calibration/SUMMARY.md`. No threshold is lowered: the known-good zero-blocker rule is
unchanged. `round: 0` is allowed for calibration.

Addendum: the validator's failure message no longer prints the seed id, which leaked it (reported by the
core-model calibration critic). Future calibrations spawn known-bad and known-good reviews as separate agents.

Addendum 2: to fit the ≤8-agent concurrency limit, the remaining critics are calibrated with one fresh agent that
reviews A and B in a single session, told explicitly to judge each on its merits. That's weaker independence than
separate spawns, and it's marked per critic in SUMMARY.md.
