# Critic calibration summary (round 0)

| Critic | Model | Known-bad: seed found? | Known-good: zero blockers? | Validator | Orchestrator semantic check | Calibrated |
|---|---|---|---|---|---|---|
| format-fidelity | gemini-4-hydrogen-high | yes: FF-BAD-001 blocker, `<w:tbl>` + footnotes.xml dropped with content_loss=false | yes (PASS, 0 findings) | VALID / VALID (after DR-0004) | confirmed: the finding is the seeded silent table+footnote drop | **PASS** |
| core-model | claude-sonnet-5-6 | yes: CM-ABORT-RESTORE + CM-UNDO-BOUNDARY blockers | yes (PASS, 1 minor) | VALID / VALID (re-run under DR-0004) | confirmed: both seeded defects (abort leaves "AB"; undo spans txn1+txn2) | **PASS** (caveat: A and B reviewed in one session, which is weaker independence) |
