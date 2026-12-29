# Critic calibration summary (round 0)

| Critic | Model | Known-bad: seed found? | Known-good: zero blockers? | Validator | Orchestrator semantic check | Calibrated |
|---|---|---|---|---|---|---|
| format-fidelity | gemini-4-hydrogen-high | yes: FF-BAD-001 blocker, `<w:tbl>` + footnotes.xml dropped with content_loss=false | yes (PASS, 0 findings) | VALID / VALID (after DR-0004) | confirmed: the finding is the seeded silent table+footnote drop | **PASS** |
| core-model | claude-sonnet-5-6 | yes: CM-ABORT-RESTORE + CM-UNDO-BOUNDARY blockers | yes (PASS, 1 minor) | VALID / VALID (re-run under DR-0004) | confirmed: both seeded defects (abort leaves "AB"; undo spans txn1+txn2) | **PASS** (caveat: A and B reviewed in one session, which is weaker independence) |
| bridge-abi | claude-sonnet-5-6 | yes: 5 blockers incl. std::string return, by-value struct with bool, no free/abort, no status/trap contract | yes (CANNOT_RUN, 0 blockers, 4 majors) | VALID / VALID (re-validated under DR-0004) | confirmed: the seeded non-C ABI types are found. Note: the critic correctly found real defects in the *good* fixture (header not self-contained: no `<stdint.h>`, no `extern "C"`), which is a fixture-quality issue for Critic QA | **PASS** (one session for A+B) |
| security-ip (A) | claude-sonnet-5-6 | yes: SIP-001 blocker, "Excel Nightlife" trademark; SIP-002 missing provenance | — | VALID | confirmed: the seeded trademark use. Charter grep was case-sensitive and missed Word/PowerPoint/Office/365, now fixed to case-insensitive and complete (stricter, no threshold lowered) | pending B |
