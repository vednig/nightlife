# Benchmarks — budgets, methods, hardware

Owner: `docs-provenance` (methods), `perf-bench` (harness). Date: 2026-12-29.

**No benchmark below has been run end to end.** Only the part of the core in opening, typing, scrolling and saving a DOCX has been timed, on the M4.

## Hardware

| Role | Hardware | Status |
|---|---|---|
| macOS desktop (build host) | Apple M4, arm64, 16 GiB RAM (`hw.memsize` 17179869184), macOS 15.8.3 (24H241) | available |
| iOS | Simulator on the host | simulator only; **not device evidence** |
| Android | arm64 emulators on the host (`Medium_Phone_API_36.0`, `Pixel_Tablet`) | emulator only; **not device evidence** |
| Physical iOS device | — | UNAVAILABLE |
| Physical Android device | — | UNAVAILABLE |
| Windows desktop (x64, arm64) | — | UNAVAILABLE |
| Linux desktop (x86_64, arm64) | — | UNAVAILABLE |
| Minimum-spec machine or device, any platform | — | UNAVAILABLE (minimum spec not yet defined) |

The M4 is far above a plausible minimum spec. A budget met on it says nothing about slower hardware. CI runners named
in DR-0002 are not benchmark hardware unless their specification is added here.

## Common method

- Release builds only; record the commit, ABI version, OS build and hardware with every result.
- Machine on mains power, no other foreground apps, no debugger or profiler overhead beyond signposts.
- One discarded warm-up run, then 20 measured runs. Report median, p95 and maximum. **Budgets apply to p95** unless the
  row says median.
- "Painted" means the first frame containing the document content has been presented, not that a load function returned.
- DOCX fixtures are made by [`bridge/tests/perf/fixtures.py`](../bridge/tests/perf/fixtures.py) with a fixed seed whenever
  [`bridge/tests/perf/run.sh`](../bridge/tests/perf/run.sh) runs; they are not committed. That script times the core alone: open, keystroke, Enter,
  joining paragraphs, undo, scrolling, full layout and save. Its results are in [`bridge/BUILD_RESULTS.md`](../bridge/BUILD_RESULTS.md). XLSX and
  PPTX fixtures are **not created yet**.
- Timing tools: `os_signpost` and Instruments (Apple), Macrobenchmark and Perfetto (Android), ETW and Windows Performance
  Analyzer (Windows), Sysprof (Linux).

## Budgets (SPEC §9)

| id | Budget | Threshold | Measurement method | Result |
|---|---|---|---|---|
| B-01 | Desktop cold start | at most reference + 10% | Reboot or purge file cache, launch, stop at first interactive frame; 10 launches, median. Same machine and method for the reference build | unmeasured: no reference app |
| B-02 | Open 100-page DOCX | at most 1.0 s | `perf-100p.docx` (text, styles, tables, images). From file chosen in the picker to first page painted | unmeasured |
| B-03 | Open 1M-cell XLSX | at most 2.0 s | `perf-1m.xlsx` (1,000,000 populated cells, mixed types). From file chosen to first viewport painted | unmeasured |
| B-04 | Recalculate 100k formulas | at most 200 ms | `perf-100k-formulas.xlsx` with chained and fan-out dependencies. Force full recalc; time from request to last value committed; verify values against golden | unmeasured |
| B-05 | Keystroke to paint | at most 16 ms | Inject 500 keystrokes mid-document in B-02 and B-03 fixtures; signpost from input event to presented frame | unmeasured |
| B-06 | Scrolling | 60 fps | 30 s scripted scroll of B-02 and B-03 fixtures; frame times from the platform compositor; pass if under 1% of frames exceed 16.7 ms | unmeasured |
| B-07 | Save 100-page DOCX | at most 800 ms | From save command to the atomic rename completing; reopen to confirm the file is valid | unmeasured |
| B-08 | Idle memory | at most reference + 15% | Open the B-02 fixture, wait 60 s, sample physical footprint / PSS / private working set; median of 5 | unmeasured: no reference app |
| B-09 | Mobile cold start | at most 1.5 s | Force-stop, launch, stop at first interactive frame; 10 launches, median. Physical device required | unmeasured: no device |
| B-10 | Battery, 1 hour | at most reference | 1 h scripted edit/scroll/save loop at fixed brightness, airplane mode; battery drain from platform energy tools, both apps on the same physical device | unmeasured: no device, no reference app |

The 16 ms keystroke budget assumes a 60 Hz display.

## Project budgets not in SPEC §9

| id | Budget | Threshold | Method | Result |
|---|---|---|---|---|
| B-P1 | Open 100-slide deck (proposed) | at most 1.0 s | `perf-100s.pptx`; from file chosen to first slide painted | unmeasured |

## What G1 can report

B-02, B-05 and B-07 can be measured on macOS, and indicatively on the iOS simulator and Android emulator. Simulator and
emulator numbers must be labelled as such. Open and save are synchronous in G1 (DR-0003 §4), which does not change the
thresholds.
