# Test-only core double

`nightlife_FAKE_core.cpp` implements the C ABI in `docs/BRIDGE.md` with trivial behaviour, so the Apple shells can be
compiled and driven before the real Blood core exists. It is **not** a feature and is never linked by `Debug` or
`Release`: only the `Debug-FAKE` configuration names the library, and that configuration also puts
"TEST CORE" in the window.

Known differences from a real core: it reads only `w:p`/`w:r`/`w:t`/`w:b`/`w:i`/`w:u`, and saving **discards everything
else** in the package (it says so with `content_loss: true`, which exercises the shell's warning).

It implements contract v1.3 without its size limits, but computes the whole layout for every range, so its timings say nothing about the core.
Its text boundaries come from Core Foundation, not from the core's Unicode tables, so passing with the double says
nothing about the core's own segmentation. It measures an accented letter written as two characters by its base letter.

Tests can ask it to fail: `nightlife_FAKE_trap_in(n)` traps the nth call from now, `nightlife_FAKE_calls_after_trap()`
counts what is still sent to that context, and `nightlife_FAKE_failing_saves` makes saves return `NL_E_INTERNAL` without
a trap. `nightlife_FAKE_refused_commits` makes the next commits be refused, `nightlife_FAKE_aborts` counts aborts, `nightlife_FAKE_deletes` counts delete calls, and `nightlife_FAKE_width_changes` layouts at a new width.
