# DR-0001 — Platform floors and CPU architectures are bounded by the Blood toolchain

- Status: **Accepted by orchestrator, pending user confirmation** (see "Needs user decision")
- Date: 2026-12-29

## Context

Prompt A mandates Blood for all shared logic. The user also asked for "all architectures of Windows, Linux,
macOS, Android and iOS". Prompt B pins lower OS floors (macOS 13, iOS 16, Android API 26, Win10 21H2).

Blood v0.0.26 (`docs/targets.md` upstream) supports:

| Platform | Supported by Blood | Not supported |
|---|---|---|
| macOS | arm64 (15.0+, CI-tested); x86_64 (15.0+, cross-compile only, cdylib only, no CI) | macOS < 15 |
| iOS | arm64 device + arm64 simulator, staticlib only, iOS 17.4+ | iOS < 17.4; x86_64 simulator |
| Android | arm64-v8a, cdylib, API 28+ | armeabi-v7a, x86, x86_64, API 26–27 |
| Windows | x64 (experimental), arm64 (experimental, ABI checks only) | x86 (32-bit) |
| Linux | x86_64 (needs Haswell+ unless `BLOOD_CPU=generic`), arm64 (Graviton2+/RPi5 unless generic), glibc 2.27+ and musl | 32-bit, riscv64, ppc64le |

## Decision

1. Prompt A (authoritative) does not pin OS floors, so Prompt B's floors yield to the Blood toolchain floors:
   **macOS 15, iOS 17.4, Android API 28, Windows 10/11 x64 + arm64, Linux glibc 2.27+.**
2. Linux release builds use `BLOOD_CPU=generic` so older x86_64/arm64 CPUs run.
3. Android ships arm64-v8a only. That covers almost all Play devices made since 2019, but **not** x86_64 emulators on
   Intel hosts or 32-bit-only phones.
4. "All architectures" is **not achievable** with Blood v0.0.26 for: Android 32-bit/x86, Windows 32-bit,
   Linux riscv64/ppc64le, iOS x86_64 simulator. Windows support in Blood is experimental.

## Needs user decision

- Accept the reduced architecture set above, **or**
- Fall back (Prompt B §18) to a Rust or C++ core behind the identical C ABI for the missing architectures. That
  violates "Blood for all of it", so the orchestrator will not choose it without the user.
