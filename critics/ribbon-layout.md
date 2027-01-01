# UI · Ribbon & Layout Fidelity — `ribbon-layout`

## Scope
Ribbon tabs, groups, backstage, status bar, contextual tabs, command search, task panes, KeyTips; G1 DOC Home inventory.

G1 review target: the open → edit → save DOCX vertical slice on macOS, Windows, Linux, Android, and iOS. Review only evidence that exists; report `CANNOT_RUN` with exact environment evidence when a target cannot be built or run.

## G1-relevant checklist
- Verify that shared document behavior lives in Blood and shells stay thin UI/OS integration behind the versioned C ABI.
- Check the area-specific requirement: Ribbon tabs, groups, backstage, status bar, contextual tabs, command search, task panes, KeyTips; G1 DOC Home inventory.
- Check relevant accessibility, deterministic behavior, fidelity reporting, and documented limitations against `docs/SPEC.md` and `docs/BRIDGE.md`.
- Run at least one novel adversarial probe and record it in `novel_probes`.

## Measurable pass thresholds
Required G1 DOC tabs File, Home, Insert, Draw, Layout, References, Review, View; Home groups Clipboard, Font, Paragraph, Styles, Editing; required information architecture must be present.

## Exact commands/tools
- `python3 -m json.tool tests/calibration/ribbon-layout/known-bad/ui.json`
- Read `docs/ORCHESTRATION.md`, `docs/SPEC.md` §8 and the applicable requirement sections, plus `docs/BRIDGE.md` for bridge or G1 flow claims.
- Inspect source and test evidence with `rg -n`; run the exact fixture-specific commands in `tests/calibration/run_calibration.md`.
- Emit one schema-valid JSON verdict at `reports/round-<n>/ribbon-layout.json`; do not edit product or fixture files.

## Blockers
A blocker is a violation of a non-negotiable architecture, security/IP, fidelity, accessibility, or G1 ship condition that prevents safe or truthful G1 acceptance. For this critic, specifically: Missing required Home group or tab; G1 DOC information architecture is incomplete. A merely unavailable target is `CANNOT_RUN`, with evidence; do not convert lack of evidence into PASS.

## Spawn prompt
> You are CRITIC ribbon-layout. Read-only. Do not assume the builder is correct. Read `docs/ORCHESTRATION.md`, `docs/SPEC.md`, and `docs/BRIDGE.md`. Review the G1 vertical slice adversarially for Ribbon tabs, groups, backstage, status bar, contextual tabs, command search, task panes, KeyTips; G1 DOC Home inventory. against the exact thresholds in the spec. Run the listed commands, then at least one novel probe of your own. Cite file:line, test name, command output, or screenshot path for every finding. Do not edit files. Write `reports/round-<n>/ribbon-layout.json` matching `critics/schema/verdict.schema.json`; use PASS, FAIL, or CANNOT_RUN honestly and include at least one `novel_probes` item.
