# NightWord for Android (G1 shell)

Kotlin, Jetpack Compose chrome, a custom `View` for the page, and a thin C JNI layer over
`bridge/include/nightlife.h`. arm64-v8a only, minSdk 28, compileSdk 37.2, targetSdk 37.

## Build

JDK 21, the Android SDK with platform 37.2, NDK 29.0.13846066, CMake 3.22.1. Set `sdk.dir` in
`local.properties` or export `ANDROID_HOME`.

1. Build the core (`bridge/build_all.sh`) and put `libnightlife_core.so` in `app/src/main/jniLibs/arm64-v8a/`
   (git-ignored).
2. `./gradlew assembleDebug`

The header is read from `bridge/include/nightlife.h`. **This branch has no `bridge/`**, so until it is merged pass
`-PnlHeaderDir=<directory containing the header that matches the .so>`. The shell needs ABI 1.3 or later.

Without the core `.so`, a debug build links the test double and sets `BuildConfig.USING_FAKE_CORE`. A release build
refuses to configure without the real library and header. `assembleRelease` produces an unsigned APK. Where Java
stalls on downloads, add `-Djava.net.preferIPv4Stack=true` to `JAVA_OPTS` and `org.gradle.jvmargs`.

## Test

On a device or arm64 emulator: `./gradlew connectedDebugAndroidTest`, and for recovery after a kill, with both debug
APKs installed, `testsupport/process_death_test.sh`.
On the host JVM (JNI layer and editor logic on macOS, **not Android evidence**):
`testsupport/host_tests.sh fake` or `testsupport/host_tests.sh real [REPO_ROOT]` (needs the Blood toolchain).

## UI rationale: Reflow and Page views

The repository has no separate rationale document for the Android shell, so the decisions are recorded here. The two
views are DR-0006 (`docs/decisions/` on `g0-g1`). The top bar names the view in use ("View: Reflow" or "View: Page")
and tapping it switches. Saved files do not depend on the view.

**Reflow view** is the default when the smallest screen width is under 600 dp, so a phone stays in it when turned.

- The core lays the document out so that its text column is as wide as the window, with 11 pt body text at 16 sp
  (following the system text size). The shell assumes 11 pt and does not read the
  document's body size, so larger or smaller text is drawn in proportion. The core's width is a page width and it adds margins of its own, so the shell
  asks for more and corrects from the margins it gets back.
- **The width changes only when the window's width changes (rotation, resize) or a zoom is committed.** Typing does
  not change it, and the keyboard opening changes only the height. A pinch scales the lines and re-wraps them when
  the fingers lift.
- Zoom is the text size, 50 % to 400 % of the 16 sp size.
- **Margins and page breaks are not shown.** Line and page breaks are not the document's: this view makes no claim
  about page layout.

**Page view** is the default on tablets.

- The core lays the page out at the document's own width (width 0), so line breaks match the document. Zoom only
  scales it, 25 % to 400 %, where 100 % is 4/3 dp to the point.
- It starts with 11 pt text at 16 sp, or with the whole page across the window if that is smaller, as on a phone.
- **Margins are never cut or squeezed.** Zoomed in past the window's width, the page starts scrolled to the text
  column, so the side margins are off screen until you pan or zoom out. The view follows the caret sideways and
  returns to the start of the column for a new line. A visible caret never moves the page.

In both, the File sheet has Zoom in, Zoom out and Reset zoom (and in Page view, Fit page width), so no gesture is
required. Ctrl + mouse wheel zooms.

## Saving and recovery

**Save (AND-01).** Nothing touches the file until the new bytes are proved and the old ones are kept.

1. The core writes the document to memory. The bytes are reopened by the core and their paragraphs compared with the
   open document's.
2. The file's current contents are copied to private storage and synced. If they cannot be read, nothing is written.
3. The file is opened with mode `"wt"`, written in one pass, truncated to the bytes written, flushed, and synced where the
   provider allows it.
4. It is read back and compared by length and SHA-256. On any failure the old contents are written back and checked,
   the user is told, and the document stays unsaved.
5. Only then is the document marked saved.

If the old contents cannot be restored either, a dialog offers to save the kept copy somewhere else.

There is no temporary sibling and rename: the picker grants access to one document and not to its folder, so
`DocumentsContract.renameDocument` and `moveDocument` have nowhere to work. A save is therefore not atomic. If the
process is killed part-way through, the file can be left damaged; the draft below still holds the new contents.

**Recovery (AND-02).** Unsaved changes are written to `files/draft/` in private storage within 1.5 s of an edit, and
in `onStop`. On the next start the app asks "Recover unsaved changes to <name>?" with Recover and Discard. A recovered
document is unsaved and has no file, so Save asks where to put it. The draft is dropped when the changes are saved or
discarded.

## Editing

- **By word.** Ctrl+Right goes to the end of the next word and Ctrl+Left to the start of the previous one, skipping
  spaces and punctuation, as Android text fields do. Ctrl+Delete and Ctrl+Backspace remove the same span. A double tap
  selects the word, space or punctuation run under it.
- **Refused edits.** The core refuses an edit that would take a document over its limits. Its sentence is shown in a
  dialog and the document is as it was.
- **Range layout only.** The shell never asks for a whole layout.
- **Clipboard.** Cut and copy take at most 200,000 UTF-16 units; above that they show an error. Cut deletes only after
  reading the clipboard back, so a write that fails or is silently ignored deletes nothing. A clipboard call that
  throws (binder's size limit included) is reported in a dialog, for paste too, and the document is left alone.
  Paste takes at most 8 MiB of UTF-8. Text behind a content URI is read through a stream that stops at that limit,
  and more is refused with a message. The core may refuse a smaller paste that would take the document over its own
  limits.
- **A slow clipboard.** Text behind a URI is read off the main thread. After 300 ms a progress line with Cancel
  appears, and after 5 s the read is abandoned with a message. The text goes in only if the document and the selection
  are as they were; otherwise it is dropped with a message. A second paste replaces a waiting one, and New, Open or
  Close cancels it without one.

## Test double: test-only

`testsupport/nightlife_FAKE_core.c` (with `nightlife_FAKE_advances.h` and `testsupport/contract/nightlife.h`)
imitates the ABI. It is not the product, is linked only into debug builds that lack the real library, and is never in
a release build.

## Evidence

No physical device. Both runs are on headless arm64 emulators with the **real core** `652d4a5` (ABI 1.3,
`libnightlife_core.so` SHA-256 `373038c0671c7b185bec384aaa06d7ec8174c9d489b8c0f9635b464f4196433c`) and the app code of
`c8be3fd`.

### Instrumented suite (`am instrument`, 49 tests)

| AVD | Result | `testsupport/process_death_test.sh` |
|---|---|---|
| `Medium_Phone_API_36.0` (1080x2400) | `OK (49 tests)`: 46 passed, 3 skipped by assumption | passed |
| `Pixel_Tablet` (2560x1600) | `OK (49 tests)`: 46 passed, 3 skipped by assumption | passed |

The skips are `trapsAreReportedNotSwallowed` (needs the test double) and the two halves of `ProcessDeathTest`, which
the script runs: it types, waits for the draft, force-stops the app, starts it again and recovers the text.

`aSaveThatFailsPartWayLeavesTheFileAsItWasAndTheDocumentUnsaved` injects a provider that stops part-way through the
write, in the app on both AVDs. The file is as before and the document stays unsaved.

In the UI tests only the system file picker is stubbed, with `file://` results. No run used a cloud or other
third-party document provider. These runs did not include the pass through the real system picker, or TalkBack.

**An intermittent failure** seen once on the tablet with `0a72fbb` (`aLongDocumentFollowsTheCaretFromEndToEnd`, caret
not reaching the last line after Ctrl+End) did not show in these runs. Its cause was never observed.

### Host tests (macOS JVM, not Android evidence)

`testsupport/host_tests.sh`, core `652d4a5`:

| Core | Tests | Failures | Skipped by assumption |
|---|---|---|---|
| Real, built for macOS, with its DOCX corpus | 78 | 0 | trap |
| Test double | 78 | 0 | loss by editing; an edit over the core's limits; corpus walk |

| Tests | Show |
|---|---|
| `SafeSaveTest` | A verified save; a failure part-way and a silent truncation are both restored; an unreadable file is left alone; a failed restore keeps the old copy; the draft store |
| `CoreContractChecks` (also on the devices) | Word movement and deletion; refused edits change nothing; a cut that cannot reach the clipboard deletes nothing; oversize, broken, stalled, cancelled and late pastes change nothing; a toggle over many pages |
| `theLayoutWidthChangesWithTheWindowAndZoomButNeverWithTyping`, `theReflowColumnFitsTheWindowWhateverTheDocumentsMargins` | The DR-0006 width rules, and the reflow column for margins from 0 to 2 inches |
| `PageViewportTest`, `PageGapsTest` | Zoom, framing, panning, and the removal of page margins in Reflow |

### Screenshots (`reports/g1/android/`)

| Files | From |
|---|---|
| 01-08, 13 | The phone run |
| 14-reflow, 15-page-view | Both views of one document, phone |
| 16-recovery-prompt, 17-save-failed | The prompt after a force-stop, and the injected save failure, phone |
| tablet-* | The same from the tablet run |
| 09-12 | **From `0a72fbb`, not repeated:** 09-10 through the real system picker by hand, 11 dark theme, 12 the tablet ribbon. That build had neither view and cropped the side margins |

## G1 behaviour

| Behaviour | Status |
|---|---|
| New, Open, Save, Save As, reopen | Verified (stubbed picker); Open and Save through the real picker on `0a72fbb` only |
| Save keeps the old file on failure | Verified with an injected failure. **Not tried against a real provider** |
| Recovery after the process dies | Verified by force-stop on both AVDs |
| Unsaved-changes prompt | Verified on New, Open, Ctrl+W; Back seen by hand on `0a72fbb`. The dialog's Save button is not exercised |
| Carlito at display-list positions, kerning and ligatures off | Verified |
| Typing, Enter, Backspace, Shift+arrows, bold | Verified |
| Italic, underline, undo, redo | Verified by shortcut; on-screen buttons not tapped |
| Cut, copy, paste, clipboard limits and failures | Verified; failures are injected with a stand-in clipboard |
| Paste of a URI-backed clip, the progress line | Waiting, limits and dropping are tested with stand-in streams. **The content provider calls and the progress line have not run** |
| Shortcuts from `nl_command_list` | Verified |
| IME composition and surrounding text | Verified through `InputConnection` |
| Fidelity banner, Info, placeholder box, loss warning | Verified |
| Ctrl+arrows by word, refused edits | The editor operations are verified, with injected refusals; **the Ctrl+arrow key events are not sent by any test** |
| Long document with range layout | Verified |
| Page stays above an open on-screen keyboard | Verified on both AVDs |
| Reflow view, view switch, zoom commands, Page view caret following | Verified |
| Pinch zoom | Verified with injected touch events, not fingers |
| Tablet ribbon | Drawn and not painted over; its Bold button is clicked by a test |
| Accessibility node and actions | Verified through the node API. **TalkBack not run** |
| Forward Delete, unshifted arrows, page movement | Not verified on device |
| Touch caret placement and drag | Not verified on device (JVM geometry tests only) |
| Focus order, high contrast, large text, rotation, window resize | Not verified |

## Known defects and gaps

- Page view on a phone is either small (the whole width) or needs sideways panning.
- The view and zoom chosen are forgotten when the process ends. Ctrl with + or - does not zoom, because the command
  registry assigns zoom no shortcut.
- Opening in Reflow view lays the document out twice or more: at its own width, then at the window's. Rotation and
  zoom commit re-lay out on the main thread.
- On the tablet with the on-screen keyboard open, title bar, ribbon and keyboard leave about a quarter of the screen
  for the page.
- Info lists the report in the core's own codes (`w:tbl`, `placeholder-rendered`).
- Composition is minimal: the composing text is in the document (one undo step per word), a cursor position other than
  the end is not honoured, and cancelling an empty composition can leave a redo entry.
- No selection handles, magnifier or context menu.
- A save is not atomic (see Saving and recovery). A provider that publishes a write later than the read-back would be
  reported as a failed save and have the old contents written back.
- A process death within 1.5 s of an edit can lose that edit. The recovered document keeps neither its undo history
  nor its link to the file, and content already dropped when the draft was written is not listed in its report.
- If the dialog offering the earlier copy after a failed restore is dismissed, the copy stays in private storage with
  no way back to it.
- Drafts are written on the main thread. Two windows of the app would share one draft.
- Swiping the app away does not prompt. The draft covers that case; it was tried with a force-stop, not with a swipe.
- The hardware Tab key moves focus and cannot type a tab. Clipboard is plain text. No print, find or replace.
- No shaping or bidirectional layout. No per-character bounds for accessibility services.
- After a core trap the app makes no further core calls, so changes since the last draft cannot be saved.
- Every edit still reads all paragraph texts from the core, so keystroke cost grows with document length even with
  range layout.
- Placeholders are in the accessibility tree only while near the viewport.
- A provider that ignores both cancellation and the closing of its stream keeps one background thread blocked until
  the process ends.
- Opening and saving run on the main thread. No CI workflow.
- `design/icons/PROVENANCE.md` was created on this branch; other shell branches may create it too.
