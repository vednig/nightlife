# Core build and test results

Measured on 2026-12-29 at commit `215a886`, on macOS 15.8.3 arm64 with Blood 0.0.26, by `bridge/build_all.sh` and
`bridge/tests/run_tests.sh`. The output blocks are verbatim, with the checkout path removed.

## Targets

| Target | Output in `bridge/out/` | Builds | Run here |
|---|---|---|---|
| macos-arm64 | `macos-arm64/libnightlife_core.a` | yes | yes: contract test, fuzzer, round trip |
| macos-x64 | `macos-x64/libnightlife_core.dylib` | yes | contract test under Rosetta (387 checks, 0 failures); no Intel Mac |
| ios-arm64 | `ios-arm64/libnightlife_core.a` | yes | no: a test program links, nothing was run on a device |
| ios-sim-arm64 | `ios-sim-arm64/libnightlife_core.a` | yes | no: a test program links, no simulator was started |
| XCFramework | `NightlifeCore.xcframework` (iOS, iOS simulator, macOS arm64) | yes | the macOS slice, from Swift with `import NightlifeCore` |
| android-arm64 | `android-arm64/libnightlife_core.so`, copied to `shells/android/.../jniLibs/arm64-v8a/` | yes | no: a test program links (NDK, API 28), nothing was run on a device |
| linux-x64 | `linux-x64/libnightlife_core.a` | yes | no: not linked or run, there is no Linux sysroot or machine here |
| linux-x64 `.so` | none | **fails** | needs a glibc sysroot |
| windows-x64 DLL | none | **fails** | needs the MSVC CRT import libraries |

```
== macos-arm64: OK (0 s)
ok: built nightlife_core -> bridge/out/macos-arm64/libnightlife_core.a
bridge/out/macos-arm64/libnightlife_core.a: current ar archive
exports: 25 nl_* functions, same as nightlife.h
== macos-x64: OK (1 s)
ok: built nightlife_core -> bridge/out/macos-x64/libnightlife_core.dylib
bridge/out/macos-x64/libnightlife_core.dylib: Mach-O 64-bit dynamically linked shared library x86_64
exports: 25 nl_* functions, same as nightlife.h
@rpath/libnightlife_core.dylib
== ios-arm64: OK (1 s)
ok: built nightlife_core -> bridge/out/ios-arm64/libnightlife_core.a
bridge/out/ios-arm64/libnightlife_core.a: current ar archive
exports: 25 nl_* functions, same as nightlife.h
== ios-sim-arm64: OK (1 s)
ok: built nightlife_core -> bridge/out/ios-sim-arm64/libnightlife_core.a
bridge/out/ios-sim-arm64/libnightlife_core.a: current ar archive
exports: 25 nl_* functions, same as nightlife.h
== android-arm64: OK (1 s)
ok: built nightlife_core -> bridge/out/android-arm64/libnightlife_core.so
bridge/out/android-arm64/libnightlife_core.so: ELF 64-bit LSB shared object, ARM aarch64, version 1 (SYSV), dynamically linked, stripped
exports: 25 nl_* functions, same as nightlife.h
  LOAD           0x000000 0x0000000000000000 0x0000000000000000 0x0b51f0 0x0b51f0 R E 0x4000
  LOAD           0x0b51f0 0x00000000000b91f0 0x00000000000b91f0 0x000c88 0x000e10 RW  0x4000
  LOAD           0x0b5e78 0x00000000000bde78 0x00000000000bde78 0x0002e0 0x000791 RW  0x4000
  0x0000000000000001 (NEEDED)          Shared library: [libdl.so]
  0x0000000000000001 (NEEDED)          Shared library: [libc.so]
  0x000000000000000e (SONAME)          Library soname: [libnightlife_core.so]
copied to shells/android/app/src/main/jniLibs/arm64-v8a
== linux-x64: OK (1 s)
ok: built nightlife_core -> bridge/out/linux-x64/libnightlife_core.a
bridge/out/linux-x64/libnightlife_core.a: current ar archive
exports: 25 nl_* functions, same as nightlife.h
== xcframework: OK (2 s)
xcframework successfully written out to: bridge/out/NightlifeCore.xcframework
Info.plist
ios-arm64
ios-arm64-simulator
macos-arm64
```

The two failures are not part of `build_all.sh`. Last lines of each:

```
$ blood build . --release --target windows-x64 --emit cdylib
lld-link: error: could not open 'msvcrt.lib': No such file or directory
lld-link: error: could not open 'ucrt.lib': No such file or directory
lld-link: error: could not open 'vcruntime.lib': No such file or directory
clang: error: linker command failed with exit code 1 (use -v to see invocation)

$ blood build . --release --target linux-x64 --emit cdylib
ld.lld: error: cannot open crtn.o: No such file or directory
clang: error: linker command failed with exit code 1 (use -v to see invocation)
```

## Tests

```
== corpus: ok
corpus up to date
== header_diff: ok
header_diff: OK, 25 prototypes identical in BRIDGE.md, nightlife.h and the generated header
== blood_test: ok
query-v2 test scope=workspace
nightlife.docx.random edits of corpus files always save, reopen and keep their text and parts (depth 0, Direct) native
  pass cases=8
nightlife.layout.any text lays out consistently at any width (depth 0, Direct) native
  pass cases=8
nightlife.model.random edits match a string oracle, and undo-all restores the original exactly (depth 0, Direct) native
  pass cases=8
ok listed=0 picked=36 executed=15 passed=36 failed=0 skipped=0 refused=0 cached=21
== contract: ok
ok: built nightlife_core -> bridge/out/test/libcore.a
contract_test: 387 checks, 0 failures
roundtrip: 12 files, 50 parts byte-identical when saved unedited; an edit changes only the main part and loses no element
live heap: 278432 bytes, 10224 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +812208 bytes
seed 5, resident MB: 17 17 17 17 17 17 17 17 17 17 end 17
live heap at the end, everything freed: +975072 bytes
fuzz_api: seed 5, 500000 ops, 1597338 calls, 0 failures; statuses: 0:1222240 1:161932 2:3027 3:4668 4:12173 5:4277 6:55062 7:133959
== trap_probe: ok
ok: built nightlife_core -> bridge/out/test/libprobe.a
trap probe: status 0, trap code 4, message "trap: bounds_check in nightlife_core:nightlife.bridge.out_of_bounds at bridge/trap_probe.blood:12: index 5 out of bounds for len 1"
contract_test: 397 checks, 0 failures
== fuzz: ok
ok: built nightlife_core -> bridge/out/test/libcore_asan.a
live heap: 37319 bytes, 14608 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 1, resident MB: 389 436 486 534 583 617 619 620 621 622 end 622
live heap at the end, everything freed: +220 bytes
fuzz_api: seed 1, 100000 ops, 334632 calls, 0 failures; statuses: 0:259181 1:31654 2:659 3:988 4:2879 5:1150 6:11363 7:26758
live heap: 37319 bytes, 14608 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 2, resident MB: 389 440 483 535 580 615 616 616 617 617 end 618
live heap at the end, everything freed: +148 bytes
fuzz_api: seed 2, 100000 ops, 335039 calls, 0 failures; statuses: 0:258223 1:32810 2:564 3:936 4:2983 5:1178 6:10772 7:27573
live heap: 37319 bytes, 14608 more with a context and an empty document
live heap after 200 open-edit-save-free cycles over the corpus: +0 bytes
seed 3, resident MB: 389 435 487 534 583 615 617 618 619 619 end 620
live heap at the end, everything freed: +148 bytes
fuzz_api: seed 3, 100000 ops, 338474 calls, 0 failures; statuses: 0:262055 1:31846 2:623 3:857 4:2909 5:1216 6:11144 7:27824
```

- **ASan sees Blood's memory.** The fuzzed core is built with `blood build --asan`, and Blood allocates through
  `malloc`. As a control, passing `nl_doc_open_docx` a length larger than its buffer is reported as a
  heap-buffer-overflow inside the core. UBSan covers only the C harness.
- **Leaks.** With ASan's exact accounting, 200 open-edit-layout-save-free cycles over the corpus leave 0 bytes. Fuzzing leaves
  148 or 220 bytes, which varies between runs of the same seed and is no larger after 1,500,000 operations (seed 11, separate run,
  220) than after 100,000. Those bytes were not traced.
  In the build without ASan the system allocator reports 1 to 1.6 MB more in use after 0.5 to 3 million operations, while
  resident memory stays flat. macOS `leaks` could not inspect the process ("Found no malloc zones"), so it was not used.
- **The contract test has no natural trap to test.** No call is known to trap, so the trap check uses a scratch copy of the core
  with one extra function that reads out of bounds (`bridge/tests/trap_probe.blood`). It is not in the shipped libraries.
- **Speed**, one run of the release library, 76 pages of plain text in 901 paragraphs: insert 2.3 ms, layout 17.2 ms
  (2.6 MB of JSON), save 2.2 ms, open 0.95 ms, typing one letter 0.01 ms.

## Where the contract could not be met as written

- **Traps.** Blood returns 0 from an export that traps, so it cannot return `NL_E_TRAP`. `nl_check()` in `nightlife.h` turns
  "0 with a trap code set" into `NL_E_TRAP`; shells must wrap every call in it, on the same thread. After a trap that context is lost:
  its calls return `NL_E_INTERNAL`, `nl_ctx_free` still succeeds, and the documents in it leak.
- **Font metrics.** The `text.font` package does not exist. The core uses a table generated from the bundled Carlito files by
  a small TrueType reader (`core/tools/gen_metrics.blood`).

## What shells need to know

- Draw with kerning and ligatures **off**. With them off, CoreText matched the core's widths to 0.002 pt; with its defaults it was
  0.5 to 3.6 % off.
- Layout JSON adds `pages` and `caret_stops` to the contract's fields. `y` runs down through all pages. The page width is the
  `width_milli_pt` argument (36000 to 100000000), and the margin is the smaller of 72000 and an eighth of it. A tab is its own run, and an
  empty line has one empty run.
- A soft line break is U+000B. `\r\n` and `\r` in inserted text become paragraph breaks; other control characters are `NL_E_INVALID_ARG`.
- Saving clears the dirty flag. The core cannot know whether the shell then wrote the file. Saving, undo and redo during an open transaction give
  `NL_E_TXN_STATE`, and so does using a transaction handle that was already closed.

## Known gaps

- Text in tables, content controls, headers, footers and notes is kept, but cannot be edited and is not laid out.
- Formatting that comes from styles is not resolved; layout draws direct bold, italic and underline in Carlito 11 pt only.
- Characters Carlito lacks (CJK, emoji, Arabic) get estimated widths. There is no bidirectional layout.
- ZIP timestamps, extra fields and entry comments are dropped on save; part contents are byte-identical.
- Checksums of parts other than the main one are not verified on open. UTF-16 XML is refused as unsupported.
- Edits in a document with change tracking on are not tracked; the fidelity report says so.
- Joining paragraphs across a table puts the table after the joined paragraph. Joining two paragraphs that each end a section drops one
  section break, and the report then says `content_loss: true`.
- Pictures and fields inside a deleted range are kept, not deleted.
- Opening, saving and layout are synchronous. All corpus files are synthetic; no file written by another office suite has been tested, and no
  saved file has been opened in one.
