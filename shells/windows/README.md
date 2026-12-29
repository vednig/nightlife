# NightWord Windows G1 shell

## Build and run

On Windows 10/11 with .NET 8, Windows App SDK 1.6+, and MSIX tooling:

```powershell
dotnet test shells/windows/Nightlife.Interop.Tests/Nightlife.Interop.Tests.csproj
dotnet build shells/windows/NightWord/NightWord.csproj -c Release -p:Platform=x64
dotnet build shells/windows/NightWord/NightWord.csproj -c Release -p:Platform=ARM64
```

The packaged app expects the real `nightlife_core` DLL beside the application. `nightlife_FAKE_TESTONLY.c` is a deliberately tiny fake used only to exercise ABI wrapper calls in the macOS test target. It is never copied or linked into NightWord. Its format bytes are plain test bytes, not DOCX. Do not use it as product evidence.

## Evidence (2026-12-29)

| G1 behaviour | Evidence on this host | Status / core used |
|---|---|---|
| .NET 8 interop class library compiles | `dotnet build shells/windows/Nightlife.Interop/Nightlife.Interop.csproj` | Verified on macOS arm64; fake dylib is not required to compile |
| Open/edit/save/reopen wrapper round trip | `dotnet test shells/windows/Nightlife.Interop.Tests/Nightlife.Interop.Tests.csproj` | Fake dylib only; its payload is not a DOCX |
| Invalid UTF-8, invalid handle status, transaction-state status | Same test command | Fake dylib; bridge status mapping verified, not core implementation |
| Real-core table preservation, macro fidelity, corrupt/encrypted statuses | `dotnet test shells/windows/Nightlife.Interop.RealCore.Tests/Nightlife.Interop.RealCore.Tests.csproj -p:NightlifeCoreDylib=/tmp/libnightlife_core.dylib -p:CorpusDir=/Users/ved/.t3/worktrees/nightlife/t3-d3da2ee6-a0018fc4d3cbb472/tests/corpus/docx` | Verified on macOS arm64 against the real staticlib linked as a dylib; 4 tests passed |
| WinUI build/runtime/MSIX | `dotnet build shells/windows/NightWord/NightWord.csproj --verbosity minimal` | **Written, not compiled or run — needs Windows.** Host stops at NETSDK1100 before XAML compilation |
| Canvas caret, click hit testing from run advances, Shift+arrow selection, delete/backspace/Enter transactions | `MainWindow.xaml.cs` | **Written, not compiled or run — needs Windows.** G1 selection/editing is paragraph-local; cross-paragraph selection editing is not implemented |
| TSF `CoreTextEditContext` text/selection/format requests and composition completion | `MainWindow.xaml.cs` | **Written, not compiled or run — needs Windows.** Composition visuals are not separately rendered |
| Custom TextPattern + ValuePattern automation peer | `DocumentAccessibilitySurface`, `DocumentAutomationPeer`, `DocumentTextRange` | **Written, not compiled or run — needs Windows.** Range bounds/point hit-testing remain basic |
| `KeyboardAccelerator` bindings from `nl_command_list` | `InstallRegistryAccelerators` | **Written, not compiled or run — needs Windows.** Only recognized command IDs are currently dispatched |
| New/Open/Save/Save As/Info backstage and close-time unsaved prompt | `ShowBackstageAsync`, `OnAppWindowClosing` | **Written, not compiled or run — needs Windows** |
| Windows x64/ARM64 CI and Blood DLL | `.github/workflows/windows-winui.yml` | Unverified here; workflow now runs `blood build core --emit cdylib --target windows-x64`; Windows Blood is experimental upstream |

WinUI cannot be built or run on this macOS host. The host build fails before XAML compilation (`NETSDK1100`, Windows targeting not enabled on macOS). No Windows-targeting override was applied; the XAML compiler / Windows App SDK behavior is therefore not evidenced here.

Exact WinUI command output:

```text
$ dotnet build shells/windows/NightWord/NightWord.csproj --verbosity minimal
  Determining projects to restore...
/usr/local/share/dotnet/sdk/10.0.100-rc.2.25502-107/Sdks/Microsoft.NET.Sdk/targets/Microsoft.NET.Sdk.FrameworkReferenceResolution.targets(120,5): error NETSDK1100: To build a project targeting Windows on this operating system, set the EnableWindowsTargeting property to true. [shells/windows/NightWord/NightWord.csproj]

Build FAILED.
    0 Warning(s)
    1 Error(s)
```

Real-core test result (the real staticlib was linked to `/tmp/libnightlife_core.dylib`; no fake was used):

```text
Test run for .../Nightlife.Interop.RealCore.Tests.dll (.NETCoreApp,Version=v8.0)
VSTest version 18.0.0-preview-25502-107 (arm64)
Starting test execution, please wait...
A total of 1 test files matched the specified pattern.
Passed!  - Failed:     0, Passed:     4, Skipped:     0, Total:     4, Duration: 268 ms - Nightlife.Interop.RealCore.Tests.dll (net8.0)
```

## Known gaps

Round-1 remediation status in this worktree: WIN-02 is partially addressed in the interop model (registry envelope and object shortcuts), WIN-03 remains paragraph-local and is not safe for cross-paragraph selection, WIN-04/05/06/07/09/10/11 and WIN-12/13/15/16/18/19/20/21/22 remain open or only partially addressed. The requested `NightWord.TypeCheck` project has not been added, so no C# reference-assembly compile result is available. Interop tests pass, but the Windows source still needs a Windows build before any UI blocker can be closed.

- All newly added WinUI input, automation, accelerator, backstage, and close-prompt source remains uncompiled and unrun because this host cannot build WinUI. Review it on Windows before treating any row as verified.
- Canvas drawing consumes bridge display-list coordinates and asks for Carlito, but the font is absent because this worktree has no `core/fonts` source. DirectWrite/Win2D rendering has not been validated.
- Win2D typography disables DirectWrite `kern`, `liga`, and `clig` features to match core advance widths; visual width matching is unverified until the Windows build is available.
- The TSF `CoreTextEditContext` scaffold does not yet commit text into transactions or implement composition/selection callbacks. Inline composition rendering is minimal / absent.
- No custom AutomationPeer with TextPattern/ValuePattern, interaction-level keyboard coverage, focus-ring/contrast audit, or text scaling evidence exists.
- Atomic save uses a temporary StorageFile followed by `MoveAndReplaceAsync`; Windows behavior is unverified.
- The core clears dirty state when `nl_doc_save_docx` succeeds, before the StorageFile write. A failed write currently has no ABI operation to restore the core dirty baseline; the shell does not yet provide a separate failed-write dirty indicator.
- The icon and manifest are authored, but no MSIX package has been built or signed.
- Upstream Windows Blood support is experimental. The CI job pins v0.0.26 and uses its upstream installer, which checks archive SHA-256. CI has not run on this branch.

`reports/g1/windows/` has no screenshots because no Windows runtime is available.
