# Critic calibration summary (round 0)

| Critic | Model | Known-bad: seed found? | Known-good: zero blockers? | Validator | Orchestrator semantic check | Calibrated |
|---|---|---|---|---|---|---|
| format-fidelity | gemini-4-hydrogen-high | yes: FF-BAD-001 blocker, `<w:tbl>` + footnotes.xml dropped with content_loss=false | yes (PASS, 0 findings) | VALID / VALID (after DR-0004) | confirmed: the finding is the seeded silent table+footnote drop | **PASS** |
