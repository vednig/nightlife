# Core build and test results

Measured on 2026-12-30 at commit `779a1bc`, on macOS 15.8.3 arm64 (Apple M4) with Blood 0.0.26. The output blocks are what
`bridge/build_all.sh`, `bridge/tests/run_tests.sh`, `bridge/tests/android.sh` and `bridge/tests/perf/run.sh` printed, without the checkout path,
linker warnings and the line for each hostile file.

## Targets

| Target | Output in `bridge/out/` | Builds | Run here |
|---|---|---|---|
| macos-arm64 | `macos-arm64/libnightlife_core.a` | yes | yes: every test. A dylib also builds and passes the contract test; it is not shipped |
| macos-x64 | `macos-x64/libnightlife_core.dylib` | yes | contract test, under Rosetta; no Intel Mac |
| ios-arm64 | `ios-arm64/libnightlife_core.a` | yes | no: there is no device |
| ios-sim-arm64 | `ios-sim-arm64/libnightlife_core.a` | yes | contract test |
| XCFramework | `NightlifeCore.xcframework` (iOS, iOS simulator, macOS arm64) | yes | as its slices |
| android-arm64 | `android-arm64/libnightlife_core.so`, copied to `shells/android/.../jniLibs/arm64-v8a/` | yes | contract test, in an emulator with Android 16; no device |
| linux-x64 | `linux-x64/libnightlife_core.a` | yes | **no**: not linked or run, there is no Linux sysroot or machine here |
| linux-x64 `.so` | none | **fails** | needs a glibc sysroot |
| windows-x64 DLL | none | **fails** | needs the MSVC CRT import libraries |

The iOS objects are built for iOS 17.4, so an app with an older deployment target gets linker warnings.

```
== macos-arm64: OK (1 s)
ok: built nightlife_core -> bridge/out/macos-arm64/libnightlife_core.a
bridge/out/macos-arm64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== macos-x64: OK (2 s)
ok: built nightlife_core -> bridge/out/macos-x64/libnightlife_core.dylib
bridge/out/macos-x64/libnightlife_core.dylib: Mach-O 64-bit dynamically linked shared library x86_64
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
@rpath/libnightlife_core.dylib
== ios-arm64: OK (1 s)
ok: built nightlife_core -> bridge/out/ios-arm64/libnightlife_core.a
bridge/out/ios-arm64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== ios-sim-arm64: OK (1 s)
ok: built nightlife_core -> bridge/out/ios-sim-arm64/libnightlife_core.a
bridge/out/ios-sim-arm64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== android-arm64: OK (2 s)
ok: built nightlife_core -> bridge/out/android-arm64/libnightlife_core.so
bridge/out/android-arm64/libnightlife_core.so: ELF 64-bit LSB shared object, ARM aarch64, version 1 (SYSV), dynamically linked, stripped
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
  LOAD           0x000000 0x0000000000000000 0x0000000000000000 0x0fcc10 0x0fcc10 R E 0x4000
  LOAD           0x0fcc10 0x0000000000100c10 0x0000000000100c10 0x001170 0x0013f0 RW  0x4000
  LOAD           0x0fdd80 0x0000000000105d80 0x0000000000105d80 0x0002e0 0x000789 RW  0x4000
  0x0000000000000001 (NEEDED)          Shared library: [libdl.so]
  0x0000000000000001 (NEEDED)          Shared library: [libc.so]
  0x000000000000000e (SONAME)          Library soname: [libnightlife_core.so]
copied to shells/android/app/src/main/jniLibs/arm64-v8a
== linux-x64: OK (2 s)
ok: built nightlife_core -> bridge/out/linux-x64/libnightlife_core.a
bridge/out/linux-x64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== xcframework: OK (1 s)
xcframework successfully written out to: bridge/out/NightlifeCore.xcframework
Info.plist
ios-arm64
ios-arm64-simulator
macos-arm64
```

The two failures are not part of `build_all.sh`. Last errors of each:

```
$ blood build . --release --target windows-x64 --emit cdylib
lld-link: error: could not open 'msvcrt.lib': No such file or directory
lld-link: error: could not open 'ucrt.lib': No such file or directory
lld-link: error: could not open 'vcruntime.lib': No such file or directory
clang: error: linker command failed with exit code 1 (use -v to see invocation)
$ blood build . --release --target linux-x64 --emit cdylib
ld.lld: error: unable to find library -lgcc_s
ld.lld: error: cannot open crtendS.o: No such file or directory
ld.lld: error: cannot open crtn.o: No such file or directory
clang: error: linker command failed with exit code 1 (use -v to see invocation)
```

## Tests

```
== corpus: ok
corpus up to date
== names: ok
names: OK, 34 files, 1 libraries
== commands: ok
command table: 14 commands, same as the registry
== header_diff: ok
header_diff: OK, 28 prototypes identical in BRIDGE.md, nightlife.h and the generated header
== blood_test: ok
query-v2 test scope=workspace
nightlife.docx.SEC-18: namespaces that joining brings together stay in the budget (depth 0, Direct) native
  pass cases=8
nightlife.docx.SEC-18: what an edit is accepted into saves and opens within the same budget (depth 0, Direct) native
  pass cases=8
nightlife.docx.SEC-29, SEC-30: after every commit the document can be saved (depth 0, Direct) native
  pass cases=8
nightlife.docx.random edits of corpus files always save, reopen and keep their text and parts (depth 0, Direct) native
  pass cases=8
nightlife.layout.PERF-001: a kept view follows random edits exactly (depth 0, Direct) native
  pass cases=8
nightlife.layout.PERF-007: lines broken again after an edit are those of a new layout (depth 0, Direct) native
  pass cases=8
nightlife.layout.any text lays out consistently at any width (depth 0, Direct) native
  pass cases=8
nightlife.model.SEC-21: edits that move items give exactly what copying them gave (depth 0, Direct) native
  pass cases=8
nightlife.model.SEC-21: what several edits took apart goes back together (depth 0, Direct) native
  pass cases=8
nightlife.model.random edits match a string oracle, and undo-all restores the original exactly (depth 0, Direct) native
  pass cases=8
ok listed=0 picked=98 executed=96 passed=98 failed=0 skipped=0 refused=0 cached=2
== library: ok
ok: built nightlife_core -> bridge/out/test/libcore.a
== contract: ok
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 2498 checks, 0 failures
roundtrip: 18 files, 68 parts byte-identical when saved unedited; an edit changes only the main part and loses no element;
splitting, joining and formatting keep the XML valid, the text whole and ids unique
live heap: 300256 bytes, 24176 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +726944 bytes
seed 5, resident MB: 24 24 24 24 24 24 15 17 18 18 end 18
live heap at the end, everything freed: +1099120 bytes
rearranged XML: 11605 files, 7850 opened, edited, saved and read back
fuzz_api: seed 5, 500000 ops, 2362685 calls, 0 failures; statuses: 0:1907998 1:153687 2:4405 3:6968 4:9898 5:1878 6:56113 7:221738
== trap_probe: ok
ok: built nightlife_core -> bridge/out/test/libprobe.a
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
trap probe: status 0, trap code 4, message "trap: bounds_check in nightlife_core:nightlife.bridge.out_of_bounds at bridge/trap_probe.blood:13: index 5 out of bounds for len 1"
contract_test: 2681 checks, 0 failures
== dylib: ok
ok: built nightlife_core -> bridge/out/test/macos-arm64/libcore.dylib
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 2498 checks, 0 failures
== macos_x64: ok
ok: built nightlife_core -> bridge/out/test/macos-x64/libcore.dylib
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 2498 checks, 0 failures
== ios_sim: ok
ok: built nightlife_core -> bridge/out/test/ios/libcore.a
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 2498 checks, 0 failures
== same_bytes: ok
contract.log:digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
trap_probe.log:digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
dylib.log:digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
macos_x64.log:digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
ios_sim.log:digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
== fuzz: ok
ok: built nightlife_core -> bridge/out/test/libcore_asan.a
planted leak found: FUZZ FAILURE seed=1 op=0: the heap grows with every open-edit-save cycle (status 0, trap 0: -)
live heap: 45006 bytes, 29400 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 1, resident MB: 399 441 481 517 523 522 519 521 486 496 end 507
live heap at the end, everything freed: +148 bytes
rearranged XML: 2264 files, 1526 opened, edited, saved and read back
fuzz_api: seed 1, 100000 ops, 491646 calls, 0 failures; statuses: 0:399518 1:30761 2:898 3:1396 4:2490 5:659 6:11230 7:44694
live heap: 45006 bytes, 29400 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 2, resident MB: 399 439 478 514 523 524 519 519 478 484 end 495
live heap at the end, everything freed: +148 bytes
rearranged XML: 2357 files, 1558 opened, edited, saved and read back
fuzz_api: seed 2, 100000 ops, 490018 calls, 0 failures; statuses: 0:398269 1:30492 2:901 3:1385 4:2543 5:707 6:11399 7:44322
live heap: 45006 bytes, 29400 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 3, resident MB: 399 440 477 514 523 525 522 522 480 487 end 504
live heap at the end, everything freed: +148 bytes
rearranged XML: 2349 files, 1569 opened, edited, saved and read back
fuzz_api: seed 3, 100000 ops, 484304 calls, 0 failures; statuses: 0:392682 1:31192 2:905 3:1388 4:2507 5:692 6:11246 7:43692
== native: ok
native_width: 40 widths, 0 outside 0.5 pt and 0.5%, largest difference 0.002 pt (2.348 pt if not composed first)
limits: 71 hostile files, 104 runs, all within bounds
```

In the Android emulator:

```
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 1898 checks, 0 failures
same bytes as on this Mac
Android 16, arm64-v8a, sdk_gphone64_arm64
```

- **Same bytes everywhere.** The digest covers layout, fidelity report and saved file of all 18 readable corpus files after an edit. It is the
  same on macOS arm64 and x64, in the iOS simulator and on Android. Linux and Windows were not run.
- **The fuzzer** also rearranges the XML of main parts (elements dropped, copied, inserted; attributes and namespace declarations added). About two
  thirds of those files open; each is edited, saved, opened again and compared.
- **Leaks.** Counted exactly in the ASan build: 200 cycles must leave less than 100 bytes and the end less than 4096. A second build that
  loses one byte per save must fail, and does ("planted leak found"). The 148 or 220 bytes left at the end were not traced. The numbers of the
  build without ASan include the system allocator's caches and are not checked.
- **Traps and failed saves** have no natural cause to test. A scratch copy of the core gets extra functions (`trap_probe.blood`,
  `save_probe.blood`): one reads out of bounds, others make a save or the check at commit produce a file that would not open. They are not in the
  shipped libraries.
- **ASan sees Blood's memory**: the fuzzed core is built with `blood build --asan`. UBSan covers only the C harness.

- **Hostile files.** `tests/corpus/hostile.py` makes 71 small files that would exhaust a reader, those of the security review among them.
  Each must open or be refused within 2 s and 512 MB of memory; after an edit, accepted or refused, it must save and open again. The slowest open
  took 1.6 s and the largest peak was 421 MB, on this Mac. In a paragraph of 200,000 pictures the slowest key took 95 ms in Low Power Mode; the bound is 100 ms.
- **Edits without copies.** The model plans an edit, knows what it will copy, and then moves what stays. The earlier functions that copied the whole
  paragraph are kept as the reference in `core/model/reference_tests.blood`; both must give the same on random paragraphs and edits.

## Round-3 findings of the security review (core)

| Finding | What happens now, with the review's own file | Test |
|---|---|---|
| SEC-21 | bold, backspace, Enter and deleting everything peak at 365 MB, 2 MB more than opening; before 701 to 1,133 MB. All are refused for this file, in under 1 ms (see "Known gaps"); with 245 one-run paragraphs only deleting everything is. In a file with the same 24 MB of properties and nothing to repeat they are accepted, at 57 MB | `limits.py`: `sec21-fat-runs`, `sec21-fat-paragraphs`, `sec21-fat-fits`; `reference_tests.blood` |
| SEC-22 | refused in 0.6 s with a peak of 239 MB; before 590 MB | `limits.py`: `sec22-scopes`, which must stay under 450 MB |
| SEC-23 | deleting everything works in both documents, in 7 and 2 ms; the result takes typing, saves and opens again, and undo brings everything back | `limits.py`: `sec23-proof-5000`, `sec23-pictures-1800`; `model_tests.blood`: "SEC-23: ..." |
| SEC-24 | 7,000,000 characters split anywhere, and again until all four parts can be typed in | `test_long_paragraphs` in `contract_test.c`; `limits.py`: `sec24-text-7m`; `model_tests.blood`: "SEC-24: ..." |

### An empty line lost its format (found by the Android shell)

FF-012: an empty paragraph shows and types the format of the text that was there, but a save dropped it. An edited paragraph without text now
writes it to the paragraph mark (`w:pPr/w:rPr`), beside the mark's revision marks, and the check at commit compares it. Tests: two named "FF-012" in
`save_tests.blood`, `test_empty_line_format` in `contract_test.c`, and the random test below. What a user switches on at a caret without typing
is not in the document, so no save can keep it.

### Targeted re-check (`reports/round-3/security-ip-core-targeted.json`)

| Finding | What happens now, with the review's own case | Test |
|---|---|---|
| SEC-28 | typing beside the huge paragraph, then saving or asking for the report, peaks at 406 MB, 27 MB more than opening; before 755 MB | `limits.py`: `sec28-beside-fat`, three runs under 512 MB; `save_tests.blood`: "SEC-28: ..." |
| SEC-29 | both presses of Enter are accepted and the document saves; each part with text is in a link of its own, and joining takes the links out again | `save_tests.blood`: "SEC-29: ..." |
| SEC-30 | saves and opens again, with the link inside the tracked insertion; five containers with six line-break insertions each | `save_tests.blood`: "SEC-30: ..." |
| Safety net | `nl_txn_commit` writes the edited paragraphs and reads them back before it accepts. If text or names differ, or it does not read, everything since the begin is undone and the call says so | `save_tests.blood`: "an edit whose result would not save is undone at commit"; `test_failed_commit` in `contract_test.c` (build with `trap_probe.blood`) |
| Random edits | after every commit a full save must work: links, tracked insertions and moves, content controls and fields in each other, stray field ends, pictures | `save_tests.blood`: "SEC-29, SEC-30: after every commit the document can be saved" |

The random test covers 1,600 documents in each run of the suite. With other seeds it ran over 60,000 documents at this commit without a failed save,
and no edit was refused. On the engine before the fix it failed at document 47. With one of the two bugs put back into a scratch copy the safety
net refused the edits in question, and all accepted ones of 20,000 documents could be saved.

SEC-25, SEC-26 and SEC-27 are open.

## Speed

```
Apple M4, macOS 15.8.3, 779a1bc, Battery Power, load 9.49 10.37 11.68
ms: median / p95 / max                 11 pages              101 pages              202 pages              219 pages             2084 pages
                                           011p                   101p                   202p                   long                   many
open                         1.04 /  1.22 /  1.23    10.80 / 11.75 / 11.78    24.73 / 40.59 / 46.50     2.39 /  3.81 /  4.31    74.46 / 77.66 / 78.22
open_and_first_view          1.62 /  1.84 /  1.85    15.07 / 16.03 / 16.95    34.10 / 53.87 / 61.28    13.19 / 18.00 / 20.62    84.06 / 93.47 / 94.10
key_edit                     0.01 /  0.01 /  0.11     0.00 /  0.01 /  0.03     0.01 /  0.03 /  0.09     2.30 /  2.63 /  3.39     0.00 /  0.01 /  0.05
key                          0.21 /  0.29 /  0.38     0.23 /  0.24 /  0.30     0.38 /  0.59 /  0.80     2.51 /  2.93 /  3.62     1.13 /  1.25 /  1.66
enter                        0.22 /  0.28 /  0.56     0.30 /  0.55 /  1.22     0.44 /  0.72 /  1.19    13.42 / 16.22 / 27.82     3.60 /  5.54 /  9.37
join                         0.21 /  0.27 /  0.44     0.30 /  0.51 /  1.43     0.44 /  0.70 /  1.12    13.25 / 16.11 / 42.57     3.56 /  5.49 /  7.26
undo                         0.20 /  0.24 /  0.43     0.28 /  0.45 /  2.01     0.40 /  0.67 /  1.00     9.03 / 10.69 / 16.84     3.56 /  5.53 /  8.97
scroll                       0.23 /  0.27 /  0.57     0.36 /  0.50 /  0.72     0.31 /  0.48 /  0.79     0.18 /  0.18 /  0.20     1.12 /  1.36 /  2.12
full_layout                  1.84 /  1.98 /  2.71    19.88 / 26.66 / 29.90    35.80 / 38.96 / 39.47    29.86 / 31.26 / 31.46    48.99 / 55.51 / 55.58
copy_out                     0.01 /  0.01 /  0.01     0.20 /  0.28 /  0.46     0.27 /  0.66 /  0.71     0.60 /  0.74 /  0.79     1.57 /  2.30 /  2.76
save                         1.88 /  2.13 /  3.02    20.99 / 27.55 / 54.07    37.51 / 41.40 / 46.45    12.85 / 15.04 / 15.18    67.87 / 72.12 / 74.06
viewport JSON, bytes                      43517                  45701                  45107                  45990                  15420
full layout JSON, bytes                  402386                3737414                7502251                8278306               20758442
ok   keystroke p95 on 101 pages <= 4 ms
FAIL keystroke p95 on 202 pages <= 2 x 11 pages
ok   Enter p95 on 101 pages <= 4 ms
ok   join and undo p95 on 101 pages <= 4 ms
ok   scroll p95 on 202 pages <= 4 ms
ok   copying the full layout of 101 pages out p95 <= 0.5 ms
ok   keystroke p95 in a paragraph of 1 MB <= 4 ms
FAIL Enter, join and undo p95 in 100000 paragraphs <= 4 ms
ok   open 101 pages p95 <= 1000 ms (B-02, core part)
ok   save 101 pages p95 <= 800 ms (B-07, core part)
```

**Two budgets are missed in this run, which was made on battery in Low Power Mode with other builds running.** Everything takes about twice as long as in the last
run on mains power (`f50ea86`: all ten met; one key on 101 pages 0.12 ms, Enter in 100,000 paragraphs 1.69 ms at p95), code that did not change included.
The core accepted before, `a66d754`, was built again and timed in turns with this one on the same machine: Enter in 100,000 paragraphs took 5.51 and
5.17 ms at p95 with the old core, 5.74 and 4.75 ms with this one. The run has to be repeated on mains power. One cost is new: Enter and join in the
paragraph of 1 MB take about 18% longer (13.4 instead of 11.3 ms here), for the check at commit.

These are times inside the core. Nothing here includes drawing, so B-02, B-05 and B-07 in `docs/BENCHMARKS.md` stay unmeasured. The documents come from
`bridge/tests/perf/fixtures.py`; "long" is one paragraph of 1 MB, "many" is 100,000 paragraphs of one letter. Splitting or joining the 1 MB paragraph
breaks all its lines again and is checked at commit; it took about 6 ms on mains power before the check was added, more than the other edits.

## Contract

- **Traps.** Blood returns 0 from an export that traps. `nl_check()` in `nightlife.h` turns "0 with a trap code set" into `NL_E_TRAP`; shells
  must wrap every call in it, on the same thread. Later calls on that context return `NL_E_TRAP` themselves, `nl_ctx_free` still succeeds, and the documents in it
  leak. No other status means a lost context.
- **Font metrics** come from a table generated from the bundled Carlito files by a small TrueType reader (`core/tools/gen_metrics.blood`); there is no
  `text.font` package.
- What shells have to know for drawing is in `docs/BRIDGE.md`, "Builder notes for shells".

## Known gaps

- The check at commit costs time in proportion to the edited paragraph. Only the first change of a paragraph, and those that move or format
  something, are checked; typing on in it is not, since then nothing but text differs. In a paragraph of 200,000 pictures the first letter takes
  up to two thirds of the time that opening the file takes; a real paragraph takes well under a millisecond.

- One memory budget bounds a document (`docs/BRIDGE.md`, "Limits"). An edit that would go over it is refused. Typing into or formatting a
  paragraph of more than 3 MiB is refused too; splitting it and deleting from it work.
- An edited paragraph is written anew, and content that shared one run in the file then gets a run each. In a file built for that (34 KB, whose
  paragraph would be written as 245 MB) every edit is refused, deleting and splitting included: the result could not be opened again.
- Closing a document gives its memory back, but the system may count the freed pages as resident until it needs them. Closing and opening a file
  that fills the budget, in one process, showed up to 579 MB resident that way. `limits.py` therefore reopens in a new process.
- Text in tables, content controls between paragraphs, headers, footers and notes is kept, but cannot be edited and is not laid out.
- Formatting that comes from styles is not resolved; layout draws direct bold, italic and underline in Carlito 11 pt only.
- Characters Carlito lacks (CJK, emoji, Arabic) get estimated widths. There is no shaping and no bidirectional layout; the fidelity report says so.
- Every page has the size and margins of the first section. Columns, page borders and line numbers are kept and reported, not drawn.
- A paragraph that binds the document's WordprocessingML prefix to something else, or declares more than 32 names, is kept but cannot be edited.
- ZIP timestamps, extra fields and entry comments are dropped on save; part contents are byte-identical. UTF-16 XML is refused as unsupported.
- Edits in a document with change tracking on are not tracked; the fidelity report says so.
- Joining paragraphs across a table puts the table after the joined paragraph. Joining two paragraphs that each end a section drops one
  section break, and the report then says `content_loss: true`.
- Pictures and fields inside a deleted range are kept, not deleted.
- Calls are synchronous. All corpus files are synthetic; no file written by another office suite has been tested, and no saved file has been opened in one.
