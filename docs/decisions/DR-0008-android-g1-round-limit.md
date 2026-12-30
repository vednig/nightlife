# DR-0008 — platform-android G1: fix-round limit reached

Status: decided by orchestrator (2026-12-30), following the DR-0005 precedent. Rule: max 3 critic rounds per phase, then a decision record.

## Facts (evidence)
- Round 1: FAIL 68 at 0c86b57. AND-01 blocker (SAF overwrite could truncate the file); AND-02 major (no draft recovery). See reports/round-1/platform-android.json.
- Round 2: FAIL 48 at 2699e05. AND-01 still a blocker (kill mid-overwrite); AND-02 major (1.5 s window); devices CANNOT_RUN. See reports/round-2/platform-android.json.
- Round 3 (final): FAIL 78 at t3/build-android-nightword-shell@d043777 (app code 78ebd3d, test head 1f67a66, core 727bce5). See reports/round-3/platform-android.json.
  - AND-01 and AND-02 are no longer listed as open. Device evidence: phone and tablet androidTest each "OK (65 tests)", and process death passed 9/9 on each.
  - **Open major AND-04:** the evidence bundle (reports/g1/android/logs/1f67a66/*.txt.gz) contains raw, system-wide emulator logcat with unrelated token-, URI- and account-shaped system entries. The orchestrator's own instruction ("capture logcat for each run") led to this capture. It is still a real violation of "no secrets in logs", and is not waivable.
  - **Open minor AND-03:** the keyboard-over-dialog tests pass with the fix removed, because Android hides the IME itself, so they do not discriminate.
  - CANNOT_RUN: power-loss durability, a cloud SAF provider, a physical device, spoken TalkBack.

## Decision
1. There is no fourth full platform-android round. AND-04 gets ONE targeted fix:
   - Purge the raw logcat files from the branch, including history. The branch is local and unpushed, so rewriting it is safe.
   - Replace them with an allowlisted, sanitized capture: NightWord's own tags and PID, the test runner, and the ActivityManager lines that concern the app.
   - Add a check that fails if a committed log contains lines outside the allowlist.
2. AND-03 is fixed in the same cycle with a discriminating test. The test must fail when the app's hide call is removed, for example by observing the app's own hide request, or by using a setup in which the IME stays up unless the app hides it. It must also keep a hit-target assertion on the dialog buttons.
3. The **platform-android** critic (the owner of both findings) verifies only AND-04 and AND-03, using its round-3 repro. No other critic may waive them.
4. "Merge" does not mean "G1 PASS". Under DR-0002, the CANNOT_RUN items stay listed in the G1 report.

## Addendum 1: targeted re-check (reports/round-3/platform-android-targeted.json)
- PASS 97 at t3/build-android-nightword-shell@413c06d (code f8758dd, contract v1.4, core 986fe57).
- **AND-04 closed.** Raw logcats are not reachable from the branch. The critic's independent scan of all 53 tracked logs found nothing, and a planted sensitive line fails `log_hygiene.py check`.
  - Residual: the raw blobs remain under a local T3 tool checkpoint ref (refs/t3/…). A branch push does not publish it, so integration and any push must push branches only, never `--all` or `--mirror`.
- **AND-03 closed.** Both keyboard tests fail on the unfixed build and pass on the fixed one, on phone and tablet. They assert the app's own PAGE and MODAL_WINDOW hide requests, dialog bounds and real touch taps.
- No new findings.
- The orchestrator changed the "round" field from "3-targeted" to 3, because the schema requires an integer, and recorded "targeted" in the target string. The critic's findings and score are unchanged.
- The CANNOT_RUN items from round 3 remain for the G1 report: power loss, a cloud SAF provider, a physical device and TalkBack speech.
