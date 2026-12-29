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

## Status: contract v1.1, waiting for its core

The code targets bridge contract v1.1. The latest core in `bridge/out` is still v1.0, so **`Debug` and `Release` do not
link today**: `nl_doc_boundary` and `nl_doc_mark_saved` are undefined. Only `Debug-FAKE` builds until a v1.1 core is
copied in with `scripts/use-core.sh`. Commit `dd36720` is the last one that builds with the real core.

| New in v1.1 | Test double | Real core |
|---|---|---|
| Saving stays "edited" until the file is written, then `nl_doc_mark_saved` | Passes: kit, hosted (including a failed save), iPad | Not run |
| Arrows, Backspace, Delete, word moves and clicks use `nl_doc_boundary` | Passes: kit (emoji family, combining accent, words, paragraph ends), hosted | Not run |
| Placeholder box for tables and similar, drawn and listed for accessibility | Passes: kit, hosted, iPad | Not run |
| Banner says placeholders are kept when you save | Passes: kit, wording only | Not run |

Results with the test double: kit 25 of 26 (it cannot read corpus file 12), hosted macOS 16 of 16, iPad UI tests 8 of 8.

The core decides where characters and words begin and end. The shell adds only movement policy: Option-arrow skips
spaces and punctuation, and moving past a paragraph's end goes to the next paragraph. On iOS, double-tap word selection
and autocorrect still use the system's own word rules.

## Which core

`Debug` and `Release` link the real core. The evidence table below was made with the real v1.0 core at commit `dd36720`,
except where it says **test double**.

| Library | SHA-256 starts |
|---|---|
| macOS arm64 | `d76015f5` |
| iOS arm64 | `6ec0fab2` |
| iOS Simulator arm64 | `95400e50` |
| `nightlife.h` | `f7b3b707` |

**Test-only:** `testsupport/nightlife_FAKE_core.cpp` is a test double. Only the `Debug-FAKE` configuration links it,
and that build shows "TEST CORE, not the product engine" in the window. It is not a feature. Its marker strings are
absent from both Release executables; the same search does find them in the `Debug-FAKE` build.

## Evidence

"Hosted" is a hosted macOS test, "UI test" is XCUITest on simulators with iOS 18.5 (iPhone 16, and iPad Pro
11-inch where it says iPad), and "kit" is a NightlifeKit test. Screenshots are in `reports/g1/macos`,
`reports/g1/ios/iphone` and `reports/g1/ios/ipad`.

| G1 behaviour | macOS | iOS |
|---|---|---|
| New, Open, Save, Save As | Verified: hosted open, ⌘S in place, save to a new file, reopen (01, 03). **Not verified:** clicking through the Open and Save panels | Verified: UI tests open and Save As through the system file picker, save and reopen, with the new file confirmed on disk (02, 03, 07, 09). Open and save also on iPad |
| Unsaved-changes prompt | Verified: hosted (04) | Verified: UI test (06) |
| Unsaved text survives iOS ending the app | n/a | Verified: UI test on iPad (ipad/14) |
| Render the display list, Carlito, resize | Verified: hosted and kit (01, 14) | Verified on iPhone and iPad in portrait. **Not verified:** rotation |
| Typing, Backspace, Enter, arrows, Shift+arrows | Verified: hosted key events | Typing verified by UI test. **Not verified:** hardware-keyboard arrows |
| Mouse or touch caret and selection | Verified: hosted mouse events (08) | Tap verified by UI test. **Not verified:** dragging selection handles |
| Bold, Italic, Underline, Undo, Redo | Verified: hosted (02) | Bold, Undo and Redo verified by UI test (01). Italic and Underline use the same code but were not tapped |
| Input method (IME) | Composition, commit and cancel verified by calling `NSTextInputClient` directly (09). **Not verified:** a real Japanese or Chinese input method | **Not verified:** composition was never run |
| Ribbon, menus, command bar | Verified: hosted, menus checked against the registry | Verified: iPhone command bar, iPad ribbon (ipad/01) |
| Shortcuts from `nl_command_list` | Verified: hosted, including ⌘B, ⌘Z and ⌘S | **Not verified:** no hardware-keyboard test |
| Fidelity banner and Details | Verified: hosted (05, 06) | Verified: UI test on iPhone and iPad (04, 05) |
| Warning before a save that loses content | **Test double only** (`test-double/07`); Cancel leaves the file untouched. The real core never reported a loss | **Test double only** (`ipad/test-double/15`): Cancel keeps the edits, Save Anyway saves |
| Accessibility | Role, value, selection and labels verified through the API in process; focus ring contrast by kit test. **Not verified:** VoiceOver itself | Labels and value verified through XCUITest. **Not verified:** VoiceOver itself |
| Light, dark, contrast, text size | Light and dark verified (10, 11). High-contrast page drawing verified through a test override (12, 13). **Not verified:** the real Increase Contrast switch, text scaling | Dark, Increase Contrast and accessibility text size verified by screenshot using the simulator's settings (10 to 13) |
| Errors | Verified: a corrupt file shows the engine's message and the app keeps running. **Not verified:** a real trap | Verified: corrupt file (08). **Not verified:** a real trap |
| Release build | Builds for arm64, macOS 15.0. The tests ran on Debug | Device build compiles unsigned for arm64, iOS 17.4. **Never run on a device** |

Results: kit 21 of 21, hosted macOS 15 of 15, iPhone UI tests 6 of 6, iPad UI tests 4 of 4. The kit corpus test opened, edited, saved and
reopened 12 of the core's DOCX files with the same text, and 5 bad files were rejected with typed errors.

## Input methods

Text goes through `NSTextInputClient` and `UITextInput`. Composition is shown over the page with an underline and only
reaches the document when committed. It is an overlay, so the text after the caret does not move until then.

## Provenance

`PROVENANCE.md` records the source, licence and hash of every bundled image and font; `scripts/check-provenance.sh`
checks it.

## Known gaps

- **Long documents are slow to type in.** Keystroke to paint takes about 1 ms for 7 lines, but 130 to 180 ms for 3,300
  lines, against a budget of 16 ms (Debug build; Release not measured). Bridge v1 lays out and sends the whole document
  after every keystroke.
- **The banner appears on almost every ordinary DOCX**, because the core lists `w:sectPr` as unsupported.
- **Engine errors are not written for users**, for example "damaged ZIP package: Error.Malformed".
- Each typed character is one undo step.
- After an engine trap the open document is lost; there is no recovery.
- On iPad, File appears twice: in the title bar and as a ribbon tab.
- No text shaping or right-to-left layout. No zoom on iOS. No Insert menu on macOS, and View has only system items.
- macOS does not autosave, so a file is never rewritten without the content-loss warning.
