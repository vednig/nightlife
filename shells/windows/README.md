# NightWord for Windows

WinUI 3 shell over the shared document core. **It has never been run**: it was written on macOS, where WinUI apps cannot be
built. Its C# compiles against the Windows reference assemblies, and everything that does not need WinUI is tested, also
against the real core.

| Folder | What it is | Tested here |
|---|---|---|
| `Nightlife.Interop` | P/Invoke over `nightlife.h`, checked calls, JSON records | yes |
| `NightWord.Editing` | caret, selection, editing, page geometry, saving, recovery, UI Automation text; no WinUI | yes |
| `NightWord` | the WinUI app: window, page drawing, input, automation peer | compiled only |
| `NightWord.TypeCheck` | compiles `NightWord`'s C# on any host; `XamlStubs.cs` stands in for the XAML compiler | |
| `NightWord.XamlLint` | checks the XAML against WinUI's metadata, the stubs, and the colour contrast; reports what it does not know. `--self-test` plants 65 mistakes and 8 valid cases | |
| `testsupport` | a test double of the core, never packaged | |

## Checks on any host

```sh
cd shells/windows
dotnet test Nightlife.Interop.Tests                       # managed code against the test double; needs cc
dotnet build NightWord.TypeCheck && dotnet run --project NightWord.XamlLint -- --self-test
dotnet test Nightlife.Interop.RealCore.Tests -p:NightlifeCore=<core library> [-p:NightlifeHeader=<nightlife.h>]
```

Relative paths are relative to the repository root. The header is `bridge/include/nightlife.h` unless given; the tests that
compare with it are skipped when it is missing. The documents come from `tests/corpus`, copied from core `38d9d61`. To make the core library on a Mac, run in `core/`:
`blood build . --release --target macos-arm64 --emit cdylib -o <path>/libnightlife_core.dylib`, or link the shipped archive:
`cc -dynamiclib -Wl,-all_load bridge/out/macos-arm64/libnightlife_core.a -o <path>/libnightlife_core.dylib`.

## Building the app (Windows only)

The core must be contract **v1.5 or later: commit `38d9d61` or a later one**. The app asks for 1.5, and an older core refuses to
start with `NL_E_VERSION`. **Do not use a build of `eae0a29` to `a6a1865`**: they behave in part like 1.5
but say 1.4 (nor one between `652d4a5` and `986fe57`, which says 1.3). Check that
`bridge/include/nightlife.h` says `NL_ABI_MINOR 5` or more, and always build the DLL from the sources beside that header.

```powershell
cd core
blood build . --release --target windows-x64 --emit cdylib -o ../bridge/out/windows-x64/nightlife_core.dll
cd ..
dotnet build shells/windows/NightWord/NightWord.csproj -c Release -p:Platform=x64      # or ARM64 with windows-arm64
python shells/windows/check_msix.py x64 <the .msix>
```

**Linking the core.** Blood links it with `kernel32`, `synchronization`, `bcrypt`, `ws2_32`, `ucrt`, `vcruntime` and `msvcrt`
from the Windows SDK and the MSVC build tools; nothing has to be added. `memcpy`, which the core imports, comes from
`VCRUNTIME140.dll`, together with `memmove`, `memset`, `memcmp` and `setjmp`. That DLL is not part of Windows, so the manifest
depends on the framework package
[`Microsoft.VCLibs.140.00.UWPDesktop`](https://learn.microsoft.com/troubleshoot/developer/visualstudio/cpp/libraries/c-runtime-packages-desktop-bridge).
The Store installs it by itself; for sideloading it has to be there first. `check_msix.py` reads the core's import table and
fails when it needs a DLL that nothing provides.

The build stops when the core for the platform is missing. The MSIX is unsigned. The workflow
`.github/workflows/windows-winui.yml` does all of this for x64 and ARM64; it needs the integration branch, which has
`core/` and `tests/corpus/`.

## Decisions

**The page follows the theme.** White sheet with dark ink in light, dark sheet with light ink in dark, the system's window
and highlight colours in contrast themes. Ink, caret, selection, placeholders and focus ring all come from `App.xaml` and are
repainted when the theme changes. The lint enforces 4.5:1 for text and 3:1 for caret, outlines and focus ring.
Documents do not carry text colours yet; when they do, dark pages need a rule for them.

**Text input goes through a real `TextBox`** that sits invisibly at the caret. `CoreTextServicesManager` is supported in
desktop apps [only on Insider builds](https://learn.microsoft.com/windows/apps/desktop/modernize/winrt-api-desktop-app-support).
A TextBox brings IMEs, dead keys, the emoji panel and the touch keyboard on every supported Windows version. What it costs:
an IME sees only the text being composed, so reconversion of existing text is not possible, and the composition is shown
over the page: text after the caret does not move aside until it is committed.

**Boundaries come from the core.** Backspace, Delete, arrows and word movement call `nl_doc_boundary`. Ctrl+Left and Ctrl+Right
both stop at word starts (`NL_BOUNDARY_WORD_START`), as usual on Windows; stopping at word ends (`NL_BOUNDARY_WORD_END`) is the
Mac's way, so that constant is declared and tested but no key uses it. Ctrl+Backspace, Ctrl+Delete and a screen reader's words
go by the same stops. A double-click selects the word without the space after it, so it still uses `NL_BOUNDARY_WORD`. A selection is deleted
with one `nl_txn_delete_text`, also across paragraphs.

**After a trap** the shell calls nothing but `nl_ctx_free`, starts a new context and reopens the last recovery point, which
is taken at most three seconds after an edit. Only those seconds are lost. The points are kept in memory: they do not
survive a crash of the whole app.

**Accents.** Carlito has composed letters but lacks 35 common combining marks, U+0301 among them. A letter with such marks is
composed (NFC) for drawing only, and drawn as its own piece at the x the core gives it, so nothing after it shifts. The
document's text and all offsets stay as typed.

**Error texts** come from the core for damaged, unsupported and internal errors, otherwise from the shared table of
`nightlife.h` (`NlStatus.Text`). Only a trap makes the shell restart the core; after any other error the document stays open.
An edit the core refuses, in one of its steps or at the commit, is undone as a whole: text, selection, undo steps and pending
format stay as they were, the page is drawn again and the core's sentence is shown. After a refused commit the transaction is
already closed, so the shell does not abort it; after a refused step it is still open, and the shell does.

**Locked text.** Text in a content control that is locked or bound to data is shown and cannot be changed. The core refuses every
edit that touches it, and the user reads its sentence; the banner says beforehand that the document has such text. It is not
drawn differently, because the display list does not say which text it is. A paragraph the core cannot edit at all comes as a
block and is drawn as a box with the core's label, like a table.

**Edits that cost content.** Some edits give up something the file had, such as the record of a tracked format when two paragraphs
are joined. The core's report says so only after the edit, so the shell reads it again before every save, when the File view opens,
and with each recovery point, at most three seconds after an edit; not for every key, because on 150,000 paragraphs it takes 0.2 s.
The banner then names the loss, and before anything is written a dialog lists it and offers to save anyway, to save a copy or to
cancel. A loss the user agreed to is not asked about again; another one is. The report only counts losses by kind, and the counts
never go down except by an undo, so any undo or redo, and a recovery, ends the agreement. `DocumentHost.SaveAsync` refuses to
write a loss nobody agreed to, so no path in the window can skip the question. After a trap the core takes the recovered document
for the original, so the shell carries the loss over itself.

**Pending format.** Ctrl+B, Ctrl+I and Ctrl+U without a selection send nothing to the core. The editor holds the format, the ribbon
shows it, and the next text that is typed or pasted gets it in the same transaction, so both are one undo step. It lasts through
Enter and a refused edit, and ends when the caret moves or something is deleted or undone.

**Long documents.** The core refuses a layout over 64 MiB, so the shell never asks for the whole one: only for the surroundings of the viewport (PERF-001), and for lines elsewhere a page or so at a time, found by bisection. That
includes the caret when it is scrolled away, formats of a long selection, and a screen reader's lines and pages.
Time from key to paint has not been measured in this shell.

**Macros** are kept but never run. A document that has them can only be saved as `.docm`.

## Evidence (2026-12-30, macOS arm64, .NET SDK 10.0.100-rc.2)

| Behaviour | Evidence | Status |
|---|---|---|
| Bridge calls, statuses, buffers, traps, threads | `InteropTests`, `RealCoreTests` | tested, fake core and real core 1.5 (`38d9d61`) |
| P/Invoke declarations, constants, status texts | `RealCoreTests.DeclarationsAndConstantsAreThoseOfTheHeader`, `StatusTextsAreThoseOfTheHeader` | same as `nightlife.h` 1.5 |
| Selection, typing, undo, word and line movement, formatting | `EditorTests` | tested, fake core and real core |
| Refused edits; documents too long for one layout | `RefusedEditsChangeNothing`, `ARefusedCommitChangesNothingAndIsNotAborted`, `NothingTheUserDoesNeedsTheWholeLayout`, `RealCoreTests` with a 3.4 MB paragraph, with 150,000 paragraphs and with `refused-commit.docx` | tested, fake core and real core; the error dialog not |
| Locked text, paragraphs as boxes | `RealCoreTests` with `22-content-controls.docx` and `26-crowded-end.docx` | tested, real core; the boxes' places and labels are tested, the drawn boxes not |
| Warning before a save that loses content | `RealCoreTests.EditThatCostsContentWarnsBeforeSaving`, `ALossIsAskedAboutOnceAndNotForgottenByARecovery`, `AnotherLossOfTheSameKindIsAskedAboutAfterAnUndoOrARecovery`, `EditsNeverLowerTheCountOfLosses`, with `25-tracked-ends.docx` | tested, real core, up to the text of the question; the dialog and the banner only compiled |
| Pending format | `EditorTests.APendingFormatGoesInWithTheNextText`, `AnEmptyLineShowsTheFormatThatTypingContinues` | tested, fake core and real core |
| Range layout | `EditorTests.AWindowedLayoutChangesNothingButTheCost`, `InteropTests.TypingInALongDocumentNeverLaysOutAllOfIt` | first test on the real core too; the second needs the fake's counters |
| Pieces and positions of accented text | `EditorTests.MarksAreComposedForDrawingAndNothingAfterThemMoves` | tested; the drawn glyphs not |
| Atomic save, failed save, `.docm` rule, recovery | `EditorTests`, `InteropTests` | tested; `File.Replace` on NTFS not |
| UI Automation text ranges and movement | `EditorTests` | logic tested; no UIA client has seen it |
| WinUI C# (window, drawing, input, automation peer) | `NightWord.TypeCheck`: 0 errors | compiles against Windows reference assemblies; not run — needs Windows |
| XAML | `NightWord.XamlLint`: 0 errors | linted; not compiled, not run — needs Windows |
| Contrast in light and dark | `NightWord.XamlLint` | computed from the palette; no screenshots |
| Core DLLs for Windows | `blood build --target windows-x64` / `windows-arm64` | compile here, but linking needs the Windows SDK; no usable DLL exists yet. Linked against stand-in import libraries, both have only the imports listed above |
| MSIX | `check_msix.py`, tried on made-up packages with those two DLLs | none built — needs Windows |
| CI workflow | – | never run |

## Known gaps

- Nothing on screen has been seen: layout of the ribbon, Mica, IME candidate window position, touch keyboard, caret, drawing.
- Whether the screen rectangles given to UI Automation are right at scales other than 100 % needs a check with Inspect.
- `FindAttribute` for UI Automation always reports "not found".
- Copy and paste are plain text. Undo and Redo buttons are always enabled, because the bridge does not say whether there is a step.
- The ribbon has one tab, Home, with the commands the core has. There is no zoom control; the page follows the system's text size.
- Exotic scripts: the core does no shaping or right-to-left text yet (documented in `docs/BRIDGE.md`).
