# Nightlife — product specification (consolidated)

Source: two user prompts (2026-12-29). **Prompt A** (orchestration prompt) is authoritative.
**Prompt B** ("Master Prompt v2.0") adds detail; where B conflicts with A's objective, A wins and a
decision record is written in `docs/decisions/`.

Products (B §1.1): **NightWord** (documents), **NightGrid** (spreadsheets), **NightDeck** (presentations).
Microsoft products are the benchmark only.

## 1. Hard constraints (A §1 — never relaxed)

| Area | Requirement |
|---|---|
| Shared core | **Blood** — document models, editing/undo, layout rules, formula engine, codecs, business rules, autosave, sync |
| Windows | WinUI 3 (Windows App SDK), Fluent, MSIX |
| macOS | Swift (SwiftUI + AppKit where required), Apple HIG, full HID |
| iOS | Swift, shares code with macOS via Swift packages |
| Linux | GTK 4 + Libadwaita, full system theme support |
| Android | Kotlin (Compose where idiomatic, Views where required) |
| Rendering | **No Skia anywhere.** Metal+CoreText+CoreGraphics (Apple) · Direct2D/DirectWrite/D3D (Windows) · Cairo/Pango or GTK renderer (Linux) · Android Canvas/HardwareRenderer + Android text — all behind one Blood-side rendering ABI |

All shared logic is Blood; shell = UI + OS integration only, behind a thin documented bridge. Never duplicate logic.
Blood's own `pkg/ui` must NOT be used for platform UI (B ADR-1).

Quality bars: WCAG 2.2 AA + native a11y (UIA, NSAccessibility, AT-SPI, VoiceOver, TalkBack); contrast tests in every
theme × state; focus ring ≥2 px, ≥3:1, never invisible; IME, bidi, complex scripts, 200% text, 400% zoom; full keyboard
with Office-convention shortcuts; offline-first; deterministic output across all five platforms.

IP guardrail: match Office's design grammar, never its assets. No copied/traced icons, logos, wordmarks. Original product
mark. Provenance recorded for every asset (`design/icons/PROVENANCE.md`). Fluent System Icons (MIT) permitted (B §4.3).
Fonts: Carlito (Calibri metric), Caladea (Cambria), Liberation/Tinos/Arimo/Cousine, Selawik, Inter, Noto — OFL/Apache only.
Default accent: indigo, not #0078d4.

## 2. Parity baseline (A §2)

Pin exact reference build per app in `docs/BASELINE.md`. Tiers: P0 must ship; P1 ≥95% with documented gaps; P2 ≥80%;
P3 listed in `docs/EXCLUSIONS.md`. Five axes: feature, fidelity, native feel, accessibility, performance.
"1:1 parity" may not be claimed until every matrix row is PASS or has a dated user-approved deferral.

## 3. Architecture (A §3)

Shells → Bridge (stable versioned C ABI) → Blood core. Bridge rules: one versioned C ABI; no C++/Swift/Kotlin types;
all mutations are transactions (open/commit/abort); no unwinding across FFI (status codes + message handles); async
scheduled by core, results marshalled to UI thread by the shell; opaque reference-checked handles; leak-tested under fuzz.
One truth — no document rule in both shell and core. UTF-8 strings, explicit ownership/free fns, version handshake,
contract test per function on all 5 targets (B §2.5).

## 4. Formats (A §4)

Levels F0 none / F1 safe-degrade / F2 faithful import / F3 round-trip-stable / F4 lossless.
OOXML (DOCX/XLSX/PPTX/Flat OPC/Strict) F4 · ODF F3 · .doc/.xls/.ppt F2 read F3 write · RTF/TXT/CSV/TSV/HTML/MHT F3 ·
.wpd/.wps F2 read · .wk1/.wk3/.123/.xlt F1–F2 · .pps/.pot/.shw F2 · WMF/EMF/SVG/raster/VML/DrawingML charts/SmartArt F3 ·
PDF export F4, import F2 · VBA: preserve or reject with explicit dialog, **never execute**.
Acceptance: versioned corpus (synthetic + open-licensed) with golden outputs; open→save→reopen→compare normalized XML +
rendered bitmap; text extents ±0.5% or ±0.5 pt; pagination identical on ≥99% of P0 corpus; **no silent content loss
ever** — unsupported constructs preserved or surfaced with a fidelity report.

## 5. UI fidelity (A §5, B §5)

Office information architecture: ribbon tabs, groups, backstage, command search, status bar, contextual tabs, mini
toolbar, task panes, access keys (KeyTips). One token source in Blood → per-platform tokens. Icon system on shared grid
16/20/24/32/48. Platform fidelity beats sameness. Theme matrix: light, dark, high-contrast, + 3 common Linux themes.
Tab inventory (B §5.4) — DOC: File Home Insert Draw Layout References Review View; Home groups Clipboard·Font·Paragraph·
Styles·Editing. GRID: File Home Insert PageLayout Formulas Data Review View. DECK: File Home Insert Draw Design
Transitions Animations SlideShow Review View. Status bars (B §5.5). macOS native menu bar File/Edit/Format/Insert/View/Window/Help.

## 6. Behaviour (A §6, B §7–8)

Editing: selection, undo/redo granularity (100 steps), autocorrect, find/replace, paste-special, DnD, clipboard
(rich+plain+OOXML fragment), tables, revisions, comments. Data: recalc + cycles, number formats, locale, error values
(#NULL! #DIV/0! #VALUE! #REF! #NAME? #NUM! #N/A #SPILL! #CALC!), serial-60 bug, sort/filter, pivots, charts.
Shortcuts: one shared registry (`docs/registry/commands.tsv`), Office defaults, ⌘/Ctrl display, remappable, conflict-detected.
Key map (B §8): Ctrl+N/O/S/P/W, Ctrl+Z/Y, Ctrl+X/C/V, Ctrl+F/H, F12 Save As; DOC Ctrl+B/I/U, Ctrl+E/L/R/J, Ctrl+1/2/5,
Ctrl+Shift+N, Ctrl+Alt+1/2/3, F7, Ctrl+Enter; GRID F2, F4, F9, Ctrl+`, Ctrl+Shift+L, Ctrl+T, Ctrl+;; DECK F5, Shift+F5,
Ctrl+M, Ctrl+D, B/W/Esc.
Capacity (B §1.2): 16,384 × 1,048,576 grid; cell string ≤32,767; formula ≤8,192; 64 nesting; 255 args; undo 100; recent 50.

## 7. Builders (A §7)

core-model, core-layout, core-formula, codec-ooxml, codec-odf, codec-legacy, bridge-abi, shell-windows-winui,
shell-apple-swift, shell-linux-gtk, shell-android-kotlin, design-tokens, icon-authoring, corpus-and-fixtures,
test-harness, perf-bench, packaging-release, docs-provenance.

## 8. Critics (A §8)

Independent, read-only, adversarial, evidence-driven. Emit JSON per `critics/schema/verdict.schema.json`:
`{"critic","round","target","score","findings":[{"id","severity":"blocker|major|minor|nit","area","evidence",
"expected","actual","repro","required_fix","acceptance_test"}]}`. Any blocker halts merge.
UI critics: Ribbon & Layout Fidelity · Icon & Token · Contrast & Visibility · Platform HIG–Apple · Platform–Windows ·
Platform–Linux · Platform–Android · Typography, Motion & Density · Keyboard & Input · Localization & Scaling.
Functionality critics: Core Model · Bridge & ABI · Format Fidelity · Legacy Formats · Layout & Rendering ·
Formula & Calculation · Performance · Security & IP · Test & Corpus · Critic QA · Release Gatekeeper.
Protocol: parallel independent rounds → dedupe → builders fix with acceptance test → same repro re-verified → max 3
rounds per phase, then decision record → Critic QA every 5th round → `reports/round-<n>/<critic>.json` kept.
Anti-gaming: every finding cites file/test/screenshot/corpus item; no critic lowers a threshold. Critic QA calibration:
seeded known-bad + known-good fixtures per critic before product code; a critic that misses the seed defect or fails
the good fixture is itself failed. Critics must run ≥1 novel probe of their own per review (B §11.2).

## 9. Performance budgets (A §9)

Cold start ≤ reference+10% · open 100-page DOCX ≤1.0 s · open 1M-cell XLSX ≤2.0 s · recalc 100k formulas ≤200 ms ·
keystroke-to-paint ≤16 ms · 60 fps scroll · save 100-page DOCX ≤800 ms · idle memory ≤ reference+15% · mobile cold
start ≤1.5 s · 1 h battery ≤ reference. Hardware in `docs/BENCHMARKS.md`.

## 10. Phases (A §10)

G0 baseline + parity matrix + critic calibration → **G1 vertical slice (open → edit → save DOCX) on all five
platforms** → G2 Docs+Sheets P0 (100% P0, AA, F3) → G3 P1, ribbon breadth, charts → G4 legacy + fidelity reports + IP
→ G5 perf, security, fuzz, i18n, print/export → G6 packaging, provenance, release.

## 11. Repo layout (A §11)

/core /core/codecs /core/layout /core/formula /bridge /shells/{windows,apple,linux,android} /design/tokens
/design/icons/PROVENANCE.md /tests/{corpus,golden} /reports /docs

## 12. Honesty clause (A §13)

If a requirement is impossible or contradictory, say so with evidence and propose the closest achievable alternative.
Never claim unverified parity, present a stub as a feature, drop content to pass a test, or copy a protected asset.

## Prompt B extras adopted (non-conflicting)

Settings registry in core (autosave 10 min, undo 100, telemetry off, macros never run). Autosave WAL journal in core.
Security: protected view, parser sandboxing, fuzzing. 12 launch locales: en de fr es pt-BR it nl pl ru ja zh-CN ar.
Registries: `docs/registry/{commands.tsv,icons.tsv,formula-parity.tsv,corpus-manifest.yaml}`, `docs/parity-matrix.md`,
`docs/compatibility-report.md`. Severity mapping B→A: S0=blocker, S1=major, S2=minor, S3=nit.
