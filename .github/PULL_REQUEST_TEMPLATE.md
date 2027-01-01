## What this changes

<!-- One logical change. Link the issue, finding or matrix row, for example "Fixes #12", "FF-020" or "W-P0-007". -->

## Why

## Evidence

<!-- Required. Test names and output, screenshots (before/after for visual changes), file:line, or measured numbers with method. -->

| Where it ran | Platform / OS / arch | Device or emulator | Real core or test double | Core commit | Result |
|---|---|---|---|---|---|
| | | | | | |

**Not tested** (say plainly what you couldn't run):

## Checklist

- [ ] No user content can be lost silently: anything not kept is reported with `content_loss: true` and warned before save.
- [ ] No macro or embedded code can run.
- [ ] Shared logic is in the Blood core, not duplicated in a shell.
- [ ] Tests added or updated, and run for every part touched.
- [ ] If the bridge changed: `NL_ABI_MINOR` raised where required, `docs/BRIDGE.md` updated, all shells updated or tracked.
- [ ] New assets are original, with a `PROVENANCE.md` entry. No proprietary icons, logos, names or trade dress.
- [ ] No secrets, personal data, local paths or raw device-wide logs in the diff.
- [ ] Documentation updated (shell README, BRIDGE.md, parity matrix or a decision record).
