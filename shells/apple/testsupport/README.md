# Test-only core double

`nightlife_FAKE_core.cpp` implements the C ABI in `docs/BRIDGE.md` with trivial behaviour, so the Apple shells can be
compiled and driven before the real Blood core exists. It is **not** a feature and is never linked by `Debug` or
`Release`: only the `Debug-FAKE` configuration names the library, and that configuration also puts
"TEST CORE" in the window.

Known differences from a real core: it reads only `w:p`/`w:r`/`w:t`/`w:b`/`w:i`/`w:u`, and saving **discards everything
else** in the package (it says so with `content_loss: true`, which exercises the shell's warning).

It implements contract v1.1. Its text boundaries come from Core Foundation, not from the core's Unicode tables, so passing
with the double says nothing about the core's own segmentation.
