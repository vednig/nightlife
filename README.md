# Nightlife

**An original, open-source office suite with one shared core and a native app on every platform.**

Nightlife has three apps:

| App | For | Status |
|---|---|---|
| **NightWord** | Documents (DOCX) | First vertical slice in progress (gate G1) |
| **NightGrid** | Spreadsheets (XLSX) | Not started |
| **NightDeck** | Presentations (PPTX) | Not started |

All document logic lives in one core written in [Blood](https://github.com/anomalyco/blood) (v0.0.26), behind a single
versioned C interface. Each platform gets a real native app on top of it:

| Platform | App technology | Rendering |
|---|---|---|
| Windows | WinUI 3 (Windows App SDK), MSIX | Direct2D / DirectWrite |
| macOS | Swift, SwiftUI + AppKit | Core Text / Core Graphics |
| iOS / iPadOS | Swift, sharing packages with macOS | Core Text / Core Graphics |
| Linux | GTK 4 + Libadwaita | Cairo / Pango |
| Android | Kotlin, Compose | Android Canvas and text |

There is no Skia, no web view and no cross-platform UI toolkit. Shells contain UI and OS integration only; they never
duplicate document logic.

> [!IMPORTANT]
> **Nightlife is pre-alpha. There is no release, no installer, and it should not be used on documents you care about.**
> Nothing has passed the project's first acceptance gate yet (see [Project status](#project-status)).

---

## Contents

- [Principles](#principles)
- [Project status](#project-status)
- [What works today](#what-works-today)
- [Pending features and known gaps](#pending-features-and-known-gaps)
- [Testing and verification](#testing-and-verification)
- [Repository layout](#repository-layout)
- [Building from source](#building-from-source)
- [Supported platforms](#supported-platforms)
- [The bridge (C ABI)](#the-bridge-c-abi)
- [Roadmap](#roadmap)
- [Contributing](#contributing)
- [Security](#security)
- [Intellectual property and trademarks](#intellectual-property-and-trademarks)
- [License](#license)

---

## Principles

1. **Never lose content silently.** Anything the core can't edit is kept byte-for-byte on save, or it's named in a
   fidelity report and the user is warned before saving.
2. **Macros are never executed.** Files with macros are kept as they are or refused with an explicit message.
3. **Deterministic output.** The same document laid out at the same width produces the same result on all five
   platforms.
4. **Native on every platform.** Each app follows its platform's interface guidelines, accessibility APIs and
   keyboard conventions.
5. **Accessible by default.** The target is WCAG 2.2 AA plus each platform's screen reader and input methods.
6. **Offline-first, private by default.** Telemetry is off by default, and there are no secrets in logs or crash dumps.
7. **Original design.** No copied or traced icons, logos or trade dress. Every asset has recorded provenance.
8. **Honest status.** Nothing is called done without evidence: a test name, a screenshot, a file and line, or a
   measured number.

---

## Project status

_Last updated: 2027-01-01._

### Gates

Work is organised in gates. Each gate ends with a set of independent, read-only reviewers called **critics** and a final
**release gatekeeper**. Critics return schema-checked JSON verdicts (`PASS`, `FAIL` or `CANNOT_RUN`) with evidence.
A gate can't pass while any blocker is open. One critic can't waive another's blocker. A required platform that can't
be tested counts as a failure, not a pass ([DR-0002](docs/decisions/DR-0002-verification-limits-g1.md)).

| Gate | Scope | Status |
|---|---|---|
| **G0** | Specification, parity baseline, P0 parity matrix, critic roster, critic calibration | **Done** |
| **G1** | NightWord: open a DOCX file, edit text, bold/italic/underline, undo/redo, save, fidelity report, on all five platforms | **In progress, not passed** |
| G2+ | Rest of the NightWord P0 matrix, then NightGrid and NightDeck | Not started |

**Parity index: 0%.** No row of the [P0 parity matrix](docs/parity-matrix.md) has `PASS` yet. A row passes only
when its owning critic records evidence for it on every platform.

### Latest critic verdicts for G1

Each line is the most recent recorded verdict from that critic. Score is out of 100. Builders have fixed many findings
since some of these rounds, but **a fix counts only once the critic re-checks it**.

| Critic | Verdict | Score | Round | Report | Notes |
|---|---|---|---|---|---|
| core-model | **PASS** | 96 | 2 | [report](reports/round-2/core-model.json) | Editing model, transactions, undo/redo |
| performance | **PASS** | 92 | 2 | [report](reports/round-2/performance.json) | Measured on battery; re-timing on mains power is pending |
| platform-apple | **PASS** | 91 | 2 | [report](reports/round-2/platform-apple.json) | macOS and iOS/iPadOS, simulator only |
| platform-android | **PASS** | 97 | 3 (targeted) | [report](reports/round-3/platform-android-targeted.json) | Emulator only ([DR-0008](docs/decisions/DR-0008-android-g1-round-limit.md)) |
| security-ip (core) | **PASS** | 86 | 3 (targeted) | [report](reports/round-3/security-ip-core-targeted-2.json) | Remaining minors fixed in the core since; not yet re-checked |
| format-fidelity | **FAIL** | 82 | 3 (targeted) | [report](reports/round-3/format-fidelity-targeted.json) | Major FF-019: an accepted edit could leave a file that couldn't be saved. Fixed in the core at `eeb6f84`; awaiting re-check ([DR-0009](docs/decisions/DR-0009-format-fidelity-g1-round-limit.md)) |
| bridge-abi | **FAIL** | 90 | 2 | [report](reports/round-2/bridge-abi.json) | The core can't yet be built or run for Windows or Linux on the current build host |
| layout-rendering | **CANNOT_RUN** | 84 | 2 | [report](reports/round-2/layout-rendering.json) | LR-001..009 resolved. Cross-platform determinism (LR-010) needs Windows and Linux runtimes |
| platform-linux | **FAIL** | 84 | 3 | [report](reports/round-3/platform-linux.json) | Tested only with GTK on macOS, which doesn't count as Linux evidence |
| security-ip (Linux) | **FAIL** | 65 | 3 | [report](reports/round-3/security-ip-SEC-07-linux.json) | SEC-10 closes once the shell is built against the integrated core |
| platform-windows | **FAIL** | 48 | 2 | [report](reports/round-2/platform-windows.json) | The WinUI app has never been built or run: that needs Windows |
| keyboard-input | not run | — | — | — | Calibrated; waiting for integration |
| contrast-visibility | not run | — | — | — | Calibrated; waiting for integration |
| test-corpus | not run | — | — | — | Calibration provisional |
| critic-qa | not run | — | — | — | Reviews the other critics' verdicts |
| release-gatekeeper | not run | — | — | — | Runs last |

Earlier rounds are in [`reports/round-1`](reports/round-1), [`round-2`](reports/round-2) and
[`round-3`](reports/round-3). Calibration results are in [`reports/calibration/SUMMARY.md`](reports/calibration/SUMMARY.md).

### What's blocking G1

1. **Windows and Linux have never been run.** All development so far has happened on one Apple-silicon Mac. WinUI apps
   can't be built there, and a GTK run on macOS isn't Linux evidence. The two missing pieces are the Windows C runtime
   import libraries, needed to link the core as a DLL, and a glibc sysroot for the Linux `.so`. CI workflows are written
   (`linux-gtk.yml` and `windows-winui.yml`) but have not run yet.
2. **Format fidelity:** the FF-019 fix needs its re-check.
3. **Integration:** the core and the five shells live on separate branches (see below). They haven't been merged into
   one tree yet.
4. **Physical devices and assistive technology:** nothing has been tested on a real iPhone, iPad or Android device, or
   with VoiceOver, TalkBack, Narrator or Orca.

### Branches

| Branch | Contents | Published |
|---|---|---|
| `main` | Project status and documentation, merged from `g0-g1` | yes |
| `g0-g1` | Working branch for G0/G1 docs: specification, decision records, critic charters, calibration fixtures, critic reports, bridge contract | yes |
| [`t3/docx-core-bridge-slice`](https://github.com/vednig/nightlife/tree/t3/docx-core-bridge-slice) | Blood core, bridge build scripts, DOCX test corpus | yes |
| [`t3/build-nightword-winui-shell`](https://github.com/vednig/nightlife/tree/t3/build-nightword-winui-shell) | Windows shell | yes |
| [`t3/build-apple-nightword-shell`](https://github.com/vednig/nightlife/tree/t3/build-apple-nightword-shell) | macOS and iOS shell | yes |
| [`t3/build-linux-gtk-shell`](https://github.com/vednig/nightlife/tree/t3/build-linux-gtk-shell) | Linux shell | yes |
| [`t3/build-android-nightword-shell`](https://github.com/vednig/nightlife/tree/t3/build-android-nightword-shell) | Android shell | yes |

The code branches will be merged into one integration branch, core first, once each has no open
blocker or major finding.

---

## What works today

Everything below is **builder-verified**: the builder's own tests passed and the logs and screenshots were checked.
It is not critic-verified and not release quality. The core is at bridge contract **v1.5** on every shell.

### Core (Blood)

- Opens DOCX (transitional), including packages with unusual namespaces, prefixes and content types.
- Refuses unsafe or unreadable files with a clear status code: corrupt, truncated, encrypted, legacy `.doc`,
  not-a-zip, oversized start tags, or US-ASCII parts containing non-ASCII bytes.
- Editing: insert and delete text, split and join paragraphs, bold/italic/underline, 100-step undo and redo, all as
  transactions.
- Keeps unsupported content on save: tables, images, footnotes, comments, fields, tracked changes, content controls,
  custom XML and macros (never run). Content it can't keep is listed in the fidelity report with `content_loss: true`.
- Content it can't edit safely is shown as a read-only placeholder block. Examples: locked or data-bound content
  controls, and paragraphs with unusual tracked-change structure.
- A safety net re-reads the saved document and refuses a commit that would produce an unsaveable file, rather than
  writing it.
- Deterministic line layout in integer milli-points, with Carlito advance widths, grapheme and word boundaries
  (UAX #29), and viewport-range layout for long documents.
- Core test suite: 119/119 Blood tests pass. The contract test passes on macOS arm64. 72,000 randomly generated
  documents were saved without failure.
- Performance: edits on a 100,000-paragraph document take 3.7–5.6 ms at p95, measured on battery.

### Shells

| Platform | What has run | Latest builder evidence |
|---|---|---|
| macOS | Native app on the real core: open, edit, format, undo/redo, save, fidelity banner, save-with-loss warning, refused-edit dialog | Kit tests: 46 run, 3 skipped. In-app tests: 23/23 |
| iOS / iPadOS | Same G1 flow on the simulator, with Reflow view on phones ([DR-0006](docs/decisions/DR-0006-phone-reflow-view.md)) and Page view on tablets | UI tests: 20 run, 19 pass, 1 skipped, on iPhone and iPad simulators. In-app tests: 11/11 |
| Android | Same G1 flow on the emulator, with journal-based recovery after process death | Instrumented tests: 71 on a phone emulator. Process-death tests pass |
| Linux | GTK 4 app links the real core; headless acceptance suite | `ctest` 2/2, **on macOS GTK only** |
| Windows | Interop and editing layers tested against the real core; the WinUI app only compiles | 65/65 managed tests reported at `65ef3d5`, run with .NET on macOS |

---

## Pending features and known gaps

### Needed for G1

- [ ] Format-fidelity re-check of FF-019, the safety net and FF-020.
- [ ] Core run on the iOS simulator and Android emulator with the FF-019 fixes.
- [ ] Android tablet full suite, process death and keyboard comparison on contract v1.5.
- [ ] macOS/iOS "Save anyway" flow checked against the real core.
- [ ] Integration branch: core, then the five shells.
- [ ] **Windows:** build the core DLL and the WinUI app, then run the app (CI or a Windows machine).
- [ ] **Linux:** build the core `.so`, then run the GTK app under Wayland and X11 (CI or a Linux machine).
- [ ] Cross-platform layout determinism check (LR-010).
- [ ] Critics still to run: keyboard-input, contrast-visibility, test-corpus, critic-qa, release-gatekeeper.
- [ ] Performance re-timed on mains power.

### Known gaps in the current slice

- **Forms:** typing over the whole contents of a content control places the text beside the control rather than
  inside it (FF-021, minor; forms are outside G1).
- **Bound content controls** are read-only. Writing back to the bound custom-XML store is deferred (NL-FU-002).
- **Read-only runs** aren't yet marked in the layout output (NL-FU-003, deferred past G1).
- **Run merging** on save isn't implemented yet (NL-FU-001). Output is valid but can have more runs than needed.
- **Text shaping, bidi, complex scripts and hyphenation** aren't implemented. Layout uses Carlito advance widths only.
- **IME composition** is minimal on every platform.
- **Clipboard** is plain text only.
- Open and save are synchronous on the UI thread. Asynchronous I/O is planned for G2.
- The Windows ribbon has one tab, Home, with only the commands the core supports.

### Later (G2 and beyond, from the P0 matrix)

NightWord: new documents, recent files, autosave and crash recovery everywhere, rich clipboard, fonts and sizes,
colours, paragraph formatting, lists, styles, find and replace, spelling, tables, pictures, hyperlinks, page setup,
sections, headers and footers, comments, track changes, Strict and Flat OPC, RTF/HTML/ODT, PDF export, printing.
Then **NightGrid** (XLSX, formula engine) and **NightDeck** (PPTX, show mode). The full list with acceptance tests is
in [`docs/parity-matrix.md`](docs/parity-matrix.md).

### Out of scope

These are proposed as permanent exclusions and await the maintainer's approval
([`docs/EXCLUSIONS.md`](docs/EXCLUSIONS.md)):

- running macros;
- ActiveX, COM add-ins, DDE and in-place OLE editing;
- vendor cloud accounts and services, and vendor AI features;
- vendor stock content;
- the web add-in store;
- rights-managed files;
- live external data connections.

Files that use these features still open. Their parts are kept or reported.

---

## Testing and verification

Nightlife uses three layers of checks. See [`docs/TESTING.md`](docs/TESTING.md) for every command.

1. **Builder tests** on each branch:
   - Blood unit tests and the bridge contract test;
   - a hostile-file corpus and randomised round-trip tests for the core;
   - XCTest and XCUITest for Apple;
   - JUnit and instrumented tests for Android;
   - `ctest` for Linux;
   - `dotnet test` for Windows.
2. **Critics:** independent, read-only reviewers, one per area. Each follows a charter in [`critics/`](critics) and
   writes a JSON verdict that must validate against
   [`critics/schema/verdict.schema.json`](critics/schema/verdict.schema.json). Each critic has to catch a planted
   defect in a known-bad fixture, and must not block a known-good one, before its verdicts count
   ([`tests/calibration/`](tests/calibration)).
3. **Release gatekeeper:** combines all required verdicts. Any open blocker fails the gate.

Quick checks on this branch:

```sh
bash tests/calibration/check_fixtures.sh       # every critic has parseable known-good and known-bad fixtures
# check a calibration verdict against the critic's expected result
python3 tests/calibration/validate_verdict.py reports/calibration/<critic>/A.json tests/calibration/<critic>/expected.json
```

### Test corpus

The DOCX corpus (`tests/corpus/docx/` on the core branch) has 34 files: 28 feature files (plain text, formatted runs,
tables, footnotes, hyperlinks and fields, tracked changes, images, Unicode, macros, namespaces, content controls,
complex scripts and more) and 6 hostile files (corrupt, truncated, encrypted, legacy `.doc`, not-a-zip, invalid ASCII).
Corpus files are generated by `tests/corpus/build_corpus.py`, not copied from anywhere.

### Not yet verified anywhere

- the Windows or Linux runtime;
- physical iPhone, iPad or Android devices;
- VoiceOver, TalkBack, Narrator or Orca;
- power loss during save;
- cloud document providers on Android.

---

## Repository layout

On `g0-g1`:

```
docs/
  SPEC.md              consolidated product specification
  BASELINE.md          pinned benchmark builds, tiers and parity axes
  parity-matrix.md     P0 rows for all three apps × five platforms, with acceptance tests
  BRIDGE.md            the C ABI contract (normative)
  BENCHMARKS.md        performance budgets and method
  EXCLUSIONS.md        P3 and G1-only exclusions
  ORCHESTRATION.md     how builders, critics and the gatekeeper work
  SHELL_BRIEF.md       brief given to every platform shell
  decisions/           decision records (DR-0001…)
  registry/            command and icon registries
critics/               one charter per critic, plus the verdict JSON schema
reports/               calibration results and every critic verdict, by round
tests/calibration/     known-good and known-bad fixtures for each critic
design/                design tokens and original icons (with provenance)
core/                  placeholders; the core code is on t3/docx-core-bridge-slice
```

On the code branches:

```
core/                  Blood sources: model, codecs, layout, unicode, fonts, bridge
bridge/                nightlife.h, build_all.sh, contract and perf tests
tests/corpus/          DOCX corpus and its generator
shells/windows/        WinUI 3 app, interop, editing layer, tests
shells/apple/          SwiftPM kit, macOS and iOS apps, tests
shells/linux/          GTK 4 app, CMake, tests
shells/android/        Gradle project, JNI layer, tests
.github/workflows/     Linux and Windows CI (Linux and Windows branches)
```

---

## Building from source

> [!NOTE]
> Until the integration branch exists, the core and each shell are on separate branches (see [Branches](#branches)).
> A shell branch needs the core's `bridge/` outputs copied in, or passed by path, as its README explains.

### Requirements

| Component | Needs |
|---|---|
| Core | Blood 0.0.26, LLVM/lld. Xcode for Apple targets, NDK 29.0.13846066 for Android, MSVC build tools and Windows SDK for Windows, a glibc sysroot for Linux |
| Windows shell | Windows 10/11, .NET SDK 10, Windows App SDK |
| Apple shells | Xcode 26, `xcodegen` |
| Linux shell | CMake ≥ 3.20, GTK ≥ 4.14, Libadwaita ≥ 1.5, a C17 compiler |
| Android shell | JDK 21, Android SDK platform 37.2, NDK 29.0.13846066, CMake 3.22.1 |

### 1. Build the core

```sh
. bridge/env.sh                  # toolchain paths; adjust for your machine
bridge/build_all.sh              # builds every target this host can build into bridge/out/<target>/
bridge/tests/run_tests.sh --serial --no-device
```

Each library must export exactly the 28 `nl_*` functions declared in `bridge/include/nightlife.h`, and the header
must say `NL_ABI_MINOR 5` or later.

### 2. Build a shell

```sh
# Linux
cmake -S shells/linux -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j && ctest --test-dir build-linux --output-on-failure

# macOS / iOS
cd shells/apple
scripts/use-core.sh && scripts/build-app.sh macos Release     # or: ios-sim Debug

# Android
cd shells/android && ./gradlew assembleDebug                   # core .so in app/src/main/jniLibs/arm64-v8a/

# Windows (on Windows)
dotnet build shells/windows/NightWord/NightWord.csproj -c Release -p:Platform=x64   # or ARM64
```

Each shell's own `README.md` has the full details, the test commands, and how to use its test double.
**Release and device-test builds refuse to link the test double.**

---

## Supported platforms

Platform floors are set by what the Blood v0.0.26 toolchain supports
([DR-0001](docs/decisions/DR-0001-platform-floors-and-architectures.md), awaiting maintainer confirmation):

| Platform | Minimum | Architectures |
|---|---|---|
| Windows | 10 / 11 | x64, arm64 (both experimental in Blood) |
| macOS | 15 | arm64; x86_64 as a cross-compiled dynamic library only |
| iOS / iPadOS | 17.4 | arm64 devices, arm64 simulator |
| Linux | glibc 2.27+ or musl | x86_64, arm64 |
| Android | API 28 | arm64-v8a |

Blood v0.0.26 can't target 32-bit Windows or Android, Android x86/x86_64, Linux riscv64/ppc64le, or the x86_64 iOS
simulator.

---

## The bridge (C ABI)

Every shell talks to the core only through `bridge/include/nightlife.h`. The contract is in
[`docs/BRIDGE.md`](docs/BRIDGE.md).

- Current version is **1.5**, with 28 functions. The minor version rises whenever a function is added, a call can
  return a new status, or a documented refusal changes.
- Every call returns a status code. Strings are UTF-8, and offsets are byte offsets.
- Edits happen inside transactions. A refused commit is reported with `NL_E_UNSUPPORTED` and a message the user can
  read.
- Faults in the core are trapped and reported, and never crash the host app.
- Builds between `652d4a5` and the v1.4 release, and builds `eae0a29`..`a6a1865`, report the wrong version and must
  not be used.

---

## Roadmap

1. **G1:** finish the NightWord vertical slice on all five platforms, with every required critic passing.
2. **G2:** the rest of the NightWord P0 matrix, asynchronous open and save, text shaping, accessibility passes with
   real screen readers.
3. **G3+:** NightGrid (XLSX, formula engine) and NightDeck (PPTX, show mode). Then P1/P2 features, legacy formats,
   and PDF and print.

The architecture decisions behind each step are in [`docs/decisions/`](docs/decisions).

---

## Contributing

Contributions are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) first: it covers the evidence rules, the
IP rules for assets, commit style and how review works. Everyone taking part must follow the
[Code of Conduct](CODE_OF_CONDUCT.md).

Good first areas:

- a Linux or Windows machine to run the untested shells;
- test documents for the corpus (written from scratch, never copied);
- accessibility testing with a real screen reader;
- translations, once localization starts.

---

## Security

Please don't report vulnerabilities in public issues. See [SECURITY.md](SECURITY.md).

---

## Intellectual property and trademarks

Nightlife is an independent project. It is not affiliated with, endorsed by or derived from any commercial office
suite vendor. Commercial suites are used only as behavioural benchmarks. No proprietary icons, logos, fonts,
templates, code or installer contents are used. Every asset's origin is recorded in a `PROVENANCE.md` file next to it.

Bundled fonts are open-licensed (OFL or Apache 2.0). Third-party notices ship with each shell.

"Nightlife", "NightWord", "NightGrid" and "NightDeck" are working names. A trademark clearance check of "NightWord" is
still open.

---

## License

[MIT](LICENSE) © 2026 Ved Nig. Third-party components keep their own licenses, listed in each shell's notices.
