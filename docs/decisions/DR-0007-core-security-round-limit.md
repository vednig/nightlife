# DR-0007 — security-ip (core) G1: fix-round limit reached

Status: decided by orchestrator (2026-12-30). Rule: max 3 critic rounds per phase, then a decision record.

## Facts
- R1 FAIL 38 (5 blockers) — reports/round-1/security-ip.json
- R2 FAIL 41 (4 blockers, 6 majors) — reports/round-2/security-ip-core.json
- R3 FAIL 72 at t3/docx-core-bridge-slice@652d4a5, **0 blockers** — reports/round-3/security-ip-core.json
  - Closed: SEC-01, 03–06, 11–15, 17–20. SEC-18 save/reopen guarantee holds.
  - Open majors: **SEC-21** (edit copies before refusing: 34 KB file → 701 MB–1.1 GB per keystroke),
    **SEC-22** (namespace-scope memory charged after the body is read: 8.4 MB → ~590 MB),
    **SEC-23** (Select All + Delete falsely refused as "too large" on ordinary 5,000-paragraph / picture documents —
    functional regression from the SEC-16 fix; no data loss).
  - Minors SEC-24 (3 MiB split rule makes >6 MiB paragraphs unsplittable; contract wording wrong), SEC-25 (52–256 ms
    keystroke/caret on hostile long paragraphs), SEC-26 (533 KB file opens in 1.8–2.2 s); nit SEC-27 (budget per document).

## Decision
1. No fourth full round. The core builder gets ONE targeted fix cycle for SEC-21, SEC-22, SEC-23 and SEC-24 (the
   split rule is the same budget logic as SEC-23). Principles: check the budget BEFORE copying (estimate, then copy);
   charge namespace scopes as they are read; deletion and splitting never increase the charged size and must never be
   refused for size; messages must be true.
2. Verification: the **security-ip** critic re-runs only the SEC-21..24 repros (plus SEC-18 save/reopen and the
   63-file suite as regression), at the new commit. platform or other critics cannot waive these.
3. SEC-25/26/27 remain open minors (tracked in the G1 report); they do not block merge.
4. If the targeted re-check still leaves a major open, it goes to the user as an explicit decision (no silent waiver).

## Addendum 1 — targeted cycle delivered (core f50ea86 libs / a66d754 tip)
Builder reports SEC-22/23/24 fixed and SEC-21's memory fixed (365 MB peak, was 701–1,133 MB). On the critic's
adversarial fat1.docx (34 KB) every edit is still **refused**, because the saved result would be ~245 MB (> 64 MiB part
limit) and could not be reopened; message: "The document would become too large to be saved and opened again. Nothing
was changed." Ordinary documents (SEC-23 repros) now accept select-all delete.

Orchestrator ruling (provisional, for the critic to judge, not a waiver): refusing an edit whose *saved result could not
be reopened*, with a true message and no change, satisfies the "never lose data / never lie" rules; the rule "deleting and
splitting are never refused for size" is amended to "...unless the result could not be saved and reopened". A writer that
merges runs with equal properties (which would let such files be edited) is tracked as a G2 follow-up (NL-FU-001).
If security-ip still holds SEC-21 as major, it goes to the user as an explicit decision.

## Addendum 2 — targeted re-check result and user decision (2026-12-30)
Re-check (reports/round-3/security-ip-core-targeted.json, FAIL 50 at a66d754): SEC-21 (major) closed with a minor left,
SEC-22/23/24 closed; critic accepts the addendum-1 refusal rule for unreopenable results. New: blockers SEC-30
(regression from the cycle: tracked insertion + picture, insert "\n\n" → every save fails), SEC-29 (missed earlier:
TOC field split → every save fails; "SEC-18 closed" was wrong), major SEC-28 (save/report next to a huge paragraph
peaks at 755 MiB). **User decision: one more targeted cycle** for SEC-28/29/30, plus a safety net (an edit whose result
fails the save-validity check is rolled back at commit, never accepted), then a security-ip re-check of those items.
