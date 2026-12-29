# NightWord — Linux Shell (GTK 4 + Libadwaita)

G1 vertical-slice shell for NightWord (`open → edit → save` DOCX) written in C17 with GTK 4 (`>= 4.14`), Libadwaita (`>= 1.5`), Pango/PangoCairo, and Fontconfig.

## Architecture & Bridge Compliance

- **Zero document logic in the shell:** All document state, transactions, undo/redo (100 steps), fidelity reporting, command shortcut definitions, and deterministic milli-point display-list layout live in the Blood core behind `bridge/include/nightlife.h` (ABI v1.0 / v1.1).
- **Checked bridge helper (`nl_bridge_check`):** Every bridge call in [src/nl_bridge.c](src/nl_bridge.c) runs on the context-owning thread (`blood_thread_enter()` / `blood_thread_leave()`), wraps the status with `nl_check()` from `nightlife.h` (mapping `0` with non-zero `blood_last_trap_code()` to `NL_E_TRAP`), refuses subsequent calls on a trapped context, and reads `nl_ctx_last_error()` on failure to surface errors via `AdwAlertDialog` without crashing.
- **Boundary & Save v1.1 integration:** All grapheme/word stepping (`Backspace`, `Delete`, `Left`/`Right`, `Ctrl+Left`/`Right`, double-click word, AT-SPI `WORD` granularity) routes through `nl_bridge_doc_boundary()` in [src/nl_bridge.c](src/nl_bridge.c) (calls v1.1 `nl_doc_boundary()` once core exports it; temporary isolated fallback guarded by `NL_ABI_MINOR >= 1` until then). Atomic writes (`nl_atomic_write_file()` in [src/nl_file_io.c](src/nl_file_io.c)) resolve symlinks to their target, preserve POSIX permissions, `fsync`, rename over target without unlinking on temp-creation failure, and call `nl_bridge_doc_mark_saved()` (v1.1 `nl_doc_mark_saved` once exported) while preserving shell dirty state on write failure.
- **Bundled assets & Carlito fonts:** Four SIL OFL 1.1 Carlito TTFs (`shells/linux/assets/fonts/Carlito-*.ttf`) are bundled and installed to `${CMAKE_INSTALL_DATADIR}/nightword/fonts`, registered at startup from the executable's `assets/fonts` or install datadir (never CWD or developer paths), failing loudly if missing. Icons and `style.css` compile into a GResource (`nightword.gresource.xml`) loaded from `/io/nightlife/NightWord` regardless of launch directory.
- **Custom document canvas (`NightWordCanvas`):** Subclasses `GtkWidget` in [src/nl_canvas.c](src/nl_canvas.c), reports full content dimensions to `GtkScrolledWindow` and scrolls the caret into view horizontally and vertically, draws at fixed `612000` mpt page width independent of zoom, scales by `gtk-xft-dpi` (`notify::gtk-xft-dpi`) and zoom without re-wrapping, disables Pango kerning/ligatures (`"kern 0, liga 0, clig 0"`), handles `U+000B` soft line breaks (`Shift+Return`), draws v1.1 `blocks[]` placeholder boxes with accessible labels, supports click + drag selection (`GtkGestureDrag`), plain-text clipboard (`Cut`/`Copy`/`Paste`), `GtkIMMulticontext`, and `GtkAccessible` (`GTK_ACCESSIBLE_ROLE_TEXT_BOX`, `MULTI_LINE=TRUE`) + `GtkAccessibleText` (NUL-terminated `GBytes`, `LINE` granularity, and `update_contents` announcements on every mutation).
- **Libadwaita chrome & dirty-state prompts:** `AdwApplication`, `AdwApplicationWindow`, `AdwHeaderBar` (Undo/Redo QAT), `AdwViewSwitcher`/`AdwViewStack` (`File` backstage-lite + `Home` ribbon with neutral tab icon, full-contrast `Font` B/I/U + `Zoom` groups), primary menu (`New`, `Open…`, `Save`, `Save As…`, `Close`, `Cut`/`Copy`/`Paste`/`Select All`, `Document Info…` in `AdwDialog`), `AdwBanner` (`not shown` / `visible as a placeholder and preserved on save`), and unified `Save`/`Discard`/`Cancel` dirty-state prompts across `Close`, `New`, `Open`, and second-launch CLI open (which resolves relative paths via `g_application_command_line_create_file_for_arg` and presents `AdwAlertDialog` on failed CLI open).

## Build & Run

### Against the real Blood core staticlib (`bridge/out/`)

```sh
cmake -S shells/linux -B build-linux -DCMAKE_BUILD_TYPE=Release
cmake --build build-linux -j
ctest --test-dir build-linux --output-on-failure
./build-linux/nightword
```

If `bridge/out` and `bridge/include` are outside the repo root, pass `-DNIGHTLIFE_BRIDGE_OUT=... -DNIGHTLIFE_BRIDGE_INCLUDE=...` explicitly. `--test-*` CLI hooks are compiled out of `Release` builds, and `NIGHTLIFE_USE_FAKE=ON` is rejected in `Release`.

## Verification Evidence Table

| Item | Status | Environment / Backend | Evidence |
|---|---|---|---|
| Release C17 CMake build linked to real Blood core (`libnightlife_core.a`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS 15.8.3 arm64, Quartz backend, `gtk4` 4.24.2, `libadwaita-1` 1.10.0 | `cmake -S shells/linux -B build-macos-rel -DCMAKE_BUILD_TYPE=Release -DNIGHTLIFE_USE_FAKE=OFF ... && cmake --build build-macos-rel` (0 errors; zero `/Users/` or `/home/` strings in binary; `--test-*` rejected) |
| Clean-tree configure failure without `bridge/` | **Verified on macOS** | macOS CMake configure | `cmake -S shells/linux -B /tmp/nl-nobridge-chk -DCMAKE_BUILD_TYPE=Release` exits non-zero; `NIGHTLIFE_USE_FAKE=ON` in Release also exits non-zero |
| Launch from empty CWD (`/`) with GResource + bundled Carlito | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK, real `libnightlife_core.a` | `(cd / && .../nightword --smoke-test)` exits `0`; `test_pl004_pl007_assets_and_fonts` verifies `Carlito` resolution + all GResource icons/CSS from `/` |
| Round-1 headless acceptance suite (`PL-001..PL-016`, `PL-019`, `PL-020`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK 4.24.2, real `libnightlife_core.a` | `ctest --test-dir build-macos-rel --output-on-failure` → `PASS: test_nightword_canvas (GTK 4.24.2, all round-1 acceptance tests)` (dirty New/Open prompt, 120-para scroll + caret tracking, NUL-terminated AT text + `LINE` granularity, 0600/symlink/RO-dir atomic save, v1.1 `blocks[]` decode, fixed-width zoom, 2× `gtk-xft-dpi` scaling, drag select, `nl_bridge_doc_boundary`, `U+000B`, DOCX round-trip) |
| Real corpus round-trip (`03-table.docx`, `08-unicode.docx`, `10-macros.docm`, `90-corrupt.docx`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK, real `libnightlife_core.a` | Debug test-hook build round-tripped `03-table.docx` (`<w:tbl` preserved), `08-unicode.docx`, `10-macros.docm` (`word/vbaProject.bin` preserved); Release CLI on `90-corrupt.docx` presents visible `AdwAlertDialog` |
| Real-core macOS Quartz screenshots (`screencapture`) | **Verified on macOS GTK (NOT Linux evidence)** | macOS Quartz GTK, real `libnightlife_core.a` | `reports/g1/linux-on-macos/01-corpus-open.png`, `02-edited-bold-reopened.png`, `03-unicode-corpus.png`, `04-corrupt-error-dialog.png` |
| Linux x64 real-core staticlib (`bridge/out/linux-x64/libnightlife_core.a`), `SHA256SUMS.txt` CI & Wayland/X11 / `xvfb-run` | **Unverified on Linux** | No Linux machine or Docker on host | CI workflow `.github/workflows/linux-gtk.yml` (`ubuntu-24.04`) hardened (`SHA256SUMS.txt` + pinned SHA-256, Release real core required); not executed locally |
| AT-SPI2 / Orca screen reader tree on Linux | **Unverified on Linux** | No Linux D-Bus / AT-SPI session on host | `GtkAccessible` + `GtkAccessibleText` (NUL-terminated `GBytes`, `MULTI_LINE`, `LINE` granularity, `update_contents`) implemented; needs Linux CI/VM run |
| Linux distro themes (Adwaita, Yaru, Breeze-GTK) & high-contrast | **Unverified on Linux** | No Linux desktop on host | Uses Libadwaita named colors + `AdwStyleManager`; needs Linux verification |

## Known Limitations & Gaps (G1)

1. **Not verified on Linux:** All runtime checks and screenshots on this host ran on macOS GTK4 (Quartz backend), which is **not** Linux verification (`docs/decisions/DR-0002-verification-limits-g1.md`). Wayland/X11, AT-SPI2, D-Bus second-launch path forwarding, portal pickers, linking `bridge/out/linux-x64/libnightlife_core.a`, and Adwaita/Yaru/Breeze-GTK rendering remain unverified until `.github/workflows/linux-gtk.yml` runs on `ubuntu-24.04` or a Linux host.
2. **Bridge v1.1 core exports pending:** `nl_bridge_doc_boundary()` and `nl_bridge_doc_mark_saved()` are wired to v1.1 (`NL_ABI_MINOR >= 1`) and `nl_canvas.c` renders v1.1 `blocks[]` placeholders, while the current `bridge/include/nightlife.h` on disk is still v1.0 (`NL_ABI_MINOR 0`), so the shell uses its isolated v1.0 compatibility fallback until the core v1.1 staticlib ships.
3. **G1 IME & Shaping limits:** Inline preedit composition draws minimal underlined text at the caret without full candidate/clause attributes; text shaping, bidi, and complex scripts await G2 HarfBuzz integration in core (`docs/EXCLUSIONS.md`).
4. **G1 Ribbon scope:** Implements the G1 `File` (backstage-lite) and `Home` (Font `B`/`I`/`U` + Zoom) tabs plus header Quick Access (`Undo`/`Redo`) per `docs/SHELL_BRIEF.md` §5; remaining tabs (`Insert`, `Draw`, `Layout`, `References`, `Review`, `View`) are deferred to G2/G3.
