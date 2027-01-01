# Nightlife — orchestration context (read this first)

Every builder and critic subagent reads this file before starting. It records verified
facts about the toolchain and host, the roles, and the rules of command. Product
requirements live in `docs/SPEC.md`.

## Roles

- **Orchestrator** — assigns work, merges, never waives a blocker, never reports without evidence.
- **Builders** — write code in their own module only (§7 of SPEC). Every change carries a test.
- **Critics** — independent, read-only, adversarial. They may run builds/tests; they must not edit
  product files. They write only `reports/round-<n>/<critic>.json`. Schema: `critics/schema/verdict.schema.json`.
- **Gatekeeper** — aggregates verdicts. Any `blocker` = FAIL.

## Verified toolchain facts (2026-12-29, orchestrator measured)

| Item | Fact | Evidence |
|---|---|---|
| Blood | v0.0.26 (pre-alpha, no back-compat before 1.0), installed at `~/.local/blood/blood` | `blood --version` → `blood 0.0.26 (#26b18274)` |
| Blood C exports | `@export("sym") pub fn ...`; manifest needs `ffi: Ffi { symbols: ["nl_*"] }`; `--emit-header` writes C header | spike: C → Blood call returned `abi=1 n=5 trap=0` |
| Blood traps | exports return zero sentinel on trap; caller checks `blood_last_trap_code()` / `blood_last_trap_msg()` on the same thread. No unwinding crosses FFI. | generated header |
| Blood state across calls | no mutable globals; store state in `std.hot` boxes behind opaque `u64` handles (`try_box_new`, `try_with_box_mut`, `try_box_drop`) | `blood guide ffi` |
| Blood docs | `blood guide ffi|effects|testing|std|packages`, `blood map --sig 'std.*'`, skill: https://github.com/anomalyco/blood/blob/master/skills/blood/SKILL.md | |

### Blood target matrix (from upstream `docs/targets.md`)

| Target | Emits | Status | Built here? |
|---|---|---|---|
| macos-arm64 | exe, cdylib, staticlib | CI-tested, floor macOS 15.0 | yes (staticlib, linked + ran) |
| macos-x64 | exe, cdylib (no staticlib) | cross-compile only, no CI | yes (Mach-O x86_64 dylib; not run — no Intel Mac) |
| ios-arm64 / ios-sim-arm64 | staticlib only | cross-compile, floor iOS 17.4 | ios-sim-arm64: yes |
| android-arm64 | exe, cdylib (no staticlib) | cross-compile, NDK API 28+ | yes (ELF aarch64 .so) |
| windows-x64 | exe, cdylib | experimental | **fails**: lld-link can't find `ucrt.lib`/`vcruntime.lib` (MSVC CRT). Fix needs `xwin` (accepts Microsoft SDK license — user decision) or a Windows runner |
| windows-arm64 | exe, cdylib | experimental, ABI checks only | **fails**: same CRT issue |
| linux-x64 / linux-arm64 | exe, cdylib, staticlib | CI / QEMU-smoked | linux-x64 staticlib: yes (`BLOOD_CPU=generic`, `BLOOD_LLVM_BIN=/opt/homebrew/opt/llvm/bin`). cdylib needs a glibc sysroot (not present) |

**Not supported by Blood at all:** Android armeabi-v7a / x86 / x86_64, iOS-simulator x86_64,
32-bit Windows, macOS < 15, iOS < 17.4, Android < API 28. See `docs/decisions/DR-0001`.

## Build env for Blood

```sh
export PATH="$HOME/.local/blood:/opt/homebrew/opt/lld/bin:/opt/homebrew/opt/llvm/bin:$PATH"
export BLOOD_LLVM_BIN=/opt/homebrew/opt/llvm/bin
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer   # iOS targets
export ANDROID_NDK_HOME=$HOME/Library/Android/sdk/ndk/29.0.13846066 # android-arm64
```

Homebrew: gtk4 4.24.2, libadwaita 1.10.0, gradle 9.9.4, llvm, lld installed.

## Host facts

- macOS 15.8.3 arm64. Xcode at `/Applications/Xcode.app` (export `DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer`; xcode-select points at CLT).
- Android SDK `~/Library/Android/sdk`, NDK 27.1 and 29.0, AVDs `Medium_Phone_API_36.0`, `Pixel_Tablet`. Java 21.
- .NET 8/9/10 SDKs (but WinUI 3 / XAML compiler needs Windows — cannot build here).
- No Linux machine, no Docker. GTK4 shell can only be compiled/run on macOS via Homebrew GTK4 here — that is **not** Linux verification.
- No Windows machine. WinUI 3 shell can be written and the Blood DLL cross-compiled, but **cannot be built or run here**.

## Rules (non-negotiable)

1. One truth: no document rule in a shell. Shells call the bridge.
2. Bridge = one versioned C ABI (`bridge/include/nightlife.h`). No C++/Swift/Kotlin types across it.
3. Mutations are transactions (begin/commit/abort). Status codes + message handles; no unwinding.
4. No silent content loss: unknown DOCX parts/elements are preserved verbatim or listed in a fidelity report.
5. Macros are never executed.
6. No Microsoft assets, names (Office/Word/Excel/PowerPoint/365), logos, or traced icons. Fluent System Icons (MIT) allowed with provenance.
7. Never present a stub as a feature. If something cannot be done, say so with evidence.
8. Critics: every finding cites a file:line, test name, command output, or screenshot path. "Looks fine" is not a finding.
