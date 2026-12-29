# NightWord — Linux Shell (GTK 4 + Libadwaita)

G1 vertical-slice shell for NightWord (`open → edit → save` DOCX) written in C17 with GTK 4 (`>= 4.14`), Libadwaita (`>= 1.5`), Pango/PangoCairo, and Fontconfig.

## Architecture & Bridge Compliance

- **Zero document logic in the shell:** All document state, transactions, undo/redo (100 steps), fidelity reporting, command shortcut definitions, and deterministic milli-point display-list layout live in the Blood core behind `bridge/include/nightlife.h` (ABI v1.0).
- **Checked bridge helper (`nl_check`):** Every bridge call in [src/nl_bridge.c](src/nl_bridge.c) inspects `blood_last_trap_code()` first (mapping non-zero traps to `NL_E_TRAP`) and reads `nl_ctx_last_error()` on failure, surfacing errors via `AdwAlertDialog` without crashing.
- **Custom document canvas (`NightWordCanvas`):** Subclasses `GtkWidget` in [src/nl_canvas.c](src/nl_canvas.c), draws runs via `snapshot()` (`gtk_snapshot_append_layout`) at display-list `(x, baseline)` milli-point coordinates using Carlito registered via `FcConfigAppFontAddFile()`, handles `GtkIMContext` (`GtkIMMulticontext`), `GtkEventControllerKey`, `GtkGestureClick` hit testing via run `advances`, and implements `GtkAccessible` (`GTK_ACCESSIBLE_ROLE_TEXT_BOX`) + `GtkAccessibleText` (caret, selection, contents, attributes).
- **Libadwaita chrome & theming:** `AdwApplication`, `AdwApplicationWindow`, `AdwHeaderBar` with Quick Access Toolbar (Undo/Redo), `AdwViewSwitcher`/`AdwViewStack` (`File` backstage-lite + `Home` ribbon with Font group `B`/`I`/`U` `GtkToggleButton`s using symbolic icons), primary menu (`New`, `Open…`, `Save`, `Save As…`, `Document Info…` in an `AdwDialog`), `AdwBanner` for unsupported constructs, `AdwAlertDialog` for potential content-loss and dirty-close prompts, `GtkFileDialog` + atomic `g_file_replace_contents()`, and `AdwStyleManager` following system light/dark/high-contrast. Chrome CSS uses Libadwaita named colors only (no hard-coded chrome colors).

## Test-Only Fake Core (`testsupport/`)

- `testsupport/nl_FAKE_core.c` (`nightlife_FAKE_core`) and `testsupport/nightlife.h` are **test-only** stubs implementing the Bridge v1.0 C ABI so the shell can compile and run integration tests before the real Blood static library arrives in `bridge/out/`.
- `CMakeLists.txt` enforces `CMAKE_BUILD_TYPE=Release` rejection if `NIGHTLIFE_USE_FAKE=ON` is set (`FATAL_ERROR`).

## Build & Run

### Against the real Blood core staticlib (`bridge/out/`)

```sh
cmake -S shells/linux -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j
./build-linux/nightword
```

### Against the test-only fake core (dev/testing only)

```sh
cmake -S shells/linux -B build-dev -DCMAKE_BUILD_TYPE=Debug -DNIGHTLIFE_USE_FAKE=ON
cmake --build build-dev -j
ctest --test-dir build-dev --output-on-failure
./build-dev/nightword
```

### Headless CLI test hook

```sh
./build-dev/nightword --test-insert "Hello" --test-bold --test-save-to /tmp/out.docx /tmp/in.docx
```

## Verification Evidence Table

| Item | Status | Environment / Backend | Evidence |
|---|---|---|---|
| C17 CMake build (`gtk4` 4.24.2, `libadwaita-1` 1.10.0) | **Verified on macOS GTK (NOT Linux evidence)** | macOS 15.8.3 arm64, Quartz backend, `NIGHTLIFE_USE_FAKE=ON` | `cmake --build build-macos` (0 warnings, 0 errors) |
| Release fake-core rejection guard | **Verified on macOS GTK** | macOS CMake configure | `cmake -DCMAKE_BUILD_TYPE=Release -DNIGHTLIFE_USE_FAKE=ON` exits non-zero |
| Headless `NightWordCanvas` + `GtkAccessibleText` + DOCX round-trip C test | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK 4.24.2, `nl_FAKE_core` | `ctest --test-dir build-macos` → `PASS: test_nightword_canvas (GTK 4.24.2)` |
| Corpus DOCX open → bold insert → atomic save → reopen | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK, `nl_FAKE_core` | CLI `--test-insert` + `zipfile` XML check; screenshots in `reports/g1/linux-on-macos/01-corpus-open.png` and `reports/g1/linux-on-macos/02-edited-bold-reopened.png` |
| Real Blood core staticlib linking (`bridge/out/`) | **Unverified** | `bridge/out/` not present on host yet | Blocked until core builder populates `bridge/out/` |
| Linux Wayland & X11 windowing / `xvfb-run` / `broadway` | **Unverified on Linux** | No Linux machine or Docker on host | CI workflow added at `.github/workflows/linux-gtk.yml` (not run locally) |
| AT-SPI2 / Orca screen reader tree on Linux | **Unverified on Linux** | No Linux D-Bus / AT-SPI session on host | `GtkAccessible` + `GtkAccessibleText` implemented; needs Linux CI/VM run |
| Linux distro themes (Adwaita, Yaru, Breeze-GTK) & high-contrast | **Unverified on Linux** | No Linux desktop on host | Uses Libadwaita named colors + `AdwStyleManager`; needs Linux verification |

## Known Limitations & Gaps (G1)

1. **Not verified on Linux:** All runtime checks on this host ran on macOS GTK4 (Quartz backend), which is **not** Linux verification (per `docs/decisions/DR-0002-verification-limits-g1.md`). Wayland/X11, AT-SPI2, and Adwaita/Yaru/Breeze-GTK rendering remain unverified until `.github/workflows/linux-gtk.yml` runs on `ubuntu-24.04` or a Linux host.
2. **Test double used:** Runs on this host linked `testsupport/nl_FAKE_core.c` because `bridge/out/` was empty at build time.
3. **G1 IME & Shaping limits:** Inline preedit composition draws minimal underlined text at the caret without full candidate/clause attributes; text shaping, bidi, and complex scripts await G2 HarfBuzz integration in core (`docs/EXCLUSIONS.md`).
4. **G1 Ribbon scope:** Implements the G1 `File` (backstage-lite) and `Home` (Font `B`/`I`/`U` + Zoom) tabs plus header Quick Access (`Undo`/`Redo`) per `docs/SHELL_BRIEF.md` §5; remaining tabs (`Insert`, `Draw`, `Layout`, `References`, `Review`, `View`) are deferred to G2/G3.
