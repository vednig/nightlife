# NightWord for macOS and iOS (G1)

Two native apps over one package:

- `NightlifeKit/`: checked Swift wrapper over the C bridge, display-list decoder, Core Text renderer, editing
  controller and the SwiftUI controls both apps use.
- `macOS/`: NSDocument app, macOS 15+, arm64. The page is an `NSView` with `NSTextInputClient`.
- `iOS/`: SwiftUI app, iOS 17.4+, iPhone and iPad. The page is a `UIView` with `UITextInput`.

No Skia, web view, cross-platform UI toolkit or copied core code. No document logic: text, formatting, layout, undo,
shortcuts and saving all come from the core.

## Build and run

Needs Xcode 26 and `xcodegen` (`brew install xcodegen`). Everything built goes in `build/` (git-ignored). The Xcode
project is generated from `project.yml` and is not committed.

```sh
scripts/use-core.sh [BRIDGE_DIR]          # copies the real core from bridge/out into build/core
scripts/build-app.sh macos Release        # or: macos Debug, ios-sim Debug, ios Release (unsigned)
open build/xcode/Build/Products/Release/NightWord.app
```

Tests:

```sh
NL_CORPUS_DIR=../../tests/corpus/docx scripts/test-kit.sh real     # without NL_CORPUS_DIR the corpus test has no files
scripts/build-app.sh macos Debug build-for-testing && scripts/test-app.sh Debug ../../reports/g1/macos
scripts/build-app.sh ios-sim Debug build-for-testing && scripts/test-ios.sh SIMULATOR_UDID Debug ../../reports/g1/ios/iphone
```

`test-app.sh` runs tests **inside the real app**: they send `NSEvent`s through `NSApp.sendEvent` and photograph the
windows. The separate XCUITest (`UITests/macOS`, scheme `NightWordUI`) needs someone to approve Automation Mode.

## Status: contract v1.3, on the real core

The app needs a v1.3 core (`nl_ctx_new` refuses an older one) and `nightlife.h`; `scripts/use-core.sh` supplies both.

| Suite | Real v1.3 core | Test double |
|---|---|---|
| Kit, 42 tests | Core 727bce5: 39 pass, 3 skipped (they need a core that fails on request) | 38 pass, 3 skipped (it has no limits), 1 fails: the corpus test, because the double cannot read files 12 and 14 |
| macOS hosted, 19 tests | Core 727bce5: 19 pass | Not run on this core version |
| iOS UI, 16 tests; iOS in-app, 7 tests | **No complete run in this state**; they compile. Before the text-size and margin changes, on core f50ea86, the 14 UI tests of then gave 13 pass and 1 skipped (needs the double), and the 3 in-app tests passed, on iPhone 16 and on iPad Pro 11-inch | Not run on this core version |

On core 727bce5 there is only a part of one iPad run, of commit 264e78a, stopped when the Mac had less than 2 GiB free
(`reports/g1/ios/ipad/ui-264e78a-stopped-by-disk-limit.log`). In-app: 5 of 6 passed. UI: 7 passed, 1 was skipped (needs the
double), 1 was cut off and 7 never started, among them the Undo and Redo test. The in-app test that failed changed the text
size while a document was open: the document was laid out for the setting before. The scroll view now reads the setting itself,
and the test covers a layout before the next frame and one after it. **That change has only been compiled, not run.** The iPhone
has not run on this core. The refused commit and its handling, added for that core, are
shared code tested by the kit, and only with the double: no edit is known that makes the real core refuse a commit.

The iPad edit-menu test that failed at random (6 of 10 repeats) had a real cause in the app, below. After the fix it passed
10 of 10. The logs `edit-menu-*` in `reports/g1/ios/ipad` have the repeats and the probes that found it.

How the shell uses the core:

- **Layout:** `nl_doc_layout_range` for the viewport and half of one above and below; never the whole layout.
  The Mac always asks for width 0, the document's own page, and shrinks it to fit a narrow window.
- **iOS views (DR-0006):** phones start in **Reflow**, where lines break to the screen, 12-point text takes 16
  points and the pages' margins are left out, also at page breaks (`SheetFlow`);
  iPads start in **Page**. The button at the top right shows the name of the view and changes it. The width changes only for a
  new view, rotation or resizing, another system text size, and the end of a pinch, never for typing. Neither view changes what is saved.
- **Text size (Dynamic Type):** Reflow multiplies its scale by what the system does to 17-point body text, up to 2.8 times,
  and breaks the lines again. Page view keeps the document's lines, so it grows only until they fill the screen: on an
  iPad by up to 1.7 times, on a phone not at all. A new setting replaces a pinch.
- **Text units:** characters and words come from `nl_doc_boundary`. Option-Right goes to the next word end and
  Option-Left to the previous word start; crossing into another paragraph is a step of its own.
- **Refused edits:** when the core returns `NL_E_UNSUPPORTED` for an edit, its message is shown and nothing changes.
  A word being composed stays on screen, underlined, until the core takes it or it is changed or deleted. Until then,
  moving, formatting, undoing and saving stop and show the message again. An iOS draft is saved without the word.
  A refused `nl_txn_commit` has already closed its transaction, so no `nl_txn_abort` follows; caret and selection stay.
- **Pending format:** Bold, Italic or Underline at a caret is held by the shell and applied to the next text in the same
  transaction. Moving the caret drops it.
- **Edit menu on iOS:** UIKit opens it for a tap on the caret only if the finger lifts within about 0.07 s. After that its
  caret-dragging gesture takes the touch and, in a custom text view, opens nothing. `MobileCanvas` then opens the menu.
- **Deleting a selection** is one `nl_txn_delete_text`, whatever number of paragraphs it covers.
- **Traps:** every call that uses a context goes through `Core.call`, which reads the trap record at once. Only a trap
  marks the context as lost, and the only call made on it afterwards is `nl_ctx_free`. `NL_E_INTERNAL` without a trap
  leaves the document open and editable. Each document has its own context, so a trap loses only that document.
- **Error text** comes from `nl_ctx_last_error` or `nl_status_text`, as the header says for each status.
- **Accents:** text is composed (NFC) for drawing only; caret stops keep the core's advances for the original text.

Keystroke to paint in a Debug build on the real core 727bce5 (budget 16 ms), three runs on battery with no emulator or
simulator running and a load average near 5: 1.0 to 1.1 ms for 7 lines and 8.3 to 8.4 ms for 3,300 lines. It was 0.6 and
4.8 ms with core 652d4a5, but the two were not compared under the same conditions, so the reason is not known. Release was
not measured.

## Which core

`Debug` and `Release` link the real core.

| Library | SHA-256 starts |
|---|---|
| macOS arm64 | `ebe0aa28` |
| iOS arm64 | `4be6f02f` |
| iOS Simulator arm64 | `cad8e62c` |
| `nightlife.h` | `05728b67` |

These are core 727bce5. The last complete iOS runs used the simulator library `e2b716fe` from f50ea86.

**Test-only:** `testsupport/nightlife_FAKE_core.cpp` is a test double. Only the `Debug-FAKE` configuration links it,
and that build shows "TEST CORE, not the product engine" in the window. It is not a feature. Its marker strings are
absent from both Release executables; the same search does find them in the `Debug-FAKE` build.

## Evidence

The macOS column is from core 727bce5. The iOS column is from core f50ea86, except 10 to 13 on iPhone, which are older, from
the v1.0 core. In both screenshots 22, and in 18 on iPhone, the name on
the view button is caught in mid-change; 21 on both and 20 on iPhone show it settled.

"Hosted" is a hosted macOS test, "UI test" is XCUITest on simulators with iOS 18.5 (iPhone 16, and iPad Pro
11-inch where it says iPad), and "kit" is a NightlifeKit test. Screenshots are in `reports/g1/macos`,
`reports/g1/ios/iphone` and `reports/g1/ios/ipad`.

| G1 behaviour | macOS | iOS |
|---|---|---|
| New, Open, Save, Save As | Verified: hosted open, ⌘S in place, save to a new file, reopen (01, 03). **Not verified:** clicking through the Open and Save panels | Verified: UI tests open and Save As through the system file picker, save and reopen, with the new file confirmed on disk (02, 03, 07, 09). Open and save also on iPad |
| Unsaved-changes prompt | Verified: hosted (04) | Verified: UI test (06) |
| Unsaved text survives iOS ending the app | n/a | Verified: UI test on iPad (ipad/14) |
| Render the display list, Carlito, resize | Verified: hosted and kit (01, 14), 101 pages (16) | Verified on iPhone and iPad in portrait. **Not verified:** rotation |
| Typing, Backspace, Enter, arrows, Shift+arrows | Verified: hosted key events | Typing verified by UI test. **Not verified:** hardware-keyboard arrows |
| Mouse or touch caret and selection | Verified: hosted mouse events (08), Select All in 101 pages (17) | Tap verified by UI test. **Not verified:** dragging selection handles |
| Bold, Italic, Underline, Undo, Redo | Verified: hosted (02) | Bold, Undo and Redo verified by UI test (01). Italic and Underline use the same code but were not tapped |
| Input method (IME) | Composition, commit and cancel verified by calling `NSTextInputClient` directly (09). **Not verified:** a real Japanese or Chinese input method | **Not verified:** composition was never run |
| Ribbon, menus, command bar | Verified: hosted, menus checked against the registry | Verified: iPhone command bar, iPad ribbon (ipad/01) |
| Shortcuts from `nl_command_list` | Verified: hosted, including ⌘B, ⌘Z and ⌘S | **Not verified:** no hardware-keyboard test |
| Fidelity banner and Details | Verified: hosted (05, 06) | Verified: UI test on iPhone and iPad (04, 05) |
| Warning before a save that loses content | **Test double only** (`test-double/07`); Cancel leaves the file untouched. The real core never reported a loss | **Test double only** (`ipad/test-double/15`): Cancel keeps the edits, Save Anyway saves |
| An edit the core refuses | Verified: hosted (18), and by kit test for typing and formatting. A refused commit: **test double only** | Kit test only |
| Reflow and Page views (DR-0006) | n/a: always the page | Verified: UI test (21, 22; zoomed 23), and in-app tests that typing keeps the width |
| Edit menu for a tap on the caret | n/a | Verified: UI test with short and long touches, one menu, closed by a further tap (24) |
| Accessibility | Role, value, selection and labels verified through the API in process; focus ring contrast by kit test. **Not verified:** VoiceOver itself | Labels and value verified through XCUITest. **Not verified:** VoiceOver itself |
| Light, dark, contrast, text size | Light and dark verified (10, 11). High-contrast page drawing verified through a test override (12, 13). **Not verified:** the real Increase Contrast switch, text scaling | Dark, Increase Contrast and accessibility text size verified by screenshot using the simulator's settings (10 to 13) |
| Errors | Verified: a corrupt file shows the engine's sentence and the app keeps running (15). A trap and a failed save were simulated with the **test double only** | Verified: corrupt file (08). **Not verified:** a real trap |
| Release build | Builds for arm64, macOS 15.0. The tests ran on Debug | Device build compiles unsigned for arm64, iOS 17.4. **Never run on a device** |

Logs: `hosted-real-v1.3.log` and `kit-real-v1.3.log` in `reports/g1/macos`, and the same for the double in `test-double`.
With the real core the corpus test opened, edited, saved and reopened 17 files with the same text, and 5 damaged or
unsupported files were refused with typed errors.

## Input methods

Text goes through `NSTextInputClient` and `UITextInput`. Composition is shown over the page with an underline and only
reaches the document when committed. It is an overlay, so the text after the caret does not move until then.

## Provenance

`PROVENANCE.md` records the source, licence and hash of every bundled image and font; `scripts/check-provenance.sh`
checks it.

## Known gaps

- Zoom is by pinch only: the command registry has no zoom commands, so there is no menu item or shortcut.
- Undo and redo read every paragraph again, and VoiceOver line numbers need the full layout. The bridge has no call
  that says what changed or where a line number is.
- Each typed character is one undo step.
- After an engine trap, that document's unsaved changes are lost; there is no recovery.
- In Reflow a document ends with the rest of its last page as blank space, which is long at the largest text sizes.
- On iPad, File appears twice: in the title bar and as a ribbon tab.
- No text shaping or right-to-left layout. No Insert menu on macOS, and View has only system items.
- macOS does not autosave, so a file is never rewritten without the content-loss warning.
