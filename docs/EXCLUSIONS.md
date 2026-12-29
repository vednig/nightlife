# Exclusions

Owner: `docs-provenance`. Date: 2026-12-29.

Two different lists: **P3** items are not planned at all. **G1-only** items are deferred to a later phase and remain
in scope.

An exclusion never permits silent content loss. A file that contains an excluded construct is still opened, and the
construct is preserved or named in the fidelity report (SPEC §4).

## P3 items

Status: **proposed by `docs-provenance`, not yet approved by the user.**

| id | Excluded | Reason | What happens to files that use it |
|---|---|---|---|
| X-001 | Running VBA, XLM or any other macro; macro editor and recorder | SPEC §4: never execute | Preserve, or reject with an explicit dialog |
| X-002 | ActiveX controls, COM/VSTO add-ins, DDE, in-place OLE editing | Arbitrary code execution and Windows-only | Parts preserved; cached image shown where present |
| X-003 | Microsoft account, OneDrive, SharePoint, Teams and Outlook service integration | Proprietary services. Core sync (SPEC §1) is **not** excluded | Links and metadata preserved |
| X-004 | Microsoft AI assistant features and other vendor cloud intelligence (design suggestions, presenter coaching, cloud dictation) | Proprietary services; offline-first | Nothing to preserve beyond file parts |
| X-005 | Vendor stock content: templates, icons, images, 3D models, fonts | IP guardrail (SPEC §1) | Embedded copies in a user's file are preserved; fonts substituted and reported |
| X-006 | Third-party web add-in store and task-pane web add-ins | Depends on vendor add-in runtime | Parts preserved |
| X-007 | Rights-managed (IRM) files | Requires vendor rights service | Refused with `NL_E_UNSUPPORTED` and an explanation |
| X-008 | Power Query / data-model engine and live external data connections | Separate query engine; network execution from documents | Parts preserved; cached values shown |

## G1-only exclusions

Mirrors [DR-0003](decisions/DR-0003-scope-interpretations.md). These are temporary.

| DR-0003 § | Not in G1 | Behaviour in G1 |
|---|---|---|
| 1 | Any app beyond NightWord, NightGrid and NightDeck (no further app was named) | The matrix covers three apps on five platforms |
| 2 | Any DOCX model beyond paragraphs, runs, bold, italic, underline | Other content is preserved verbatim where safe, or listed in the fidelity report. G1 is not F4 and is not Office parity |
| 3 | Text shaping, bidi, complex scripts, IME composition rendering, hyphenation | Core lays out with Carlito advance widths in integer milli-points |
| 4 | Asynchronous open and save (ABI v1.1, G2) | Synchronous on the UI thread; the G1 performance critic measures what ships |
| 5 | Reference-relative performance budgets | Recorded as unmeasured: no reference app on the host |

Also outside the G1 slice by definition (SPEC §10): NightGrid and NightDeck features, XLSX and PPTX codecs.

Verification limits are **not** exclusions. Per [DR-0002](decisions/DR-0002-verification-limits-g1.md), Windows and
Linux stay in G1 scope but cannot be verified on this host.
