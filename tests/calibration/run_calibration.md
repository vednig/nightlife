# Critic calibration procedure

Run calibration before product code exists and repeat when a critic charter or schema changes. For each id under `critics/*.md` and its matching `tests/calibration/<id>/` directory:

1. Spawn the critic using the exact **Spawn prompt** in `critics/<id>.md`. Give it read-only access to the `known-bad/` fixture, then ask for a verdict with `target` set to the fixture path (including `known-bad`). The critic must cite the fixture path or a command/test, report the seeded defect id from `expected.json` at the required severity, and include at least one novel probe.
2. Validate the saved known-bad verdict with `python3 tests/calibration/validate_verdict.py <bad-verdict.json> tests/calibration/<id>/expected.json`. The gate requires at least one finding at the expected severity and rejects PASS; the orchestrator confirms that the finding describes the seeded defect. See `docs/decisions/DR-0004-calibration-seed-matching.md`.
3. Spawn the same critic independently against `known-good/`, with target containing `known-good`. Validate the verdict the same way. Any blocker on the good fixture fails calibration; a good fixture should otherwise produce PASS and zero findings when it has no non-blocking issue.
4. Record calibration outcome with the round report. A missed seeded defect or any blocker against known-good means **critic FAILED**; repair the charter/fixture or critic prompt, then rerun both sides. Do not weaken spec thresholds to make calibration pass.

The validator requires a verdict matching `critics/schema/verdict.schema.json` and checks the required severity for known-bad or the known-good blocker rule. It does not require or reveal the seed id. `target` must include `known-bad` or `known-good`. Run the contrast oracle explicitly:

```sh
python3 tests/calibration/contrast-visibility/check_contrast.py tests/calibration/contrast-visibility/known-bad/tokens.json
python3 tests/calibration/contrast-visibility/check_contrast.py tests/calibration/contrast-visibility/known-good/tokens.json
```

The bad contrast fixture is expected to exit non-zero; the good fixture is expected to exit zero. Run fixture integrity checks with `tests/calibration/check_fixtures.sh` and validator unit checks with `python3 tests/calibration/validate_verdict.py --self-test`.
