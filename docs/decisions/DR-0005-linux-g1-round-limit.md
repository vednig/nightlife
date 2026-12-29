# DR-0005 — platform-linux G1: fix-round limit reached

Status: decided by orchestrator (2026-12-30). Rule: max 3 critic rounds per phase, then a decision record.

## Facts (evidence)
- Round 1: FAIL 34 (4 blockers, 9 majors) — reports/round-1/platform-linux.json
- Round 2: FAIL 66 (0 blockers, 2 majors: PL-013 partial, PL-022) — reports/round-2/platform-linux.json
- Round 3: FAIL 84 at t3/build-linux-gtk-shell@d9a66f3 — reports/round-3/platform-linux.json
  - All PL-001..PL-020, PL-022, SEC-08, SEC-09 fixed (source + Quartz tests; Linux runtime not observed).
  - **Open major SEC-07** (owner: security-ip): `.github/workflows/linux-gtk.yml` uses `actions/checkout@v4`
    (tag, not SHA) and has no `permissions: contents: read`. Both were in the round-1 required fix.
  - **PL-021 CANNOT_RUN**: no Linux host, Wayland/X11, AT-SPI, D-Bus or linux-x64 link on this Mac.

## Decision
1. No fourth full platform-linux round. SEC-07 gets ONE targeted fix (pin every action by commit SHA, add
   `permissions: contents: read`), verified by the **security-ip** critic (finding owner) with the round-1 repro only.
   platform-linux does not re-verify or waive it.
2. Per DR-0002 amendment, PL-021 CANNOT_RUN on a required G1 platform means the **Linux G1 gate is FAIL** regardless
   of finding status, until the Linux-only checks run on a real Linux host (Ubuntu 24.04, X11 + Wayland, Orca) —
   e.g. the CI workflow, which needs a pushed branch (user decision, outward-facing).
3. The Linux branch may merge into the integration branch only when SEC-07 is closed by security-ip and no other
   critic holds an open blocker against it; "merge" ≠ "G1 PASS".

## Addendum 1 — targeted SEC-07 re-check (reports/round-3/security-ip-SEC-07-linux.json)
- SEC-07: **closed** by security-ip at t3/build-linux-gtk-shell@613f71e (checkout pinned to the v4.4.0 SHA, verified
  by ls-remote; `contents: read`; hard-coded Blood hashes fail on mismatch).
- New major (critic's id "SEC-10"; collides with round-1 SEC-10 "Windows saves docm as docx" — tracked here as
  **SEC-10-linux**): the Linux workflow runs `bridge/build_all.sh`, which is not tracked on the Linux branch. It lives
  on the core branch (t3/docx-core-bridge-slice, tracked there). Orchestrator ruling: this is a branch-composition
  defect, not waivable. It closes only when the workflow runs on an integration branch containing the core's
  `bridge/` and the security-ip critic confirms. The core branch cannot merge yet (open blockers BA-01, LR-001,
  SEC-01..04, PERF-001 pending round-2 verification), so the Linux branch stays unmerged too.
