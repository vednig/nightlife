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

On a device or arm64 emulator: `./gradlew connectedDebugAndroidTest`.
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

Builds up to `0a72fbb`, including every screenshot below, have neither view: they **cropped the side margins** to fit
the document's text column to the window. That is why the text in them starts near the left edge of a phone.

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

**The device results and screenshots here are from before Reflow view, pinch zoom and core `652d4a5`** (see "Since the last
device run"). No physical device. Both runs use the **real core** `0513a15` (ABI 1.2, `libnightlife_core.so` SHA-256
`5c7889fa01230d4f38ae79fee4984a40340eb0e5a69eda0898e0016c4e9d00cc`) on headless arm64 emulators, shell code `0a72fbb`.

### Instrumented suite (`am instrument`, 25 tests)

| AVD | Full runs | Result |
|---|---|---|
| `Medium_Phone_API_36.0` (1080x2400) | 1 | `OK (25 tests)`: 24 passed, 1 skipped by assumption |
| `Pixel_Tablet` (2560x1600) | 9 | 8 runs `OK (25 tests)`; **1 run had 1 failure** (below) |

| Class | Test | Result |
|---|---|---|
| BridgeTest | androidTextAdvancesMatchTheDisplayList | pass |
| BridgeTest | trapsAreReportedNotSwallowed | skipped (needs the test double) |
| BridgeTest | compositionIsOneUndoStepAndKeepsTheDocumentLaidOut | pass |
| BridgeTest | aLossCausedByEditingShowsInTheReport | pass |
| BridgeTest | anEditAfterSavingStaysDirtyWhenTheSaveIsMarked | pass |
| BridgeTest | boundariesMoveByCharacterAndWordInsideAParagraph | pass |
| BridgeTest | rangeLayoutFetchesTheViewportAndFollowsTheCaret | pass |
| BridgeTest | anUnreadableFileIsExplainedInASentenceForTheUser | pass |
| BridgeTest | selectionEditsAcrossParagraphs | pass |
| BridgeTest | aRangeAcrossParagraphsIsDeletedWithOneCall | pass |
| BridgeTest | errorsArriveWithTheirStatusAndMessage | pass |
| BridgeTest | everyG1ShortcutComesFromTheCore | pass |
| BridgeTest | openEditSaveReopen | pass |
| EditorUiTest | aLongDocumentFollowsTheCaretFromEndToEnd | pass; **intermittent on the tablet** |
| EditorUiTest | editThatCostsContentWarnsBeforeSaving | pass |
| EditorUiTest | documentIsExposedAsAnEditableTextNode | pass |
| EditorUiTest | saveAsWritesANewFile | pass |
| EditorUiTest | imeContractOperations | pass |
| EditorUiTest | unsupportedContentShowsTheBannerAndReport | pass |
| EditorUiTest | openTypeBoldSaveReopen | pass |
| EditorUiTest | failedOpenKeepsTheCurrentDocument | pass |
| EditorUiTest | dirtyDocumentPromptsBeforeBeingReplaced | pass |
| EditorUiTest | hardwareKeyboardTypesWithoutTouchingThePageFirst | pass |
| EditorUiTest | keyboardShortcutsUndoRedoAndClipboard | pass |
| EditorUiTest | unsavedEditsSurviveRecreation | pass |

In the UI tests only the system file picker is stubbed, with `file://` results.

**The intermittent failure** (seen on `0a72fbb`): in the first tablet run after a cold boot, `aLongDocumentFollowsTheCaretFromEndToEnd`
timed out waiting for the caret on the last line after Ctrl+End. It did not recur in 8 more full tablet runs (3 just
after a reboot), 4 runs of the UI class or 2 runs of the test alone. **The cause was not observed.** The likely one, found by reading the code:
a newly opened document reached the page only at the next recomposition, after the old one was closed, so a key
arriving in between was lost. The document is now handed to the page at once, and the test waits until the page holds
it, is focused and is served by input. Neither change has run on a device. A scrolling fault is less likely: a new
check holds the caret at both ends of a long document for window heights from a sliver to several pages, on the real
core. The phone run used the test APK from before the failure message gained caret and focus state.

### Since the last device run

**Not run on a device or emulator:** core `652d4a5` (ABI 1.3, `libnightlife_core.so` SHA-256
`373038c0671c7b185bec384aaa06d7ec8174c9d489b8c0f9635b464f4196433c`), moving by word, refused edits, Reflow view and the view switch, Page view's zoom, panning and caret following,
the zoom commands, the hand-over of a new document, and these instrumented tests:
`aPhoneReflowsToTheScreenAndPageViewIsOneTapAway`, `theCaretStaysInViewAlongALineWiderThanTheWindow`,
`pinchingZoomsAndSoDoTheZoomCommands`, the eighteen new checks in `CoreContractChecks`, the clipboard limit and failure handling (cut added to
`keyboardShortcutsUndoRedoAndClipboard`, not run) (passed on the host) and the new
waiting condition in the others. The 25 tests above now run with a phone in Reflow view, which none of them has done
on a device. `assembleDebug assembleDebugAndroidTest assembleRelease` succeeds.

### Host tests (macOS JVM, not Android evidence)

`testsupport/host_tests.sh`, core `652d4a5`:

| Core | Tests | Failures | Skipped by assumption |
|---|---|---|---|
| Real, built for macOS, with its DOCX corpus | 72 | 0 | trap |
| Test double | 72 | 0 | loss by editing; an edit over the core's limits; corpus walk |

For contract 1.3:

| Test | Shows |
|---|---|
| `wordStartsAndEndsSkipSpacesAndPunctuation`, `movingByWordCrossesParagraphsAndDeletesWholeWords` | Where Ctrl+arrows stop and what Ctrl+Backspace and Ctrl+Delete remove |
| `aRefusedEditChangesNothingAndTheDocumentStaysUsable` | With `NL_E_UNSUPPORTED` injected: insert, delete and format leave text, selection and saved XML as they were; a refused composition update keeps the word composed so far |
| `anEditTooBigForTheCoreIsRefusedInASentenceAndChangesNothing` | The real core refuses a 4 MiB insert with "The document would become too large. Nothing was changed." |
| `aCutThatCannotReachTheClipboardDeletesNothing` | With the clipboard made to throw, to ignore the write or to refuse the read-back: text, selection, dirty flag and undo history are unchanged |
| `aSelectionTooLongForTheClipboardIsNeitherCutNorCopied`, `aPasteThatCannotReadTheClipboardChangesNothing` | The limit, and a failed paste |
| `clipTextBehindAStreamIsReadUpToTheLimitAndNoFurther`, `aPasteOverTheLimitOrCutShortChangesNothing` | An endless stream is dropped at 8 MiB; an oversize or broken read leaves text, selection and dirty flag as they were |
| `aStalledPasteIsAbandonedAtTheTimeLimitWithoutBlockingTheCaller`, `aWaitingPasteCanBeCancelledAndSaysNothing` | With a stream that hangs: the calling thread keeps running, the read is dropped at the limit or on Cancel, the indicator goes up and down, the document is unchanged |
| `aPasteArrivingAfterAChangeIsDroppedWithAReason`, `aPasteArrivingAfterAnotherDocumentOpenedGoesNowhere`, `anotherPasteTakesThePlaceOfAWaitingOne` | A late arrival after typing, a caret or selection move, an undone edit or a new document changes nothing |
| `aToggleOverManyPagesLooksAtAllOfThem` | Bold over a long selection is judged from ranges of two pages at most |

For DR-0006, on both cores:

| Test | Shows |
|---|---|
| `theLayoutWidthChangesWithTheWindowAndZoomButNeverWithTyping` | Records every width passed to the core: one value through typing, new paragraphs, delete, undo, redo, select all and bold; unchanged by a height-only resize or an uncommitted pinch; new on rotation and zoom commit; 0 in Page view |
| `theReflowColumnFitsTheWindowWhateverTheDocumentsMargins` | The column is within 1 pt of the one asked for, and no visible text passes it, for margins from 0 to 2 inches |
| `PageViewportTest` (15), `PageGapsTest` (4) | Zoom, framing, panning, and the removal of page margins in Reflow |

These drive `PageModel`, which the view calls. That the view calls it at the right moments (size change, end of pinch,
zoom command, view switch) is read from the code, not tested on the host. Gestures and drawing are not covered.

### Screenshots (`reports/g1/android/`)

| Files | From |
|---|---|
| 01-08, 13 | The phone run |
| 09-10 | Phone, by hand through the real system picker: open, type, bold, save. The saved XML held the bold run |
| 11-dark | Phone, dark theme, same document |
| 12-tablet-ribbon | Tablet, by hand, on-screen keyboard closed |
| tablet-02, tablet-05 | From a tablet run, on-screen keyboard open |

## G1 behaviour

| Behaviour | Status |
|---|---|
| New, Open, Save, Save As, reopen | Verified (stubbed picker); Open and Save also through the real picker |
| Unsaved-changes prompt | Verified on New, Open, Ctrl+W; Back seen by hand. The dialog's Save button is not exercised |
| Carlito at display-list positions, kerning and ligatures off | Verified |
| Typing, Enter, Backspace, Shift+arrows, bold | Verified |
| Italic, underline, undo, redo | Verified by shortcut; on-screen buttons not tapped |
| Copy, paste | Verified on `0a72fbb`, before the limit and failure handling |
| Cut, clipboard limits and failures | **Not run on a device**; tested on the host with a stand-in clipboard |
| Paste of a URI-backed clip, the progress line | **Not tested on Android**: waiting, limits and dropping are tested on the host with stand-in streams; the content provider calls and the progress line have not run |
| Shortcuts from `nl_command_list` | Verified |
| IME composition and surrounding text | Verified through `InputConnection` |
| Fidelity banner, Info, placeholder box, loss warning | Verified |
| Ctrl+arrows by word, refused edits | **Not run on a device**; tested on the host |
| Long document with range layout | Verified in the old view, apart from the intermittent failure above |
| Page stays above an open on-screen keyboard | Verified on both AVDs |
| Reflow view, view switch | **Not run on a device**; width and column rules tested on the host |
| Pinch zoom, zoom commands, Page view panning | **Not run on a device** |
| Tablet ribbon | Drawn and not painted over; its Bold button is clicked by a test |
| Accessibility node and actions | Verified through the node API. **TalkBack not run** |
| Forward Delete, unshifted arrows, word and page movement | Not verified on device |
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
- A Storage Access Framework save cannot be atomic. A failed write leaves a recovery copy
  (`files/recovery/unwritten.docx`) with no UI to restore it.
- Nothing survives process death; swiping the app away does not prompt.
- The hardware Tab key moves focus and cannot type a tab. Clipboard is plain text. No print, find or replace.
- No shaping or bidirectional layout. No per-character bounds for accessibility services.
- After a core trap the app makes no further core calls, so unsaved changes cannot be saved.
- Every edit still reads all paragraph texts from the core, so keystroke cost grows with document length even with
  range layout.
- Placeholders are in the accessibility tree only while near the viewport.
- A provider that ignores both cancellation and the closing of its stream keeps one background thread blocked until
  the process ends.
- Opening and saving run on the main thread. No CI workflow.
- `design/icons/PROVENANCE.md` was created on this branch; other shell branches may create it too.
