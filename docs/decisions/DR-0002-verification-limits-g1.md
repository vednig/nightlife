# DR-0002 — What G1 can and cannot verify on this host

- Status: Accepted (factual constraint)
- Date: 2026-12-29

The only build host is a macOS 15.8 arm64 machine. There is no Windows machine, no Linux machine and no Docker.

| Shell | Can build here | Can run here | What a G1 PASS can mean |
|---|---|---|---|
| macOS (Swift) | yes | yes | real end-to-end evidence |
| iOS (Swift) | yes (Xcode, simulator) | simulator only | simulator evidence; no device test |
| Android (Kotlin) | yes (SDK/NDK/Gradle) | arm64 emulator | emulator evidence; no device test |
| Linux (GTK4+Libadwaita) | compiles on macOS with Homebrew GTK4 | runs on macOS under Quartz backend | **not** Linux evidence. Linux distros/themes, Wayland/X11 and AT-SPI are unverified |
| Windows (WinUI 3) | **no** — the XAML compiler and Windows App SDK need Windows | **no** | source + cross-compiled Blood DLL only. **G1 cannot PASS for Windows** on this host |

Consequence: G1 on "all five platforms" can't be fully verified here. Critics must mark unverifiable rows as
`blocker` with evidence "cannot run", never as PASS. Closing them needs a Windows runner and a Linux runner
(GitHub Actions `windows-latest` / `ubuntu-24.04` workflows are provided in `.github/workflows/` for this).

## Amendment (2026-12-29): CANNOT_RUN vs blocker

Critic charters use verdict `CANNOT_RUN` for targets they can't build or run. This DR said "blocker". Resolution:
a critic reports `CANNOT_RUN` with environment evidence and doesn't invent a blocker. **The release gatekeeper
treats CANNOT_RUN on any required G1 platform slice as a gate FAIL**, identical in effect to a blocker. Neither
route can produce a PASS without evidence. The G1 gate names its required critic set; a missing verdict = FAIL.
