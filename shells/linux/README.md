# NightWord — Linux Shell (GTK 4 + Libadwaita)

G1 vertical-slice shell for NightWord (`open → edit → save` DOCX) written in C17 with GTK 4 (`>= 4.14`), Libadwaita (`>= 1.5`), Pango/PangoCairo, and Fontconfig.

## Architecture & Bridge Compliance

- **Zero document logic in the shell:** All document state, transactions, undo/redo (100 steps), fidelity reporting, command shortcut definitions, and deterministic milli-point display-list layout live in the Blood core behind `bridge/include/nightlife.h` (ABI v1.0).
- **Checked bridge helper (`nl_bridge_check`):** Every bridge call in [src/nl_bridge.c](src/nl_bridge.c) runs on the context-owning thread (`blood_thread_enter()` / `blood_thread_leave()`), wraps the status with `nl_check()` from `nightlife.h` (which turns `0` with non-zero `blood_last_trap_code()` into `NL_E_TRAP`), marks a trapped context dead, and reads `nl_ctx_last_error()` on failure to surface errors via `AdwAlertDialog` without crashing.
- **Custom document canvas (`NightWordCanvas`):** Subclasses `GtkWidget` in [src/nl_canvas.c](src/nl_canvas.c), draws runs via `snapshot()` (`gtk_snapshot_append_layout`) at display-list `(x, baseline)` milli-point coordinates using Carlito registered via `FcConfigAppFontAddFile()`, disables Pango kerning and ligatures (`"kern 0, liga 0, clig 0"`) to match core Carlito advance widths, handles `U+000B` soft line breaks (`Shift+Return`) without rendering glyph-missing boxes, handles `GtkIMContext` (`GtkIMMulticontext`), `GtkEventControllerKey`, `GtkGestureClick` hit testing via run `advances`, and implements `GtkAccessible` (`GTK_ACCESSIBLE_ROLE_TEXT_BOX`) + `GtkAccessibleText`.
- **Libadwaita chrome, save semantics & theming:** `AdwApplication`, `AdwApplicationWindow`, `AdwHeaderBar` with Quick Access Toolbar (Undo/Redo), `AdwViewSwitcher`/`AdwViewStack` (`File` backstage-lite + `Home` ribbon with Font group `B`/`I`/`U` `GtkToggleButton`s using symbolic icons), primary menu (`New`, `Open…`, `Save`, `Save As…`, `Document Info…` in an `AdwDialog`), `AdwBanner` for unsupported constructs, `AdwAlertDialog` for potential content-loss and dirty-close prompts, `GtkFileDialog` + atomic `g_file_replace_contents()`, and `AdwStyleManager` following system light/dark/high-contrast. Because `nl_doc_save_docx` clears core dirty state prior to disk I/O, `NightWordWindow` restores shell dirty state (`write_failed_dirty`) if `g_file_replace_contents()` fails. Chrome CSS uses Libadwaita named colors only.

## Test-Only Fake Core (`testsupport/`)

- `testsupport/nl_FAKE_core.c` (`nightlife_FAKE_core`) and `testsupport/nightlife.h` are **test-only** stubs retained only as a fallback if `bridge/out/` is absent during local dev.
- `CMakeLists.txt` forbids `NIGHTLIFE_USE_FAKE=ON` in `Release` builds (`FATAL_ERROR`). All Release builds link the real Blood static library (`bridge/out/macos-arm64/libnightlife_core.a` on macOS arm64; `bridge/out/linux-x64/libnightlife_core.a` on Linux x64) and `bridge/include/nightlife.h`.

## Build & Run

### Against the real Blood core staticlib (`bridge/out/`)

```sh
cmake -S shells/linux -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j
ctest --test-dir build-linux --output-on-failure
./build-linux/nightword
```

### Headless CLI test hook

```sh
./build-linux/nightword --test-insert "Hello" --test-bold --test-save-to /tmp/out.docx /tmp/in.docx
```

## Verification Evidence Table

| Item | Status | Environment / Backend | Evidence |
|---|---|---|---|
| Release C17 CMake build linked to real Blood core (`libnightlife_core.a`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS 15.8.3 arm64, Quartz backend, `gtk4` 4.24.2, `libadwaita-1` 1.10.0 | `cmake -S shells/linux -B build-macos-rel -DCMAKE_BUILD_TYPE=Release -DNIGHTLIFE_USE_FAKE=OFF && cmake --build build-macos-rel` (0 warnings, 0 errors; linked `bridge/out/macos-arm64/libnightlife_core.a`) |
| Release fake-core rejection guard | **Verified on macOS GTK** | macOS CMake configure | `cmake -DCMAKE_BUILD_TYPE=Release -DNIGHTLIFE_USE_FAKE=ON` exits non-zero |
| Headless `NightWordCanvas` + `GtkAccessibleText` + `U+000B` + DOCX round-trip C test (real core) | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK 4.24.2, real `libnightlife_core.a` | `ctest --test-dir build-macos-rel -V` → `PASS: test_nightword_canvas (GTK 4.24.2, real core)` |
| Real corpus round-trip (`03-table.docx`, `08-unicode.docx`, `10-macros.docm`, `90-corrupt.docx`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK, real `libnightlife_core.a` | `03-table.docx` preserved `<w:tbl`; `10-macros.docm` preserved `word/vbaProject.bin`; `08-unicode.docx` round-tripped; `90-corrupt.docx` rejected cleanly with `NL_E_FORMAT` (`exit 1`) |
| Real-core macOS Quartz screenshots (`screencapture`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK, real `libnightlife_core.a` | `reports/g1/linux-on-macos/01-corpus-open.png`, `02-edited-bold-reopened.png`, `03-unicode-corpus.png` |
| Linux x64 real-core staticlib (`bridge/out/linux-x64/libnightlife_core.a`) & Wayland/X11 / `xvfb-run` | **Unverified on Linux** | No Linux machine or Docker on host | CI workflow at `.github/workflows/linux-gtk.yml` (`ubuntu-24.04`) not executed locally |
| AT-SPI2 / Orca screen reader tree on Linux | **Unverified on Linux** | No Linux D-Bus / AT-SPI session on host | `GtkAccessible` + `GtkAccessibleText` implemented; needs Linux CI/VM run |
| Linux distro themes (Adwaita, Yaru, Breeze-GTK) & high-contrast | **Unverified on Linux** | No Linux desktop on host | Uses Libadwaita named colors + `AdwStyleManager`; needs Linux verification |

## Known Limitations & Gaps (G1)

1. **Not verified on Linux:** All runtime checks and screenshots on this host ran on macOS GTK4 (Quartz backend), which is **not** Linux verification (`docs/decisions/DR-0002-verification-limits-g1.md`). Wayland/X11, AT-SPI2, linking `bridge/out/linux-x64/libnightlife_core.a`, and Adwaita/Yaru/Breeze-GTK rendering remain unverified until `.github/workflows/linux-gtk.yml` runs on `ubuntu-24.04` or a Linux host.
2. **G1 IME & Shaping limits:** Inline preedit composition draws minimal underlined text at the caret without full candidate/clause attributes; text shaping, bidi, and complex scripts await G2 HarfBuzz integration in core (`docs/EXCLUSIONS.md`).
3. **G1 Ribbon scope:** Implements the G1 `File` (backstage-lite) and `Home` (Font `B`/`I`/`U` + Zoom) tabs plus header Quick Access (`Undo`/`Redo`) per `docs/SHELL_BRIEF.md` §5; remaining tabs (`Insert`, `Draw`, `Layout`, `References`, `Review`, `View`) are deferred to G2/G3.
