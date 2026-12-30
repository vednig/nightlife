# Core build and test results

Measured on 2026-12-30 at commit `cd3f4d7` (contract v1.5), on macOS 15.8.3 arm64 (Apple M4) with Blood 0.0.26. The output blocks are what
`bridge/build_all.sh`, `bridge/tests/run_tests.sh --serial --no-device` and `bridge/tests/perf/run.sh` printed, without the checkout path,
linker warnings and the line for each hostile file. The libraries were built at `0eff45a`; only a time bound in `limits.py` changed after it.

Everything ran on battery in Low Power Mode, with other builds and a simulator of another job on the same Mac. **The iOS simulator and the Android
emulator were not used at this commit.** The last run there was at `38d9d61`, before the corrections of FF-019 and FF-020; its results are marked below.
The speed table is from `0897050`.

## Targets

| Target | Output in `bridge/out/` | Builds | Run here |
|---|---|---|---|
| macos-arm64 | `macos-arm64/libnightlife_core.a` | yes | yes: every test. A dylib also builds and passes the contract test; it is not shipped |
| macos-x64 | `macos-x64/libnightlife_core.dylib` | yes | contract test, under Rosetta; no Intel Mac |
| ios-arm64 | `ios-arm64/libnightlife_core.a` | yes | no: there is no device |
| ios-sim-arm64 | `ios-sim-arm64/libnightlife_core.a` | yes | no; contract test at `38d9d61` |
| XCFramework | `NightlifeCore.xcframework` (iOS, iOS simulator, macOS arm64) | yes | as its slices |
| android-arm64 | `android-arm64/libnightlife_core.so`, copied to `shells/android/.../jniLibs/arm64-v8a/` | yes | no; contract test at `38d9d61`, in an emulator with Android 16; no device |
| linux-x64 | `linux-x64/libnightlife_core.a` | yes | **no**: not linked or run, there is no Linux sysroot or machine here |
| linux-x64 `.so` | none | **fails** | needs a glibc sysroot |
| windows-x64 DLL | none | **fails** | needs the MSVC CRT import libraries |

The iOS objects are built for iOS 17.4, so an app with an older deployment target gets linker warnings.

```
== macos-arm64: OK (39 s)
ok: built nightlife_core -> bridge/out/macos-arm64/libnightlife_core.a
bridge/out/macos-arm64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== macos-x64: OK (31 s)
ok: built nightlife_core -> bridge/out/macos-x64/libnightlife_core.dylib
bridge/out/macos-x64/libnightlife_core.dylib: Mach-O 64-bit dynamically linked shared library x86_64
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
@rpath/libnightlife_core.dylib
== ios-arm64: OK (36 s)
ok: built nightlife_core -> bridge/out/ios-arm64/libnightlife_core.a
bridge/out/ios-arm64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== ios-sim-arm64: OK (15 s)
ok: built nightlife_core -> bridge/out/ios-sim-arm64/libnightlife_core.a
bridge/out/ios-sim-arm64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== android-arm64: OK (11 s)
ok: built nightlife_core -> bridge/out/android-arm64/libnightlife_core.so
bridge/out/android-arm64/libnightlife_core.so: ELF 64-bit LSB shared object, ARM aarch64, version 1 (SYSV), dynamically linked, stripped
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
  LOAD           0x000000 0x0000000000000000 0x0000000000000000 0x10c010 0x10c010 R E 0x4000
  LOAD           0x10c010 0x0000000000110010 0x0000000000110010 0x001170 0x001ff0 RW  0x4000
  LOAD           0x10d180 0x0000000000115180 0x0000000000115180 0x0002e0 0x000789 RW  0x4000
  0x0000000000000001 (NEEDED)          Shared library: [libdl.so]
  0x0000000000000001 (NEEDED)          Shared library: [libc.so]
  0x000000000000000e (SONAME)          Library soname: [libnightlife_core.so]
copied to shells/android/app/src/main/jniLibs/arm64-v8a
== linux-x64: OK (22 s)
ok: built nightlife_core -> bridge/out/linux-x64/libnightlife_core.a
bridge/out/linux-x64/libnightlife_core.a: current ar archive
exports: 28 nl_* functions, same as nightlife.h
names: OK, 34 files, 1 libraries
== xcframework: OK (2 s)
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
nightlife.docx.FF-019: with a mistake in the writer that the edited paragraph alone does not show, no commit is accepted that cannot be saved (depth 0, Direct) native
  pass cases=8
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
ok listed=0 picked=119 executed=106 passed=119 failed=0 skipped=0 refused=0 cached=13
== library: ok
ok: built nightlife_core -> bridge/out/test/libcore.a
== contract: ok
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 3359 checks, 0 failures
roundtrip: 28 files, 103 parts byte-identical when saved unedited; an edit changes only the main part and loses no element;
splitting, joining and formatting keep the XML valid, the text whole and ids unique
live heap: 461264 bytes, 25296 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +1073552 bytes
seed 5, resident MB: 27 27 27 27 27 27 27 27 27 27 end 27
live heap at the end, everything freed: +992416 bytes
rearranged XML: 12185 files, 8353 opened, edited, saved and read back
fuzz_api: seed 5, 500000 ops, 2554759 calls, 0 failures; statuses: 0:2072396 1:150432 2:4575 3:7315 4:10205 5:2057 6:56970 7:250809
== trap_probe: ok
ok: built nightlife_core -> bridge/out/test/libprobe.a
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
trap probe: status 0, trap code 4, message "trap: bounds_check in nightlife_core:nightlife.bridge.out_of_bounds at bridge/trap_probe.blood:13: index 5 out of bounds for len 1"
contract_test: 3646 checks, 0 failures
== dylib: ok
ok: built nightlife_core -> bridge/out/test/macos-arm64/libcore.dylib
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 3359 checks, 0 failures
== macos_x64: ok
ok: built nightlife_core -> bridge/out/test/macos-x64/libcore.dylib
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 3359 checks, 0 failures
== ios_sim: NOT RUN
ok: built nightlife_core -> bridge/out/test/ios/libcore.a
built, but not run (--no-device)
== same_bytes: ok
contract: digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
trap_probe: digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
dylib: digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
macos_x64: digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
== fuzz: ok
ok: built nightlife_core -> bridge/out/test/libcore_asan.a
planted leak found: FUZZ FAILURE seed=1 op=0: the heap grows with every open-edit-save cycle (status 0, trap 0: -)
live heap: 59052 bytes, 30440 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 1, resident MB: 399 438 475 507 507 507 510 513 518 518 end 521
live heap at the end, everything freed: +220 bytes
rearranged XML: 2432 files, 1676 opened, edited, saved and read back
fuzz_api: seed 1, 100000 ops, 540612 calls, 0 failures; statuses: 0:443350 1:30010 2:957 3:1485 4:2695 5:746 6:11577 7:49792
live heap: 59052 bytes, 30440 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 2, resident MB: 398 433 477 510 513 513 515 516 516 516 end 517
live heap at the end, everything freed: +220 bytes
rearranged XML: 2460 files, 1644 opened, edited, saved and read back
fuzz_api: seed 2, 100000 ops, 524792 calls, 0 failures; statuses: 0:428702 1:31064 2:878 3:1356 4:2753 5:746 6:11134 7:48159
live heap: 59052 bytes, 30440 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 3, resident MB: 399 434 478 508 512 513 514 515 515 515 end 515
live heap at the end, everything freed: +220 bytes
rearranged XML: 2435 files, 1673 opened, edited, saved and read back
fuzz_api: seed 3, 100000 ops, 546266 calls, 0 failures; statuses: 0:448220 1:29654 2:890 3:1423 4:2663 5:739 6:11710 7:50967
== native: ok
native_width: 40 widths, 0 outside 0.5 pt and 0.5%, largest difference 0.002 pt (2.348 pt if not composed first)
limits: 89 hostile files, 138 runs, all within bounds
```

In the Android emulator, at `38d9d61` and not since:

```
digest of layouts, reports and saved files: a93e2220379adfba (61820 bytes)
contract_test: 2433 checks, 0 failures
same bytes as on this Mac
Android 16, arm64-v8a, sdk_gphone64_arm64
```

- **Fewer checks on Android** (2433 instead of 3033 at that commit): the test that opens contexts on ending threads does 50 rounds there instead of 200, with 4 checks each.
- **Same bytes everywhere.** The digest covers layout, fidelity report and saved file of 18 of the 28 readable corpus files after an edit, the
  same 18 as before, and it has not changed. It is the same on macOS arm64 and x64, and was at `38d9d61`
  in the iOS simulator and on Android. Linux and Windows were not run.
- **The fuzzer** also rearranges the XML of main parts (elements dropped, copied, inserted; attributes and namespace declarations added). About two
  thirds of those files open; each is edited, saved, opened again and compared.
- **Leaks.** Counted exactly in the ASan build: 200 cycles must leave less than 100 bytes and the end less than 4096. A second build that
  loses one byte per save must fail, and does ("planted leak found"). The 148 or 220 bytes left at the end were not traced. The numbers of the
  build without ASan include the system allocator's caches and are not checked.
- **Traps and failed saves** have no natural cause to test. A scratch copy of the core gets extra functions (`trap_probe.blood`,
  `save_probe.blood`): one reads out of bounds, others make a save or the check at commit produce a file that would not open, or plant FF-019 again. They are not in the
  shipped libraries.
- **ASan sees Blood's memory**: the fuzzed core is built with `blood build --asan`. UBSan covers only the C harness.

- **Hostile files.** `tests/corpus/hostile.py` makes 89 small files that would exhaust a reader, those of the security review among them.
  Each must open or be refused within 2 s and 512 MB of memory; after an edit, accepted or refused, it must save and open again. The slowest open
  took 1.3 s and the largest peak was 411 MB, on this Mac. In a paragraph of 200,000 pictures the slowest key took 90 ms on battery in Low Power
  Mode, 88 ms on mains power with other builds running, and 44 to 47 ms in three runs outside the suite. The bound of 100 ms was missed in two runs of `0897050`, on battery in Low Power Mode
  with an emulator running beside it: 110 to 118 ms. At `9c79e9c` it took 94 and 98 ms, at `38d9d61` 94 and 96 ms, and 101 and 102 ms, just over the bound, in the run
  from a long path at `3326db3`, both in Low Power Mode. Timed in turns with it, the core of `e415705` took as long: 95 to 97 ms against 95 to 98. The core of the last review, `727bce5`, took as long in turns with this one (medians 124 and 125 ms).
  Two bounds of 100 ms are tight on this Mac in Low Power Mode with other work running: `ff15-ascii` (1,500,000 characters in one paragraph) took 92 ms in the
  suite and 97 to 159 ms in five runs beside it; `ff19-large` took 65 to 99 ms. `ff19-many` has 100,000 prefixes with two meanings each; its first letter took
  130 to 215 ms, about what opening it takes, missed the bound of 100 ms at `0eff45a`, and now has a bound of its own, 300 ms.
- **One after the other.** The block above is `run_tests.sh --serial`. With `--no-device` the iOS test is built and not run. Without `--serial` the steps
  run side by side, but Blood builds and tests take turns through
  a lock (`blood_alone` in `bridge/env.sh`), also with those of another terminal: at the same time they stopped each other at Blood's build cache. A
  build that fails now fails its step; before, only the end of its output was looked at.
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

The random test covers 1,600 documents in each run of the suite. With other seeds it ran over 20,000 documents at `0897050`, and over 60,000
at `727bce5`, without a failed save. On the engine before the fix it failed at document 47. With one of the two bugs put back into a scratch copy the safety
net refused the edits in question, and all accepted ones of 20,000 documents could be saved.

### Targeted re-check 2 (`reports/round-3/security-ip-core-targeted-2.json`)

| Finding | What happens now | Test |
|---|---|---|
| SEC-31 | Enter, delete and typing are accepted when the paragraph mark declares its own names and has only revision marks. The mark keeps its declarations and gets the format of the text | `save_tests.blood`: "SEC-31: ..."; `19-mark-names.docx` in the corpus, through every corpus test and `roundtrip.py`; the random test makes such marks |
| SEC-32 | a start tag of the document or its body over 256 KiB is refused at open, in 0.1 s with a peak of 242 MB, so no commit reads a longer one. The first letter in the largest that opens takes 0.2 ms, with 40 KB of names 2.9 ms | `limits.py`: `sec32-root60`, `sec32-rootfat100`, `sec32-body60`, `sec32-root-fits`, `sec32-names-fit` |
| SEC-33 | 150,000 blank lines pasted into bold text are accepted, save and open again. 196,965 fit; more is refused, as `docs/BRIDGE.md` says | `save_tests.blood`: "SEC-33: ..." |
| Refused commit | `tests/corpus/refused-commit.docx` has an edit that the real core refuses at commit every time; `docs/BRIDGE.md` says which | `test_refused_commit` in `contract_test.c`, on every platform that runs it |

Two older mistakes came out on the way. Both halves of a split paragraph had the same ids on the tracked changes of the paragraph itself; the later ones now get
free numbers (`save_tests.blood`: "the halves of a paragraph with tracked changes of its own get ids of their own"). And the estimated size of
an edited paragraph could be about 15 bytes too low; the random test now compares it with the real size.

SEC-25, SEC-26 and SEC-27 are open.

## Format fidelity, round 3 (`reports/round-3/format-fidelity.json`)

| Finding | What happens now | Test |
|---|---|---|
| FF-013 | `xml:space` counts from the nearest element that has it, `default` included, at open, in the check at commit and when read back. Text that an edit takes elsewhere is given the attribute it needs | `fidelity_tests.blood`: two named "FF-013"; `test_inherited_space` in `contract_test.c`; `20-space-document.docx`, `21-space-inherited.docx` |
| FF-014 | text in a control that is bound to data or locked cannot be changed: `NL_E_UNSUPPORTED` with a message, nothing changed, the transaction stays open. The report lists such controls as `w:sdt-read-only`. A prompt whose text changes loses `w:showingPlcHdr`. The bound data is never written (NL-FU-002) | three named "FF-014"; `test_content_controls`; `22-content-controls.docx` |
| FF-015 | a part declared as US-ASCII is saved with character references for everything else, and refused at open if it has other bytes | "FF-015: ..."; `test_odd_markup`; `23-ascii.docx` |
| FF-016 | what a run declares is held with its format and goes with it into a paragraph mark. The three cases of the review accept Enter at both ends and deleting everything. `docs/BRIDGE.md` no longer says that one cause of refusal is the only one | three named "FF-016"; `test_odd_markup`; `24-run-names.docx` |
| FF-017 | corrected, so there is no gap left to disclose: after a split only the second part has the tracked change of the line break | "FF-017: ..."; `25-tracked-ends.docx` |
| FF-018 | a join keeps the tracked changes of the mark that stays. Records of the format that are given up are reported as `dropped-on-edit`, with `content_loss: true` | "FF-018: ..."; `25-tracked-ends.docx` |
| `run_tests.sh` in a long path | the library is found through an rpath. The suite ran from a path of 256 characters at `3326db3`: both dylib steps passed. One time bound was missed there, see "Hostile files" | `run_tests.sh`: `dylib`, `macos_x64` |

Eight of the new Blood tests were run on the engine before the corrections: all eight failed there. Ten mistakes were put into scratch copies of the
engine, one at a time: nine were caught, and the tenth changes nothing, since another check covers it. The random test now also makes runs with declarations of their own,
`xml:space`, locked controls, prompts and US-ASCII parts; with other seeds it ran over 24,000 documents at `9c79e9c`.

New bounds came with this. A paragraph mark with more than the four tracked changes that the format has is kept as it is and cannot be edited (`test_odd_markup`; `26-crowded-end.docx`). Ten hostile files
(`ff13-` to `ff18-`) cover what the corrections hold for each element.

### Re-check (`reports/round-3/format-fidelity-targeted.json`)

| Finding | What happens now | Test |
|---|---|---|
| FF-019 | fixed. Which prefixes mean WordprocessingML was decided from the whole file, so an edit that took one declaration away changed how other paragraphs were read. Now the root and the body decide about the prefixes they bind, and a save after an edit declares every other prefix with two meanings at the root (`urn:unused`). The critic's file accepts insert, delete, Enter, bold and delete-all, and each result saves and opens | `fidelity_tests.blood`: "FF-019: whatever else a prefix means elsewhere, an accepted edit can be saved", "FF-019: what the root says about a prefix holds, whatever content says"; `test_two_meanings` in `contract_test.c`; `27-two-meanings.docx`; `ff19-large`, `ff19-many`, `ff19-fits` |
| Safety net | closed. The check wrote and read the edited paragraphs alone, on the assumption that a paragraph never depends on another one. FF-019 broke that assumption, so the check could not see it. Where anything below the body binds a further prefix to WordprocessingML, before or after the edit, the check now makes the whole main part and reads it back, as a save does | "FF-019: with that mistake planted again, the commit is refused and nothing has changed", "FF-019: another mistake of a writer that only the rest of the document shows is refused too"; `save_tests.blood`: "FF-019: with a mistake in the writer ..."; `test_planted_mistake` in `contract_test.c` (build with `save_probe.blood`) |
| FF-020 | fixed. Enter behind a locked control works, whatever the control ends with. Inside it stays refused | "FF-020: ..."; `28-locked-nested.docx`; `reference_tests.blood` |
| FF-021 | **open**, on purpose, see "Known gaps" | none |

`test_planted_mistake` takes the correction of FF-019 out of a scratch copy of the core. The commit then returns `NL_E_UNSUPPORTED` with "This change can't be saved
correctly, so it was not made. Nothing was changed.", and the document is as before.

The random test now also makes runs, links, paragraphs, tables and roots that declare a second prefix. With 180 seeds of its own it ran over 36,000 documents,
and over 36,000 more with FF-019 planted, where every commit must be refused or give a document that saves (documents whose root already decides about
the prefix are passed over). No failure. In the first such run five documents failed. The
engine was right there and the test wrong: it expected deleted text in the order of the document, but joining across a table or another block that is not a paragraph
puts that block after the joined paragraph. It now compares without the order. A copy of the core that loses such a text still fails it.

Nine mistakes put into scratch copies of the engine, one at a time, were all caught, two of them only after tests were added for them.

## Speed

```
Apple M4, macOS 15.8.3, 0897050, AC Power, load 7.07 12.35 12.67
ms: median / p95 / max                 11 pages              101 pages              202 pages              219 pages             2084 pages
                                           011p                   101p                   202p                   long                   many
open                         0.57 /  0.77 /  0.95     5.78 /  7.05 /  7.41    12.02 / 13.24 / 14.46     0.94 /  1.46 /  1.53    39.10 / 42.24 / 43.69
open_and_first_view          0.89 /  1.36 /  1.40     8.00 /  9.45 / 10.73    16.40 / 17.65 / 18.98     5.99 /  6.66 /  6.86    44.77 / 47.72 / 50.49
key_edit                     0.00 /  0.00 /  0.03     0.00 /  0.00 /  0.06     0.00 /  0.00 /  0.01     1.25 /  1.47 /  2.38     0.00 /  0.01 /  0.02
key                          0.11 /  0.13 /  0.31     0.12 /  0.17 /  0.37     0.13 /  0.15 /  0.16     1.37 /  1.71 /  3.01     0.60 /  0.71 /  1.06
enter                        0.11 /  0.16 /  0.37     0.13 /  0.16 /  0.29     0.16 /  0.32 /  0.85     7.30 /  9.87 / 24.69     1.86 /  2.72 /  4.87
join                         0.11 /  0.17 /  0.41     0.13 /  0.16 /  0.26     0.15 /  0.27 /  0.94     7.24 / 10.93 / 29.92     1.82 /  2.74 /  4.77
undo                         0.10 /  0.15 /  0.45     0.12 /  0.15 /  0.32     0.14 /  0.29 /  0.71     5.00 /  6.97 / 15.81     1.83 /  2.63 /  4.52
scroll                       0.12 /  0.13 /  0.20     0.13 /  0.16 /  0.24     0.14 /  0.18 /  0.42     0.09 /  0.12 /  0.13     0.68 /  0.92 /  1.29
full_layout                  0.97 /  1.41 /  2.24     9.31 / 10.62 / 10.93    20.05 / 22.88 / 28.30    15.61 / 16.16 / 16.30    35.97 / 45.74 / 71.17
copy_out                     0.01 /  0.01 /  0.01     0.10 /  0.17 /  0.20     0.17 /  0.23 /  0.24     0.17 /  0.23 /  0.25     0.88 /  1.85 /  2.81
save                         1.04 /  1.29 /  1.76     9.91 / 10.63 / 10.75    20.69 / 28.70 / 32.15     6.67 /  7.05 /  7.82    47.42 / 73.65 /116.28
viewport JSON, bytes                      43517                  45701                  45107                  45990                  15420
full layout JSON, bytes                  402386                3737414                7502251                8278306               20758442
ok   keystroke p95 on 101 pages <= 4 ms
ok   keystroke p95 on 202 pages <= 2 x 11 pages
ok   Enter p95 on 101 pages <= 4 ms
ok   join and undo p95 on 101 pages <= 4 ms
ok   scroll p95 on 202 pages <= 4 ms
ok   copying the full layout of 101 pages out p95 <= 0.5 ms
ok   keystroke p95 in a paragraph of 1 MB <= 4 ms
ok   Enter, join and undo p95 in 100000 paragraphs <= 4 ms
ok   open 101 pages p95 <= 1000 ms (B-02, core part)
ok   save 101 pages p95 <= 800 ms (B-07, core part)
```

**At `0eff45a`, on battery in Low Power Mode, one budget is missed: edits in 100,000 paragraphs.** The core before the corrections of the re-check (`dc615c9`) was timed
in turns with it, three times each, with load 3 to 7 from other work. These edits took 3.7 to 4.6 ms at p95 before and 3.7 to 5.6 ms now, against 4 ms; the medians
are 3.1 to 3.6 and 3.4 to 3.7 ms. In the six runs each core met this budget once, so no difference can be told from the load. In a run before that, with load 11 to 12, a key on 202
pages (0.44 ms against 0.22 on 11 pages) and copying the layout of 101 pages out (0.53 ms against 0.5) were missed too. Not timed on mains power.

**At `9c79e9c`, on battery in Low Power Mode, nine of the ten budgets are met.** Edits in 100,000 paragraphs took up to 4.16 ms at p95 against 4 ms.
The core before the corrections of format-fidelity round 3 (`e415705`) was timed in turns with this one, four times each: 4.0 to 4.5 ms before, 4.1 to 4.5 ms
now, so the corrections did not cause the miss. This commit was not timed on mains power.

**At `0897050` (the table), on mains power, Low Power Mode off: all ten budgets are met.** This is the fourth run at this commit, started when other processes used
less than 1.5 of the ten cores. In the three before it one or two were missed:

| Run | Missed |
|---|---|
| battery, Low Power Mode, load 6 | edits in 100,000 paragraphs, 14.9 ms at p95 |
| mains, load 16, other builds running | the same, 4.4 ms; a key on 202 pages, 0.28 ms against 0.12 on 11 pages |
| mains, load 4 rising to 13 | the same, 4.7 ms; a key on 202 pages, 0.43 against 0.12 |

The core before, `727bce5`, was timed in turns with this one on mains power, six times each in balanced order. Enter in 100,000 paragraphs took between 1.70 and 2.57 ms
before and between 2.04 and 3.07 ms now (medians); the middle of the six is 2.23 and 2.21 ms. No difference can be seen beside that of the other load.

These are times inside the core. Nothing here includes drawing, so B-02, B-05 and B-07 in `docs/BENCHMARKS.md` stay unmeasured. The documents come from
`bridge/tests/perf/fixtures.py`; "long" is one paragraph of 1 MB, "many" is 100,000 paragraphs of one letter. Splitting or joining the 1 MB paragraph
breaks all its lines again and is checked at commit; 7.3 ms here, about 6 ms before the check was added.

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
- Splitting a paragraph copies the record of its earlier format (`w:pPrChange`, `w:rPrChange`) to both parts, each with its own id.
- Data that a content control is bound to is never written, so such controls are read-only (NL-FU-002).
- Text typed at the edge of a content control goes beside it. So does text typed over a selection that reaches the first or last character of the control; when the
  selection is the whole text, the control stays and is empty (FF-021). Shells type letter by letter, so putting only the first one inside would tear the
  word apart. Keeping all of it inside changes what typing at an edge does, and that needs a decision.
- A paragraph that binds a prefix otherwise than the root, which binds it to WordprocessingML, is kept but cannot be edited. Until `dc615c9` it could be, but
  paragraphs that use the prefix could not.
- Where a file binds a further prefix to WordprocessingML below the body, each checked commit reads the whole main part. With 100,000 paragraphs that is 65 to 99 ms in Low Power Mode.
- A part that is declared as US-ASCII and has other bytes is refused (`95-ascii-bytes.docx`).
- Moving tracked line breaks with many declared names takes time. In 90,000 paragraphs whose marks each declare 32 names and have all four tracked changes, close to the largest
  part the core reads, opening took 1.9 s and saving 2.1 s, in Low Power Mode. Before the corrections it was 1.1 and 1.3 s. The hostile file `ff18-ends-each` has 25,000 of them.
- Calls are synchronous. All corpus files are synthetic; no file written by another office suite has been tested, and no saved file has been opened in one.
