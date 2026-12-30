# Bridge ABI — contract v1.0 (G1 subset)

Owner: `bridge-abi`. Contract header: `bridge/include/nightlife.h` (hand-maintained, normative).
The header Blood generates (`blood build ... --emit-header`) must declare **identical** prototypes.
`bridge/tests/header_diff.sh` enforces that, and the diff must be empty except for comments and the `blood_*` runtime block.

## Principles

- Pure C ABI. Only fixed-width ints, `uint8_t*` + `size_t` pairs, and pointers to scalars.
- Every function returns `int32_t` status (`NL_OK == 0`) except `nl_abi_version`. Results come back through out-params.
- **No unwinding across FFI.** If Blood traps, the export returns 0. Because `NL_OK == 0`, callers MUST check
  `blood_last_trap_code()` after every call. The shell helper `nl_check()` does this, and a non-zero trap maps to
  `NL_E_TRAP`. *(Builder: if you can make the Blood side return a non-zero status on trap, do it and document it.)*
- **Handles** are opaque `uint64_t`, reference-checked: a freed or stale handle returns `NL_E_INVALID_HANDLE`, never UB.
  Handle 0 is never valid.
- **Strings in:** UTF-8 `(const uint8_t *ptr, size_t len)`; invalid UTF-8 → `NL_E_UTF8`. **Strings/bytes out:** a
  buffer handle; the caller reads `nl_buf_len` + `nl_buf_copy`, then `nl_buf_free`.
- **Ownership:** the caller owns every handle it receives and must free it (`nl_doc_close`, `nl_buf_free`,
  `nl_ctx_free`). Freeing a context frees all its children. Double free → `NL_E_INVALID_HANDLE`.
- **Threads:** v1.0 is single-threaded per context. Calls must come from the thread that created the context.
  Foreign threads call `blood_thread_enter()` first. A call from another thread → `NL_E_THREAD` (or trap). Async
  open/save is v1.1 (core-scheduled, shells marshal results to the UI thread).
- **File I/O lives in the shell** (sandboxed pickers on iOS/Android/macOS). Core takes and returns bytes. Shells write
  atomically: temp file + rename / `NSFileCoordinator` / SAF.
- **Transactions:** every mutation goes inside `nl_txn_begin` … `nl_txn_commit` | `nl_txn_abort`. A commit is one
  undo step. Abort restores the exact pre-begin model. Only one open txn per document; a second begin →
  `NL_E_TXN_STATE`. Mutating through a closed txn → `NL_E_TXN_STATE`.

## Status codes

| Name | Value |
|---|---|
| NL_OK | 0 |
| NL_E_INVALID_HANDLE | 1 |
| NL_E_INVALID_ARG | 2 |
| NL_E_UTF8 | 3 |
| NL_E_FORMAT | 4 (unreadable/corrupt file) |
| NL_E_UNSUPPORTED | 5 (e.g. encrypted package, legacy binary) |
| NL_E_TXN_STATE | 6 |
| NL_E_RANGE | 7 |
| NL_E_VERSION | 8 |
| NL_E_THREAD | 9 |
| NL_E_TRAP | 10 (shell-side mapping of a Blood trap) |
| NL_E_INTERNAL | 11 |

## Functions (v1.0)

```c
uint32_t nl_abi_version(void);                     /* (major << 16) | minor ; v1.0 = 0x00010000 */
int32_t  nl_ctx_new(uint32_t client_major, uint32_t client_minor, uint64_t *out_ctx); /* NL_E_VERSION if major differs or client minor > core minor */
int32_t  nl_ctx_free(uint64_t ctx);
int32_t  nl_ctx_last_error(uint64_t ctx, uint64_t *out_buf);   /* UTF-8 message for last failing call on ctx */

int32_t  nl_buf_len(uint64_t ctx, uint64_t buf, uint64_t *out_len);
int32_t  nl_buf_copy(uint64_t ctx, uint64_t buf, uint8_t *dst, size_t dst_len); /* dst_len must be >= len, else NL_E_RANGE */
int32_t  nl_buf_free(uint64_t ctx, uint64_t buf);

int32_t  nl_doc_new(uint64_t ctx, uint64_t *out_doc);
int32_t  nl_doc_open_docx(uint64_t ctx, const uint8_t *bytes, size_t len, uint64_t *out_doc);
int32_t  nl_doc_save_docx(uint64_t ctx, uint64_t doc, uint64_t *out_buf);
int32_t  nl_doc_close(uint64_t ctx, uint64_t doc);

int32_t  nl_doc_paragraph_count(uint64_t ctx, uint64_t doc, uint64_t *out_n);
int32_t  nl_doc_paragraph_text(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t *out_buf); /* plain UTF-8 */
int32_t  nl_doc_fidelity_report(uint64_t ctx, uint64_t doc, uint64_t *out_buf);  /* JSON, schema below */
int32_t  nl_doc_is_dirty(uint64_t ctx, uint64_t doc, uint32_t *out_dirty);

int32_t  nl_txn_begin(uint64_t ctx, uint64_t doc, uint64_t *out_txn);
int32_t  nl_txn_insert_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, const uint8_t *text, size_t len);
                                       /* offset must be a UTF-8 char boundary, else NL_E_RANGE; '\n' in text splits paragraphs */
int32_t  nl_txn_delete_text(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, uint64_t byte_len);
                                       /* deleting past paragraph end joins with the next paragraph */
int32_t  nl_txn_set_format(uint64_t ctx, uint64_t txn, uint64_t para, uint64_t byte_offset, uint64_t byte_len,
                           uint32_t mask, uint32_t values);  /* bits: 1=bold 2=italic 4=underline */
int32_t  nl_txn_commit(uint64_t ctx, uint64_t txn);
int32_t  nl_txn_abort(uint64_t ctx, uint64_t txn);

int32_t  nl_doc_undo(uint64_t ctx, uint64_t doc, uint32_t *out_did);
int32_t  nl_doc_redo(uint64_t ctx, uint64_t doc, uint32_t *out_did);   /* undo depth 100 */

int32_t  nl_doc_layout(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt, uint64_t *out_buf); /* display list, below */
int32_t  nl_command_list(uint64_t ctx, uint64_t *out_buf);  /* shared shortcut/command registry, JSON (subset of commands.tsv) */
```

## Fidelity report JSON

```json
{"format":"docx","level":"F1","preserved_parts":["word/styles.xml", "..."],
 "unsupported":[{"construct":"w:tbl","count":2,"handling":"preserved-verbatim|dropped-on-edit|not-rendered","location":"word/document.xml"}],
 "content_loss":false}
```

`content_loss` MUST be true whenever saving would lose anything the source file had. The shell MUST show the report
(banner + details) when `unsupported` is non-empty, and MUST warn before saving if `content_loss` is true.

## Display list (rendering ABI v1)

Core owns layout: line breaking, positions, pagination. Shells only draw. JSON v1 (a binary encoding replaces it in G2):

```json
{"v":1,"page":{"w":612000,"h":792000,"margin":72000},
 "lines":[{"para":0,"y":72000,"baseline":86000,"h":17000,
   "runs":[{"x":72000,"w":51234,"text":"Hello","byte_start":0,"font":"Carlito","size":11000,"b":0,"i":0,"u":0}]}],
 "caret_stops":"per-run advances array optional"}
```

Units: milli-points (1/1000 pt), integers only, which keeps output deterministic across platforms. G1 measures with
Carlito advance widths bundled in core (`core/fonts/Carlito-*.ttf`, SIL OFL 1.1). Shells draw each run at (x, baseline)
with the native text stack (CoreText / DirectWrite / Pango / Android Paint), using Carlito.
**G1 limitation (must stay documented):** no shaping, bidi or complex scripts. HarfBuzz arrives in G2.

## Hit testing

Shells map clicks to (para, byte_offset) from the display list runs, using per-run `advances` (milli-pt per UTF-8 char,
array included in each run). There is no shell-side text measurement for document logic.

---

# Contract v1.1 (G1 round-1 fixes) — supersedes v1.0 where stated

`nl_abi_version()` = `0x00010001`. Additive except **one semantic change** (save no longer clears dirty). Shells built
for 1.0 must update their save path. Source: round-1 findings CM-03 (core-model), platform-windows interop,
PL-013/PL-008 (platform-linux), LR-004 (layout-rendering).

## Changed

```c
int32_t nl_doc_save_docx(uint64_t ctx, uint64_t doc, uint64_t *out_buf);
/* v1.1: produces bytes ONLY. Does NOT clear the dirty flag. */
```

## Added

```c
int32_t nl_doc_mark_saved(uint64_t ctx, uint64_t doc);
/* Call after the shell has durably written the bytes from the most recent nl_doc_save_docx.
   Clears dirty. If the write failed, don't call it: the document stays dirty. */

#define NL_BOUNDARY_GRAPHEME 1   /* extended grapheme cluster (UAX #29) */
#define NL_BOUNDARY_WORD     2   /* word start/end (UAX #29 word boundaries) */
#define NL_DIR_PREV 0
#define NL_DIR_NEXT 1
int32_t nl_doc_boundary(uint64_t ctx, uint64_t doc, uint64_t para, uint64_t byte_offset,
                        uint32_t kind, uint32_t dir, uint64_t *out_byte_offset);
/* Next/previous boundary within the paragraph. At paragraph start with PREV (or end with NEXT) it returns the same
   offset; crossing paragraphs is the shell's caret-movement decision (move to para±1), not a text rule.
   Shells MUST use this for Backspace/Delete/arrow/word movement and must not segment text themselves. */
```

## Display list v1.1 additions

- `"blocks"`: per page, an array of non-text placeholders the core does not lay out yet, e.g.
  `{"kind":"table","para_after":3,"y":120000,"h":24000,"label":"Table (3×2) — not editable in this version"}`.
  Shells MUST draw a visible, labelled placeholder box (and expose it to the a11y tree). No construct may become
  invisible.
  **Clarification (v1.1, normative):** `blocks` is ONE flat top-level array, a sibling of `lines` — not nested per
  page. Its `y`/`h` use the same stacked-canvas coordinates as `lines[].y`: absolute milli-points from the top of
  page 1, where page `n` (0-based) starts at `n * page.h`, pages stacked without gaps. The top-level `"pages"`
  (page count) and per-run `"advances"` the core already emits are part of the contract. Key order is not significant.
- Manual page breaks (`w:br w:type="page"`) start a new page in layout.

## nl_doc_boundary clarifications (v1.1, normative)

- `byte_offset` must be a UTF-8 scalar boundary within the paragraph (`0..=len`), else `NL_E_RANGE`.
- An offset strictly inside a grapheme cluster (on a scalar boundary) is valid: `PREV` returns that cluster's start
  and `NEXT` its end. The same holds for `NL_BOUNDARY_WORD`: `PREV` returns the nearest word boundary `< offset`
  (or the offset itself at paragraph start), and `NEXT` the nearest boundary `> offset` (or itself at the end).
- For `NL_BOUNDARY_WORD`, the caret stops at both word starts and word ends (UAX #29 boundaries). Whether a
  shell's Ctrl+Arrow skips whitespace runs is left to the shell, but it MUST be done by calling the function again,
  never by inspecting the text.
- Each line gets `"soft_break_after": true|false` (U+000B).

## Fidelity report v1.1

`unsupported[].handling` adds `"placeholder-rendered"`. The banner text shells show must say the construct is
**visible as a placeholder and preserved on save**, not merely "preserved".

---

# Contract v1.2 (G1 round-1 performance fix) — additive

`nl_abi_version()` = `0x00010002`. Source: PERF-001 (performance critic, reports/round-1/performance.json): a
keystroke on 101 pages cost 24.9 ms median / 37.0 ms p95 in core alone, because every call re-lays out the whole
document and serialises a 3.6 MB display list.

```c
int32_t nl_doc_layout_range(uint64_t ctx, uint64_t doc, uint32_t width_milli_pt,
                            uint64_t y_from, uint64_t y_to, uint64_t *out_buf);
/* Same JSON as nl_doc_layout, but "lines" and "blocks" hold only the entries whose [y, y+h) intersects
   [y_from, y_to), in the same absolute stacked-canvas coordinates. Adds "total_h" (milli-pt height of the whole
   document) and "rev" (u64 layout revision; changes whenever any line moves). "pages" stays the full count.
   y_from > y_to -> NL_E_INVALID_ARG. Ranges past the end return empty arrays, not an error. */
```

Normative requirements:
- Core keeps layout per paragraph. An edit re-breaks only the paragraphs it touched; following paragraphs are shifted,
  not re-broken, unless pagination moves them across a page boundary (then only their y changes).
- `nl_doc_layout` (full) stays, for tests and printing; shells MUST use `nl_doc_layout_range` with their viewport
  (plus at most one viewport of overscan) on every edit and scroll.
- Budget (core only, release, Apple M4 class): txn commit + `nl_doc_layout_range` for one 1,000 pt viewport on the
  101-page perf fixture ≤ 4 ms p95, and independent of document length within 2× from 11 to 202 pages.
  End-to-end keystroke-to-paint stays ≤ 16 ms (SPEC budget).

## v1.1 as shipped (core f81e2e7) — normative additions

- `nl_doc_mark_saved` clears dirty only if no edit was committed after the latest `nl_doc_save_docx`; otherwise it
  returns `NL_OK` and the document stays dirty. On a document with no prior `nl_doc_save_docx` it returns
  `NL_E_INVALID_ARG`.
- `page.h` comes from the document (do not hardcode 792000). `page.margins` = `{top,right,bottom,left}`;
  `page.margin` is kept and equals the left margin. `width_milli_pt = 0` means the document's own page width.
- `blocks[].para_after` is 0 both for a block before paragraph 0 and for one after it; place blocks by `y`.
- `NL_BOUNDARY_WORD` stops at every UAX #29 word boundary (both sides of spaces and punctuation).
- **Range delete (normative, already implemented in core):** `nl_txn_delete_text(para, off, len)` may span any number
  of paragraphs; each paragraph break counts as exactly one byte of `len`. A selection from (p1,o1) to (p2,o2) is
  deleted with ONE call: `len = (len(p1)-o1) + Σ_{p1<i<p2} (len(i)+1) + 1 + o2` (or `o2-o1` if p1 = p2). Shells MUST
  NOT loop over paragraphs or synthesise paragraph-join deletes themselves. Source: round-2 PL-013.
- **Context loss (normative):** a context is dead ONLY after a trap (nl_check reports `NL_E_TRAP` /
  `blood_last_trap_code() != 0`). `NL_E_INTERNAL` from a call that did not trap (e.g. a failed save, out of resources)
  leaves the context and the document valid; shells MUST NOT replace the document or run trap recovery on it.
- **User-visible strings:** core messages (`nl_status_text`, `nl_ctx_last_error`) must not name third-party products;
  say "DOCX document", never a trademark (SPEC IP guardrail).
- **After a trap (core 0513a15, normative):** every later call on a trapped context returns `NL_E_TRAP`; `NL_E_INTERNAL`
  never means a lost context. Shells still make no calls after a trap except `nl_ctx_free`.

# Contract v1.3 (additive, implemented)

`nl_abi_version()` = `0x00010003`.

```c
#define NL_BOUNDARY_WORD_START 3  /* NEXT: next word start > offset; PREV: previous word start < offset */
#define NL_BOUNDARY_WORD_END   4  /* NEXT: next word end > offset;   PREV: previous word end < offset   */
```
"Word" = a UAX #29 segment containing at least one letter or digit. Lets Ctrl/Option+Arrow skip whitespace and
punctuation without shells inspecting text. Source: Apple shell report (Option-arrow stopped on both sides of spaces).
Without a further word that way the result is the paragraph's end (`NEXT`) or start (`PREV`). A letter or digit has the Unicode
general category L*, Nd or Nl, so an emoji is no word, and in text without spaces between words, such as Chinese, each
ideograph is one.

## Builder notes for shells (core v1.5)

What the core assumes about drawing, and what it does not do (LR-001, LR-008):

- **Kerning and ligatures off.** Widths are sums of the advances in the bundled Carlito fonts. Draw each run with both turned
  off, else lines end up to 3.6 % away from where the core put them.
- **Compose before drawing.** Normalise a run's `text` to NFC for the text engine. Carlito has no combining marks, so an engine
  that gets a decomposed accent takes it from another font, and wider. Offsets and `caret_stops` still count the bytes of the text the
  core gave.
- **Pages are stacked.** `y` runs down through all pages without gaps: page *n* (from 0) covers `n * page.h` to
  `(n + 1) * page.h`, and `pages` is their number.
- **No shaping, no bidirectional text.** Arabic, Hebrew and Indic text is measured character by character and placed from left to
  right. The fidelity report lists it as `complex-script-text`; characters Carlito lacks are listed as `estimated-width-text`.
- **Soft hyphens** take no room and are no place to break a line.
- **Limits.** A file of 256 MiB, 256 MiB unpacked and 64 MiB per part, and one budget of 320 MiB for all the core holds of a document and needs to
  save it. A file over a limit is `NL_E_UNSUPPORTED`; so is an edit that would go over the budget, and it changes nothing. What opened or was
  accepted can always be saved and opened again. About 16 MiB of plain text or 500,000 short paragraphs fit.
- **Very long paragraphs.** A paragraph of any size within the budget opens, can be split at any offset and can be deleted from. Only typing and
  formatting have a limit: a paragraph that gets text, or is formatted, must afterwards be at most 3 MiB long (3,145,728), else the call is
  `NL_E_UNSUPPORTED`, says that the paragraph is too long, and changes nothing. The length is the UTF-8 text plus 8 bytes for every run,
  picture, mark, or start or end of a link or similar in the paragraph, so plain text in one run can be 3,145,720 bytes long. Paragraphs that only
  become shorter are not judged, nor is what a deletion joins, nor undo and redo. Each call is judged by itself, not the whole transaction. Examples
  with plain text, all in `test_long_paragraphs` of `bridge/tests/contract_test.c`:

  | Before | Call | Result |
  |---|---|---|
  | 4,000,000 bytes | type a letter, or make 5 bytes bold | refused: the paragraph would still be too long |
  | 4,000,000 | delete 1 byte, or everything | accepted |
  | 4,000,000 | Enter at any offset, also several at once (`"\n\n\n"`) | accepted |
  | 4,000,000 | insert `"x\n"` at 100 | accepted: only the first part, now 101 bytes, gets text |
  | 4,000,000 | insert `"\nx"` at 100 | refused: the second part, 3,999,901 bytes, gets text |
  | 4,000,000 | insert `"x\ny\nz"` at 2,000,000 | accepted: all three parts are short enough |
  | 4,000,000 | Enter at 2,000,000, then type into either half | accepted, also in one transaction |
  | 2,000,000 and 2,000,000 | delete the break between them | accepted; typing into the result is refused |
  | 7,000,000 | Enter in the middle, again in each half | four parts, all of which can be typed in |
  | empty | insert 3,145,721 bytes without a line break | refused; 3,145,720 is accepted |
- **A start tag of the document or its body over 256 KiB** is refused at open with `NL_E_UNSUPPORTED`. Real ones have a few thousand bytes.
- **When deleting or splitting is refused.** Never for length, and never for lack of room for undo. In read-only content controls it is, see below.
  Two other causes are left, both only in unusual files. What an edit touches is written anew and can come out longer than it was in the file: if the document could then not be saved and opened
  again within the limits above, the call is `NL_E_UNSUPPORTED` ("would become too large to be saved and opened again"). And paragraphs that
  declare more XML names of their own than one may hold cannot be joined. The size is an estimate that is never too low. A blank
  line with a format of its own counts for up to 1.7 KB, so of blank lines pasted behind bold text about 195,000 fit into an empty document.
- **Undo** keeps 100 steps, fewer when they hold more than 64 MiB; the last step is always kept. When an edit needs the room, the oldest steps
  are dropped first. Typing, pasting or formatting that still does not fit together with its own undo is `NL_E_UNSUPPORTED` ("too large to be
  undone later").
- **A commit can be refused.** `nl_txn_commit` writes the edited paragraphs and reads them back. In a file where something below the body binds a
  further prefix to WordprocessingML, it writes and reads the whole main part, because there one paragraph can change how another one is read
  (FF-019). Should the result not save and open again with the same content, it returns `NL_E_UNSUPPORTED` with "This change can't be saved correctly, so it was not made. Nothing was changed." The document
  is then as it was at `nl_txn_begin`, undo and redo go on working, and the transaction is **closed**: do not call `nl_txn_abort` (it returns
  `NL_E_TXN_STATE`). Show the message, and draw the document again if you drew the change before the commit. It is a safety net, so that
  whatever a commit accepts can be saved. Handle it for any edit: an earlier version of this note called one cause the only one, and a review then found
  Enter and delete refused in files whose runs declare XML names of their own (FF-016, corrected). The check itself had a gap too: it looked at the edited paragraphs only, and accepted
  edits after which a file with one prefix in two meanings could not be saved (FF-019, both corrected). Of the causes found so far one stays: an XML
  element with 65,536 attributes, the most the core reads, that would have to declare one more name where the edit takes it.
  **To test your handling with the real core**, open `tests/corpus/refused-commit.docx` (copied to `bridge/corpus/` with the libraries), which is built that way, and join its second
  paragraph to the first (Backspace at the start of the second, `nl_txn_delete_text(ctx, txn, 0, 31, 1)`). That commit is refused every
  time, on every platform; every other edit of the file works. `test_refused_commit` in `bridge/tests/contract_test.c` shows the calls.
- **Read-only content controls** (v1.5). A content control inside a paragraph that is bound to data (`w:dataBinding`: a title field, a form field
  filled from custom XML) or whose content is locked (`w:lock` with `contentLocked` or `sdtContentLocked`) shows its text, and that text cannot be
  changed. Other apps put the bound data back in place of any other text, so an edit there would be lost without a word. `nl_txn_insert_text`,
  `nl_txn_delete_text` and `nl_txn_set_format` return `NL_E_UNSUPPORTED` when the range touches such text, with "This part of the document is locked
  or linked to other data, so it can't be changed here. Nothing was changed." The whole call is refused, also when only part of its range is read-only. The
  transaction stays **open** and holds what it held before: go on, commit or abort as after any other refused edit. Typing or Enter at either edge
  works and goes beside the control, whatever the control ends with. The paragraph can be joined to others and split outside the control. The report counts
  these controls as `w:sdt-read-only`. Writing the bound data is a follow-up (NL-FU-002). Controls between paragraphs are opaque blocks as before.
- **Prompts in content controls.** Text of a control that shows a prompt ("Click here to enter text", `w:showingPlcHdr`) can be edited. As soon as it
  changes, the control is saved without that mark, so that no app takes the new text for a prompt. Formatting alone does not count as a change.
- **Typing at the edge of a content control goes beside the control**, for every control, prompt or not. That holds after a deletion too: when a user types
  over a selection that reaches the first or the last character of a control's text, the new text is beside the control. If the selection was the whole
  text, the control stays and is empty (FF-021, open). Typed over a selection further inside, it stays in the control.
- **A prefix with two meanings.** Some files bind one XML prefix to WordprocessingML in one place and to something else in another. After an edit, a save
  adds a declaration of that prefix that nothing uses (`urn:unused`) to the root, so that every other paragraph goes on being read as before. A paragraph
  that binds a prefix otherwise than the root, which binds it to WordprocessingML, is an opaque block. A save without an edit changes nothing.
- **Tracked changes of a line break and of formats.** Who added, deleted or moved a line break is kept with that line break. A line break
  made here is credited to nobody: when such a paragraph is split, only the second part keeps the mark. Deleting a line break also deletes who had added or
  deleted it; the mark of the joined paragraph's own end stays. What is recorded about an earlier format (`w:pPrChange`, `w:rPrChange`) goes with
  the format: both parts of a split have it, with an id each, and when a join gives up the properties of the second paragraph, its
  records are lost with them. The report then lists them as `dropped-on-edit`, and `content_loss` is true.
  The format has at most four tracked changes of one line break, one of each kind. A paragraph with more is an opaque block (v1.5): kept
  byte for byte, drawn as a box and without a number, so no call can reach its text.
- **White space.** `xml:space` counts for a text from the nearest element around it that has it. White space that does not count by that rule is not
  part of the text, and an edited paragraph is written without it.
- **An empty line keeps its format.** The `b`, `i` and `u` of its empty run in the display list say how text typed there looks, and a save keeps
  that. An empty line gets a format by what was there: Enter behind bold text, or deleting bold text. `nl_txn_set_format` over zero bytes changes
  nothing; what a user switches on at a caret is for the shell to hold until text is typed.
- **The whole layout** is `NL_E_UNSUPPORTED` when its JSON would be longer than 64 MiB. `nl_doc_layout_range` still works.
- **Free a context on its own thread, before that thread ends.** Afterwards every thread gets `NL_E_THREAD` for it. Each context takes one
  thread-specific key of the system, of which Android has 128 per process.
- **`nl_command_list`** is generated from `docs/registry/commands.tsv` by `core/tools/gen_commands.py`.
- **Pending caret format (orchestrator decision):** zero-length `nl_txn_set_format` stays a no-op. Shells hold a
  "pending format" at a collapsed caret (e.g. Ctrl+B on an empty line) and apply it to the next inserted text in the
  same transaction. No contract change.

# Contract v1.4 (implemented; approved by the orchestrator)

`nl_abi_version()` = `0x00010004`. No function is added or changed: the 28 prototypes are those of v1.3.

What an existing call can do has changed, as described in the builder notes above:

- `nl_txn_commit` can return `NL_E_UNSUPPORTED`. The transaction is then already undone and **closed**; do not call `nl_txn_abort`.
- An empty line keeps its format through a save.
- `nl_doc_open_docx` refuses a start tag of the document or its body over 256 KiB with `NL_E_UNSUPPORTED`.

Shells must be rebuilt with the new `nightlife.h`, so that they ask for v1.4: `nl_ctx_new` then refuses an older core with `NL_E_VERSION`. A shell
built for v1.3 still starts on this core, but may call `nl_txn_abort` after a refused commit, which returns `NL_E_TXN_STATE`.

Core `727bce5` already refused commits while it answered `0x00010003`. Do not use a build between `652d4a5` and v1.4.

## Versioning rule (normative, from v1.4)

- `NL_ABI_MINOR` rises whenever a function is added, a call can return a status that it could not return before in the same situation, or what is
  refused changes in a way that this document states.
- Speed, memory and corrected mistakes do not raise it. The commit in `bridge/BUILD_RESULTS.md` identifies a build.
- A core serves every shell of the same major version whose minor version is not newer than its own.

# Contract v1.5 (implemented; approved by the orchestrator)

`nl_abi_version()` = `0x00010005`. No function is added or changed: the 28 prototypes are those of v1.4. Source: format-fidelity round 3.

What is refused now and was accepted before:

| What | What happens | What the user reads |
|---|---|---|
| Editing text in a content control that is bound to data or whose content is locked: `nl_txn_insert_text`, `nl_txn_delete_text`, `nl_txn_set_format` (FF-014) | `NL_E_UNSUPPORTED`. The transaction stays **open** with what it held before | from `nl_ctx_last_error`: "This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed." |
| Opening a file whose main part is declared as US-ASCII and has other bytes: `nl_doc_open_docx` (FF-015). That is no well-formed XML | `NL_E_FORMAT` | from `nl_ctx_last_error`: "This file is damaged or is not a DOCX document, so it cannot be opened." |
| Editing a paragraph whose end has more than four tracked changes (FF-018). The format has four kinds, and one of each | No call is refused. The paragraph is kept byte for byte as an opaque block, as a table is: it has no number, and the paragraphs around it can be edited | in the display list, a box with the label "Paragraph — not editable in this version". One without text has no box |

What the fidelity report can say now. Its JSON schema stays as it is: no new key, no new value of `handling`.

- `w:sdt-read-only`, `preserved-verbatim`: how many content controls cannot be edited. They are counted under `w:sdt` as well.
- `w:pPrChange` and `w:rPrChange`, `dropped-on-edit`: records of an earlier format that a join gave up. `content_loss` is then `true`.
- `w:p`: paragraphs kept as opaque blocks, those with more than four tracked changes at their end among them: `placeholder-rendered`, or `preserved-verbatim` without text.

What a shell has to do: be rebuilt with the new `nightlife.h`, and show the message of a refused edit, as it does for one that is too large. A shell that checks every
status needs no new code. The display list does not say which text is read-only; tell the core builder if you want to draw it differently.
A shell built for v1.4 still starts on this core.

Commits `eae0a29` to `a6a1865` already refused these while they answered `0x00010004`. Do not use a build of them.
