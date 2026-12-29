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

### Last device run

Headless emulator, AVD `Medium_Phone_API_36.0`, no physical device or tablet. **Real core** v1.1 (`f81e2e7`, SHA-256
`761938e4617a1a8076f3d19db6626ddcc615361b8dcc0ac54c955ec4125212fe`). Shell code as committed in `cdf6836`.

`am instrument`: `OK (21 tests)`, of which 20 passed and 1 was skipped by assumption.

| Class | Test | Result |
|---|---|---|
| BridgeTest | androidTextAdvancesMatchTheDisplayList | pass |
| BridgeTest | trapsAreReportedNotSwallowed | skipped (double only) |
| BridgeTest | compositionIsOneUndoStepAndKeepsTheDocumentLaidOut | pass |
| BridgeTest | aLossCausedByEditingShowsInTheReport | pass |
| BridgeTest | anEditAfterSavingStaysDirtyWhenTheSaveIsMarked | pass |
| BridgeTest | boundariesMoveByCharacterAndWordInsideAParagraph | pass |
| BridgeTest | selectionEditsAcrossParagraphs | pass |
| BridgeTest | errorsArriveWithTheirStatusAndMessage | pass |
| BridgeTest | everyG1ShortcutComesFromTheCore | pass |
| BridgeTest | openEditSaveReopen | pass |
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

**Not run on a device:** everything committed after `cdf6836`: single-call delete, trap latch, range layout, the
ABI 1.2 changes, the keyboard inset fix and NFC drawing. `assembleDebug assembleDebugAndroidTest assembleRelease`
succeeds with the real 1.2 library (SHA-256 `d2edb493ba88bf8587c38747044c9c398dc88432a8c1f769dee62410c952f1c3`), but
there was not enough free disk to boot an emulator. Also never run on a device:
`rangeLayoutFetchesTheViewportAndFollowsTheCaret`, `anUnreadableFileIsExplainedInASentenceForTheUser` and
`aLongDocumentFollowsTheCaretFromEndToEnd`.

### Host runs of the current source (macOS JVM, not Android evidence)

Core `104c565` (ABI 1.2). To save disk the tests ran **without Gradle**: all Kotlin was compiled with the cached compiler
and Compose plugin (`R` and `BuildConfig` stubbed), then JUnit ran the classes. The JNI glue also passes an NDK
`clang -fsyntax-only` for arm64.

| Core | Tests | Failures | Skipped by assumption |
|---|---|---|---|
| Real, built for macOS from `104c565`, with its DOCX corpus | 34 | 0 | trap |
| Test double | 34 | 0 | loss by editing; corpus walk |

Range layout runs against the real core here; it has not run on Android.

### Screenshots (`reports/g1/android/`)

| Files | From |
|---|---|
| 01-08 | The device run above |
| 09-10 | A manual run through the real system picker (open, type, bold, save; the saved XML held the bold run), core v1.0 |
| 11-dark | Dark theme, phone, core v1.0 |

## G1 behaviour, as of the last device run

| Behaviour | Status |
|---|---|
| New, Open, Save, Save As, reopen | Verified (stubbed picker); Open and Save also through the real picker on v1.0 |
| Unsaved-changes prompt | Verified on New, Open and Ctrl+W. The dialog's Save button is not exercised |
| Carlito at display-list positions | Verified |
| Typing, Enter, Backspace, Shift+arrows, bold | Verified |
| Italic, underline, undo, redo | Verified by shortcut; on-screen buttons not tapped |
| Copy, paste | Verified; cut not exercised |
| Shortcuts from `nl_command_list` | Verified |
| IME composition and surrounding text | Verified through `InputConnection` |
| Fidelity banner, Info, placeholder box, loss warning | Verified |
| Accessibility node and actions | Verified through the node API. **TalkBack not run** |
| Forward Delete, unshifted arrows, word and page movement | Not verified on device |
| Touch caret placement and drag | Not verified on device (JVM geometry tests only) |
| Tablet ribbon | **Not verified.** It was invisible before the overpaint fix; not looked at since |
| Focus order, high contrast, large text, re-layout on resize | Not verified |

## Known defects and gaps

- Screenshots 01-08 show the page area about one line tall with the soft keyboard open, because the keyboard height
  was applied twice. The fix has **not been run on a device**.
- The page is laid out at the document's own width and only zoomed, so text on a phone is smaller than in the
  screenshots, and large text pans sideways.
- Composition is minimal: the composing text is in the document (one undo step per word), a cursor position other than
  the end is not honoured, and cancelling an empty composition can leave a redo entry.
- No selection handles, magnifier, context menu or pinch zoom.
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
