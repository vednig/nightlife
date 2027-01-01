# DR-0006 — Phone reading: reflow view by default, page view on demand

Status: decided by orchestrator (2026-12-30); reversible. Source: Android shell report at b147a31 — with layout width
fixed at the document's page width, 16 sp body text shows only ~half a line per screen on phones (every line needs
sideways panning); fitting the page instead gives ~9 dp text.

## Decision
- On compact-width screens (phones; < 600 dp wide), shells default to **Reflow view**: call `nl_doc_layout_range` with
  `width_milli_pt` = the viewport's text width converted at the current zoom (so 16 sp body text wraps to the screen).
  Width changes only on rotation/resize or zoom-commit — never per keystroke — which keeps the core's layout cache
  (BRIDGE v1.2 "one width per document") valid between those events.
- **Page view** (width 0, the document's real page, pinch zoom 25–400 %) is one tap away and is the default on
  tablets/desktop. Saved files are never affected by the view.
- The view in use is labelled in the UI ("Reflow" / "Page"). Reflow is not a fidelity claim about page layout.
- Applies to Android and iOS phone shells. Matches the established mobile office-suite pattern (reading/reflow mode).
