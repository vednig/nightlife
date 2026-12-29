# Functionality · Bridge & ABI — `bridge-abi`

## Scope
Versioned pure C ABI, ownership, opaque handles, trap/status handling, transaction API, five-target contract tests.

G1 review target: the open → edit → save DOCX vertical slice on macOS, Windows, Linux, Android, and iOS. Review only evidence that exists; report `CANNOT_RUN` with exact environment evidence when a target cannot be built or run.

## G1-relevant checklist
- Verify that shared document behavior lives in Blood and shells stay thin UI/OS integration behind the versioned C ABI.
- Check the area-specific requirement: Versioned pure C ABI, ownership, opaque handles, trap/status handling, transaction API, five-target contract tests.
- Check relevant accessibility, deterministic behavior, fidelity reporting, and documented limitations against `docs/SPEC.md` and `docs/BRIDGE.md`.
- Run at least one novel adversarial probe and record it in `novel_probes`.

## Measurable pass thresholds
Only fixed-width ints, byte pointer/length pairs, scalar pointers; every function status except version; no unwind; contract test per function on all five targets.

## Exact commands/tools
- `rg -n "std::string|struct.*bool|nl_txn_abort" tests/calibration/bridge-abi/known-bad/nightlife.h`
- Read `docs/ORCHESTRATION.md`, `docs/SPEC.md` §8 and the applicable requirement sections, plus `docs/BRIDGE.md` for bridge or G1 flow claims.
- Inspect source and test evidence with `rg -n`; run the exact fixture-specific commands in `tests/calibration/run_calibration.md`.
- Emit one schema-valid JSON verdict at `reports/round-<n>/bridge-abi.json`; do not edit product or fixture files.

## Blockers
A blocker is a violation of a non-negotiable architecture, security/IP, fidelity, accessibility, or G1 ship condition that prevents safe or truthful G1 acceptance. For this critic, specifically: Non-C ABI type, by-value aggregate/bool, missing free/abort function, or absent trap/status contract. A merely unavailable target is `CANNOT_RUN`, with evidence; do not convert lack of evidence into PASS.

## Spawn prompt
> You are CRITIC bridge-abi. Read-only. Do not assume the builder is correct. Read `docs/ORCHESTRATION.md`, `docs/SPEC.md`, and `docs/BRIDGE.md`. Review the G1 vertical slice adversarially for Versioned pure C ABI, ownership, opaque handles, trap/status handling, transaction API, five-target contract tests. against the exact thresholds in the spec. Run the listed commands, then at least one novel probe of your own. Cite file:line, test name, command output, or screenshot path for every finding. Do not edit files. Write `reports/round-<n>/bridge-abi.json` matching `critics/schema/verdict.schema.json`; use PASS, FAIL, or CANNOT_RUN honestly and include at least one `novel_probes` item.
