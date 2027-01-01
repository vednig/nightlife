# Testing Nightlife

This page lists every test command in the project, where it must run, and what its result does and doesn't prove.
The code paths below are on the code branches (see the README's [Branches](../README.md#branches) table) until they
are merged.

## Evidence levels

| Level | Meaning | Counts toward a gate? |
|---|---|---|
| Critic verdict | An independent, calibrated critic ran its charter and wrote a schema-valid JSON verdict | Yes |
| Builder evidence | The builder's own tests, logs and screenshots, checked by the orchestrator | No, but it's required before a critic round |
| Test double | Runs against the fake core in `testsupport/` | Never: it checks shell logic only |
| Cross-host | Example: GTK on macOS, or .NET on macOS for Windows code | Never counts for the target platform |

Every result you report must state the platform, OS version, architecture, device or emulator, build type, power
state for timings, and the core commit.

## Core (Blood)

```sh
. bridge/env.sh
bridge/build_all.sh                                   # build all targets this host supports; checks the 28 exports
bridge/tests/run_tests.sh --serial --no-device        # full suite without simulator or emulator
bridge/tests/run_tests.sh --serial                    # also runs the contract test on the iOS simulator / Android emulator
bridge/tests/perf/run.sh                              # performance budgets (see docs/BENCHMARKS.md)
```

`run_tests.sh` runs, in order:

| Step | Checks |
|---|---|
| `corpus` | Every corpus file opens, or is refused with the expected status |
| `names` | No local paths or private strings in the built libraries |
| `commands` | The command registry matches the core |
| `header_diff` | `nightlife.h` matches the functions the library exports |
| `blood_test` | Blood unit tests (119 at the time of writing) |
| `library`, `contract` | C contract test against the static library |
| `trap_probe` | A fault inside the core comes back as a status code, never a crash |
| `dylib`, `macos_x64`, `ios_sim` | The same contract on the other Apple builds |
| `same_bytes` | Saving the same edits gives identical bytes |
| `fuzz` | Random API sequences over the corpus under AddressSanitizer, plus a planted-leak check |
| `native` | Native width measurements |

Optional argument: the number of fuzz operations per seed.

Other core tests:

- **`bridge/tests/roundtrip.py` / `roundtrip.c`:** open, random edits, save, and reopen over generated documents.
  72,000 documents passed at `0eff45a`.
- **`bridge/tests/limits.py` / `limits.c`:** hostile inputs: oversized tags, deep nesting, and size and time bounds.
- **`tests/corpus/build_corpus.py`:** regenerates the DOCX corpus.

## Windows shell

On any host with .NET SDK 10 and a C compiler:

```sh
cd shells/windows
dotnet test Nightlife.Interop.Tests                                   # interop and editing against the test double
dotnet build NightWord.TypeCheck                                      # compiles the WinUI app's C# without Windows
dotnet run --project NightWord.XamlLint -- --self-test                # XAML checks, including colour contrast
dotnet test Nightlife.Interop.RealCore.Tests -p:NightlifeCore=<core library> [-p:NightlifeHeader=<nightlife.h>]
```

On Windows only: build the core DLL and the app, then run `python shells/windows/check_msix.py x64 <the .msix>`.
CI: `.github/workflows/windows-winui.yml` builds x64 and ARM64 (not yet run).

## macOS and iOS shells

```sh
cd shells/apple
scripts/use-core.sh
NL_CORPUS_DIR=../../tests/corpus/docx scripts/test-kit.sh real                   # Swift package tests on the real core
scripts/build-app.sh macos Debug build-for-testing && scripts/test-app.sh Debug ../../reports/g1/macos
scripts/build-app.sh ios-sim Debug build-for-testing && scripts/test-ios.sh <SIMULATOR_UDID> Debug ../../reports/g1/ios/iphone
scripts/check-provenance.sh                                                      # every asset has provenance
```

`test-app.sh` runs tests inside the real app and photographs its windows. The separate XCUITest scheme
`NightWordUI` needs Automation Mode to be approved.

## Linux shell

```sh
cmake -S shells/linux -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j
ctest --test-dir build-linux --output-on-failure                        # test_nightword_canvas, test_bridge_traps

# test double (shell logic only)
cmake -S shells/linux -B build-fake -DCMAKE_BUILD_TYPE=Debug -DNIGHTLIFE_USE_FAKE=ON && ctest --test-dir build-fake
```

A Release build without the real core fails at configure time on purpose. CI: `.github/workflows/linux-gtk.yml`
on Ubuntu 24.04 (not yet run). Accessibility needs an AT-SPI session with Orca.

## Android shell

```sh
cd shells/android
./gradlew connectedDebugAndroidTest                  # on an arm64 device or emulator; needs the real core .so
testsupport/process_death_test.sh                    # recovery after the process is killed
testsupport/host_tests.sh real [REPO_ROOT]           # JNI and editor logic on the host JVM (not Android evidence)
python3 -I testsupport/log_hygiene.py check          # committed logs contain no device-wide or private data
```

Only filtered logs may be committed. Raw system-wide `logcat` output must never be committed.

## Critics and calibration

```sh
bash tests/calibration/check_fixtures.sh
python3 tests/calibration/validate_verdict.py <verdict.json> <expected.json>
```

- Critic charters live in `critics/`, and verdicts in `reports/round-<n>/<critic>.json`.
- Verdicts must match `critics/schema/verdict.schema.json`. In particular, `round` is an integer.
- A phase gets at most three critic rounds. After that, a decision record is needed
  (see `docs/ORCHESTRATION.md` and `docs/decisions/`).

## Not yet covered

- Windows and Linux runtimes.
- Physical devices.
- Screen readers.
- Power loss during save.
- Android cloud document providers.
- Comparison against the pinned benchmark builds: none is installed on the build host.
