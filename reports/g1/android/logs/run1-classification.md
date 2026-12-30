# The 13 failures of the first phone run

**Result: none of the 13 can be tied to the system dialog by time. All 13 are consistent with it, and nothing seen
points to the app.** Head `8445422`, core `727bce5`, `Medium_Phone_API_36.0`, 2026-12-30, host clock (UTC+5:30).

## What was recorded

| Time | Observation |
|---|---|
| 14:46:31 | Emulator started |
| 14:49:14 | Run 1 started (`instr-phone-run1.log`) |
| 14:56:05 | Run 1 ended: 44 passed, 13 failed, 6 skipped |
| 14:56:15 | `dumpsys window`: the focused window is `Application Not Responding: system`; two processes are marked `mNotResponding=true` |
| 14:56:17 | `phone-run1-system-anr.png` |
| after | With that dialog dismissed, `Application Not Responding: com.android.systemui` had the focus; with both dismissed, the launcher |
| 14:58:01 to 15:01:11 | Run 2, same APKs: 57 passed, 0 failed, 6 skipped (`instr-phone.log`) |

**Not recorded:** when either dialog appeared. The instrumentation log has no per-test times, no logcat of run 1 was
saved (a look at its last 3000 lines at 14:56:15 showed no `ANR in` line), and the emulator was not kept. The
screenshot is from after the run.

## The pattern

`EditorUiTest` has 16 tests in this code. The 3 that passed send no hardware key or touch through the system
(`documentIsExposedAsAnEditableTextNode`, `imeContractOperations`, `unsavedEditsSurviveRecreation`). The 13 that
failed all stopped at the first step that needed an injected key to arrive, which is what a window without input focus
would do. `BridgeTest` has no window and all its tests that ran passed.

| Test | Injected key that had no effect | How it failed | Class |
|---|---|---|---|
| `aLongDocumentFollowsTheCaretFromEndToEnd` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `reflowAndPageViewsAreOneTapApart` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `editThatCostsContentWarnsBeforeSaving` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `aSaveThatFailsPartWayLeavesTheFileAsItWasAndTheDocumentUnsaved` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `pinchingZoomsAndSoDoTheZoomCommands` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `theCaretStaysInViewAlongALineWiderThanTheWindow` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `unsupportedContentShowsTheBannerAndReport` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `openTypeBoldSaveReopen` | Ctrl+O | file not opened, 20 s | Cannot tell |
| `failedOpenKeepsTheCurrentDocument` | Ctrl+O | no unsaved-changes prompt to click | Cannot tell |
| `saveAsWritesANewFile` | F12 | file not written, 20 s | Cannot tell |
| `dirtyDocumentPromptsBeforeBeingReplaced` | Ctrl+N | no prompt | Cannot tell |
| `hardwareKeyboardTypesWithoutTouchingThePageFirst` | H, I | no text | Cannot tell |
| `keyboardShortcutsUndoRedoAndClipboard` | Ctrl+A, I, U | format 0, expected 6 | Cannot tell |

"Cannot tell" means: consistent with the dialog holding the focus, not proven. `aLongDocumentFollowsTheCaret…` has an
older intermittent failure at Ctrl+End; this was not it, since it stopped earlier, at opening the file.

The dialogs named system processes, not NightWord. No NightWord "not responding" dialog was seen.
