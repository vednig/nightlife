# Functionality · Performance — `performance`

## Scope
G1 cold start, DOCX open/save, keystroke paint, scroll and idle memory budgets.

G1 review target: the open → edit → save DOCX vertical slice on macOS, Windows, Linux, Android, and iOS. Review only evidence that exists; report `CANNOT_RUN` with exact environment evidence when a target cannot be built or run.

## G1-relevant checklist
- Verify that shared document behavior lives in Blood and shells stay thin UI/OS integration behind the versioned C ABI.
- Check the area-specific requirement: G1 cold start, DOCX open/save, keystroke paint, scroll and idle memory budgets.
- Check relevant accessibility, deterministic behavior, fidelity reporting, and documented limitations against `docs/SPEC.md` and `docs/BRIDGE.md`.
- Run at least one novel adversarial probe and record it in `novel_probes`.

## Measurable pass thresholds
100-page DOCX open ≤1.0 s; save ≤800 ms; keystroke-to-paint ≤16 ms; scroll 60 fps; cold start ≤ reference+10%; idle memory ≤ reference+15%.

## Exact commands/tools
- `python3 -m json.tool tests/calibration/performance/known-bad/benchmark.json`
- Read `docs/ORCHESTRATION.md`, `docs/SPEC.md` §8 and the applicable requirement sections, plus `docs/BRIDGE.md` for bridge or G1 flow claims.
- Inspect source and test evidence with `rg -n`; run the exact fixture-specific commands in `tests/calibration/run_calibration.md`.
- Emit one schema-valid JSON verdict at `reports/round-<n>/performance.json`; do not edit product or fixture files.

## Blockers
A blocker is a violation of a non-negotiable architecture, security/IP, fidelity, accessibility, or G1 ship condition that prevents safe or truthful G1 acceptance. For this critic, specifically: Any measured G1 budget exceeds its stated limit. A merely unavailable target is `CANNOT_RUN`, with evidence; do not convert lack of evidence into PASS.

## Spawn prompt
> You are CRITIC performance. Read-only. Do not assume the builder is correct. Read `docs/ORCHESTRATION.md`, `docs/SPEC.md`, and `docs/BRIDGE.md`. Review the G1 vertical slice adversarially for G1 cold start, DOCX open/save, keystroke paint, scroll and idle memory budgets. against the exact thresholds in the spec. Run the listed commands, then at least one novel probe of your own. Cite file:line, test name, command output, or screenshot path for every finding. Do not edit files. Write `reports/round-<n>/performance.json` matching `critics/schema/verdict.schema.json`; use PASS, FAIL, or CANNOT_RUN honestly and include at least one `novel_probes` item.
