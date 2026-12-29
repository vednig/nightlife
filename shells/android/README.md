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
`-PnlHeaderDir=<directory containing the header that matches the .so>`. The shell needs ABI 1.1 or later.

Without the core `.so`, a debug build links the test double and sets `BuildConfig.USING_FAKE_CORE`. A release build
refuses to configure without the real library and header. `assembleRelease` produces an unsigned APK. Where Java
stalls on downloads, add `-Djava.net.preferIPv4Stack=true` to `JAVA_OPTS` and `org.gradle.jvmargs`.

## Test

On a device or arm64 emulator: `./gradlew connectedDebugAndroidTest`.
On the host JVM (JNI layer and editor logic on macOS, **not Android evidence**):
`testsupport/host_tests.sh fake` or `testsupport/host_tests.sh real [REPO_ROOT]` (needs the Blood toolchain).

## Test double: test-only

`testsupport/nightlife_FAKE_core.c` (with `nightlife_FAKE_advances.h` and `testsupport/contract/nightlife.h`)
imitates the ABI. It is not the product, is linked only into debug builds that lack the real library, and is never in
a release build.

## Evidence

No physical device. Both runs use the **real core** `0513a15` (ABI 1.2, `libnightlife_core.so` SHA-256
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

**The intermittent failure:** in the first tablet run after a cold boot, `aLongDocumentFollowsTheCaretFromEndToEnd`
timed out waiting for the caret on the last line after Ctrl+End. It did not recur in 8 more full tablet runs (3 just
after a reboot), 4 runs of the UI class or 2 runs of the test alone. **The cause is unknown**: it may be the test
sending the key too early, or a fault in scrolling with range layout. The test now prints caret and focus state if it
happens again. The phone run used the test APK from before that message was added.

### Host tests (macOS JVM, not Android evidence)

35 tests, 0 failures, both with the real core built for macOS from `0513a15` (with its DOCX corpus) and with the test
double. Skipped by assumption: the trap test (real); loss by editing and the corpus walk (double). They ran without
Gradle: Kotlin compiled with the cached compiler and Compose plugin (`R` and `BuildConfig` stubbed), then JUnit.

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
| Copy, paste | Verified; cut not exercised |
| Shortcuts from `nl_command_list` | Verified |
| IME composition and surrounding text | Verified through `InputConnection` |
| Fidelity banner, Info, placeholder box, loss warning | Verified |
| Long document with range layout | Verified, apart from the intermittent failure above |
| Page stays above an open on-screen keyboard | Verified on both AVDs |
| Tablet ribbon | Drawn and not painted over; its Bold button is clicked by a test |
| Accessibility node and actions | Verified through the node API. **TalkBack not run** |
| Forward Delete, unshifted arrows, word and page movement | Not verified on device |
| Touch caret placement and drag | Not verified on device (JVM geometry tests only) |
| Focus order, high contrast, large text, rotation, window resize | Not verified |

## Known defects and gaps

- **Text on a phone is very small** (body text about 9 dp): the page is laid out at the document's own width, only
  zoomed to fit, and there is no pinch zoom. Large text settings enlarge it but then the page pans sideways.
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
- With range layout, placeholders are in the accessibility tree only while near the viewport.
- Opening and saving run on the main thread. No CI workflow.
- `design/icons/PROVENANCE.md` was created on this branch; other shell branches may create it too.
