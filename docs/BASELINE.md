# Parity baseline — reference builds, tiers, axes

Owner: `docs-provenance`. Retrieved: 2026-12-29. Source of requirement: SPEC §2.

Reference products are Microsoft Word, Excel and PowerPoint for Microsoft 365. They are **benchmarks only**: no asset,
name or logo from them ships in Nightlife. **No reference app is installed on the build host**, so nothing has been
compared against these builds yet (DR-0003 §5).

## 1. Pinned reference builds

One pin applies to all three apps on a platform unless stated otherwise.

| Platform | Channel | Version | Build | Released | Verification |
|---|---|---|---|---|---|
| Windows (x64) | Microsoft 365 Apps, Current Channel | 2612 | 20729.20116 (16.0.20729.20116) | 2026-12-24 | Verified on Microsoft's update history [1] |
| macOS | Office for Mac, production release | 16.118 | 26121439 | 2026-12-16 | Verified on Microsoft's release notes [2] and update history [3] |
| iOS / iPadOS | App Store, public release | 2.119 (Word, Excel, PowerPoint) | **UNVERIFIED — orchestrator must confirm** (the store shows no build string) | 2026-12-21 | Version verified on the three US App Store listings [4][5][6] |
| Android | Google Play, production | 16.0 (build 20729 train) | 16.0.20729.20036 — **per-app Play availability UNVERIFIED — orchestrator must confirm** | named 2026-12-08 | Microsoft names it as the fixed build of "Microsoft Office for Android" [7][8] |
| Linux | none (no native reference) | — | stand-in: the Windows pin | — | See §2 |

Android caveat: the Play listings show only "Updated on Dec 28, 2026", with no version [9]. The third-party mirror
APKMirror showed older latest stable arm64 uploads: Word and Excel 16.0.20708.20010, PowerPoint 16.0.20722.20030
[10][11][12]. The mirror may lag. Before any Android comparison, record the installed `versionName` of each app and
update this table. The mirror also lists those builds as requiring Android 13+, so the reference device must run
Android 13 or later even though Nightlife's floor is API 28.

### Re-pinning rule

Builds stay frozen for a whole phase. A re-pin needs a new row here, a decision record, and re-verification of every
`PASS` row whose evidence compared against the old build. Every comparison report must record the build it actually ran.

## 2. Linux stand-in

Microsoft ships no native Word, Excel or PowerPoint for Linux. For Linux:

- **Feature and fidelity** are compared with the **Windows** pin, because Linux uses the same Ctrl-based key map and
  ribbon information architecture. Goldens are the Windows goldens, since core output must be identical on all platforms.
- **Native feel** is judged against the GNOME Human Interface Guidelines and Libadwaita behaviour, not against Windows.
- **Accessibility** is judged against WCAG 2.2 AA and AT-SPI.
- **Performance**: the reference-relative budgets (cold start, idle memory) have **no Linux comparator** and stay
  unmeasured. The absolute budgets apply.

The browser editions of the reference apps were not chosen: they update continuously, so no build can be pinned.

## 3. Tiers

| Tier | Meaning | Exit rule | Examples |
|---|---|---|---|
| P0 | Without it the app cannot do its core job, or data or access is lost | 100% of rows `PASS`; must ship | open/save, editing, undo, core formatting, recalc, show mode, preservation, a11y, perf budgets |
| P1 | Regular professional use | at least 95% `PASS`, every gap documented | mail merge, advanced pivot options, master editing depth |
| P2 | Occasional or specialist use | at least 80% `PASS` | citations and bibliography, forecast tools, custom shows |
| P3 | Excluded | listed with a reason in [EXCLUSIONS.md](EXCLUSIONS.md) | cloud-vendor services, ActiveX |

Only the P0 matrix exists at G0 ([parity-matrix.md](parity-matrix.md)). The P1 and P2 examples above are illustrative and
are not yet tracked rows. "1:1 parity" may not be claimed until every matrix row is `PASS` or has a dated,
user-approved deferral.

## 4. Parity axes and how each is measured

| Axis | Question | Measurement method | Pass rule |
|---|---|---|---|
| Feature | Can the user do the same thing? | Run the row's acceptance test through the UI on each platform; compare the saved model or XML with a golden | Test passes on that platform; evidence in `reports/round-<n>/` |
| Fidelity | Does a document look and round-trip the same? | For each corpus file: open → save → reopen; compare normalized XML; render pages and compare bitmaps and text extents with goldens captured from the pinned reference build | No silent content loss; extents within ±0.5% or ±0.5 pt; pagination identical on at least 99% of the P0 corpus. Bitmap tolerance is not yet defined (owner: `test-harness`) |
| Native feel | Does it behave like a first-class app on this platform? | Per-platform checklist from the platform HIG (menus, pickers, gestures, shortcuts, window behaviour), plus side-by-side screenshots and recordings against the reference build, scored by the platform critic | Zero failed checklist items; no blocker or major finding |
| Accessibility | Can everyone use it? | Automated audit (Accessibility Inspector, Accessibility Scanner, Accessibility Insights, Accerciser); computed contrast in every theme × state; scripted VoiceOver, TalkBack, UIA and Orca tasks; keyboard-only run; 200% text and 400% zoom | WCAG 2.2 AA; focus ring at least 2 px and 3:1; every task completable |
| Performance | Is it as fast and as light? | [BENCHMARKS.md](BENCHMARKS.md) | Every budget met on the published hardware |

Until a reference app is available to the harness, fidelity goldens can only be spec-derived or hand-checked. Such a
golden must be labelled as not reference-captured, and it cannot support a reference-fidelity `PASS`.

## 5. Provenance of the command and icon registries

- **Icons** ([registry/icons.tsv](registry/icons.tsv), [registry/commands.tsv](registry/commands.tsv)): names come from
  `microsoft/fluentui-system-icons` (MIT). All 107 distinct names, at the size and variant listed, were checked against
  the file list of commit `acc9fdaa5aa29883ff9acf9b5c944c18d2eb7331` (2026-12-14) [13]. Ten examples:
  `ic_fluent_` + `text_bold`, `text_italic`, `text_underline`, `arrow_undo`, `arrow_redo`, `save`, `folder_open`
  (size 20), `clipboard_paste`, `slide_add` (size 32), `table_freeze_column_and_row` (size 20),
  all `regular`. The check proves the names exist, not that each glyph is the best choice; no SVG was rendered.
- **Shortcuts and KeyTips** ([registry/commands.tsv](registry/commands.tsv)): **UNVERIFIED — orchestrator must
  confirm** against the pinned builds. SPEC §6 keys are included. The remaining Windows keys, all macOS equivalents and
  all KeyTip sequences come from the author's knowledge of the conventions, not from a captured reference.

## Sources

1. https://learn.microsoft.com/en-us/officeupdates/update-history-microsoft365-apps-by-date
2. https://learn.microsoft.com/en-us/officeupdates/release-notes-office-for-mac
3. https://learn.microsoft.com/en-us/officeupdates/update-history-office-for-mac
4. https://apps.apple.com/us/app/microsoft-word/id586447913
5. https://apps.apple.com/us/app/microsoft-excel/id586683407
6. https://apps.apple.com/us/app/microsoft-powerpoint/id586449534
7. https://api.msrc.microsoft.com/sug/v2.0/en-US/affectedProduct?$filter=cveNumber%20eq%20%27CVE-2026-141666%27
8. https://cveawg.mitre.org/api/cve/CVE-2026-141666
9. https://play.google.com/store/apps/details?id=com.microsoft.office.word (also `.excel`, `.powerpoint`)
10. https://www.apkmirror.com/apk/microsoft-corporation/word/ (third party)
11. https://www.apkmirror.com/apk/microsoft-corporation/excel/ (third party)
12. https://www.apkmirror.com/apk/microsoft-corporation/powerpoint/ (third party)
13. https://github.com/microsoft/fluentui-system-icons
