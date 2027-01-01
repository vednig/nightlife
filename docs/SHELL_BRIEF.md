# G1 shell brief (common to all five shells)

Read `docs/ORCHESTRATION.md`, `docs/SPEC.md` and `docs/BRIDGE.md` first. The bridge contract is normative.

## What G1 must do (NightWord only)

1. **New / Open / Save / Save As** for DOCX. The shell does file I/O through the native picker and passes bytes to
   `nl_doc_open_docx` / gets bytes from `nl_doc_save_docx`. Saves are atomic (temp + rename, or the platform's
   coordinated/SAF equivalent). Show a dirty-state prompt on close.
2. **Render** the display list from `nl_doc_layout` with the platform's native text + 2D stack, drawing each run at
   (x, baseline) in milli-points scaled to device units, font Carlito (bundle the TTF the core ships in `core/fonts/`).
   Re-layout on resize. A page-like white sheet on a neutral canvas (light theme) / dark equivalents.
   **No Skia, no web views, no Blood `pkg/ui`, no cross-platform UI toolkits.**
3. **Edit:** caret, typing (insert via a txn), Backspace/Delete, Enter (paragraph split via `\n`), arrow keys,
   Shift+arrows selection, mouse/touch caret placement using run `advances` from the display list. Bold/Italic/Underline
   on the selection via `nl_txn_set_format`. Undo/Redo. Every mutation goes through a transaction, and the shell
   contains **no document logic** (no text measurement for logic, no model of its own beyond a cache of the display list).
4. **IME:** route text through the platform IME API (NSTextInputClient / UITextInput / InputConnection /
   GtkIMContext / TSF CoreTextEditContext). Commit composed text through the bridge. Inline composition rendering may
   be minimal in G1, but must say so in the shell README.
5. **Chrome (Office IA, native look):** a minimal ribbon-grammar UI — File (backstage-lite: New, Open, Save, Save As,
   Info showing the fidelity report) and a Home tab with a Font group (Bold, Italic, Underline) and an Undo/Redo quick
   access toolbar. Use native controls. On macOS also mirror them in the menu bar (File/Edit/Format). On phones, a
   bottom command bar. Labels are original text; never the words Office/Word/Excel/PowerPoint/365.
6. **Shortcuts** from `nl_command_list` (the shared registry), never hard-coded per shell: Ctrl/⌘ + N O S Z Y B I U,
   F12 Save As (Windows/Linux), ⇧⌘S Save As (mac). Display strings per platform.
7. **Fidelity report:** if `unsupported` is non-empty after open, show a non-modal banner with a "Details" action listing
   the constructs. If `content_loss` is true, warn before save.
8. **Accessibility:** native a11y API on the document view (text role, value, caret/selection where the platform API
   allows), labels on every control, visible focus ring ≥2 px and ≥3:1, full keyboard operation, honour system
   light/dark/high-contrast and text scaling.
9. **Errors:** every bridge call goes through one checked helper that also checks `blood_last_trap_code()`. Errors are
   shown with the message from `nl_ctx_last_error`, never by crashing.
10. **Icons:** platform-native symbol sets (SF Symbols on Apple) or Fluent System Icons (MIT, with a PROVENANCE entry
    in `design/icons/PROVENANCE.md`). App icon: an original monogram "N" on an indigo rounded square, drawn by you as
    vector, with provenance recorded.

## Rules

- Work only in your `shells/<platform>/` dir (plus your CI workflow file and PROVENANCE entries). Don't edit core/ or bridge/.
- The real core library arrives later in `bridge/out/` (built by `bridge/build_all.sh` from the core builder). Until then
  you MAY write a test double in `shells/<platform>/testsupport/` that implements nightlife.h with trivial behaviour so you
  can compile and click through. It MUST be excluded from release builds, named `*_FAKE_*`, and listed in your README as
  test-only. **Never present the fake as the feature.** Your final evidence must say whether it ran against the fake or the
  real core.
- Evidence: build commands + output, screenshots (save under `reports/g1/<platform>/`), and a `shells/<platform>/README.md`
  with build/run steps, what was verified, and the known gaps.
- Commit to your worktree branch in logical commits; messages end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Honesty: if you can't build or run something on this host, say so plainly with the error output.
