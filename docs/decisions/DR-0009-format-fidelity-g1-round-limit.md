# DR-0009: format-fidelity G1, fix-round limit reached

Status: decided by the orchestrator (2026-12-30), following the DR-0005 and DR-0008 precedent. Rule: at most 3 critic rounds per phase, then a decision record.

## Facts (evidence)
- Round 2: FAIL 84 at 104c565, with majors FF-007 and FF-008 (reports/round-2/format-fidelity.json).
- Round 3 (final): FAIL 79 at t3/docx-core-bridge-slice@e415705, code 986fe57 (reports/round-3/format-fidelity.json).
  - FF-007..FF-011 are fixed. FF-010 is fixed except for declarations on a run, now tracked as FF-016.
  - **Open major FF-013, silent content loss.** When `xml:space="preserve"` is set on an ancestor rather than on `w:t`, spaces are trimmed, and the edit is saved with `content_loss: false` and no report entry. This breaks the honesty clause ("never drop content") and is not waivable.
  - **Open major FF-014, content controls.** In data-bound controls the text is edited but the bound store is not. Placeholder (`showingPlcHdr`) and `contentLocked` controls are edited silently.
  - Minors: FF-015 (a US-ASCII part becomes ill-formed after typing non-ASCII), FF-016 (namespace declarations on a run: a refusal, or a silent rebinding of the prefix), FF-017 (the known tracked-mark split gap, disclosed only in BUILD_RESULTS.md), FF-018 (a join drops the next mark's tracked changes without a report).
  - The corpus held up: 7,275 corpus saves and 29,855 generated-document saves showed no unexpected change. Macros are preserved byte for byte, reported, and never run.

## Decision
1. There is no fourth full format-fidelity round. The core builder does ONE targeted cycle:
   - **FF-013:** resolve `xml:space` from the nearest ancestor that states it, on every `w:t` read (open, the commit check, read-back). Add the repros to the corpus.
   - **FF-014, closest-alternative rule for G1** (no bound-store writing in G1):
     - Controls with `w:dataBinding` or `w:lock` = contentLocked/sdtContentLocked are read-only. An edit inside them is refused with a true message, and they are listed in the fidelity report.
     - Typing into a placeholder control removes `w:showingPlcHdr`.
     - Updating the bound custom-XML store is deferred to a later phase as follow-up NL-FU-002.
   - **FF-015:** write non-ASCII as character references, or refuse with a message. Never write ill-formed XML.
   - **FF-016:** handle run-level declarations. Never silently rebind a prefix. Correct the "only known refusal cause" statement in BRIDGE.md.
   - **FF-017:** disclose the gap in BRIDGE.md and in the fidelity report whenever it applies.
   - **FF-018:** keep the tracked changes, or report the loss in the fidelity report.
2. Only the **format-fidelity** critic, as owner, verifies FF-013..FF-018, using its round-3 repros. No other critic may waive them.
3. The core becomes the integration base only once FF-013 and FF-014 are closed by that re-check.
4. If the cycle changes refusal rules or statuses in a way BRIDGE.md states, the versioning rule applies: v1.5.

## Addendum 1: targeted re-check (reports/round-3/format-fidelity-targeted.json)
- FAIL 82 at t3/docx-core-bridge-slice@dc615c9 (code 38d9d61, contract v1.5).
- **FF-013 and FF-014 are closed**, which meets the integration condition in item 3. FF-015, FF-017 and FF-018 are closed. The original FF-016 repros are closed.
- **New major FF-019, a regression from the FF-016 fix:** an accepted edit (typing, delete, Enter, bold) can leave a document that cannot be saved. The commit returns OK, then save returns NL_E_INTERNAL until the edit is undone. The trigger is narrow: one prefix bound to the Word namespace in one place and to another namespace on a run.
  - The commit-time safety net (unsaveable results are refused) did NOT catch it. That gap must be closed too.
- New minors: FF-020 (Enter just after a locked control that ends in a nested item is wrongly refused) and FF-021 (selecting a control's whole text and typing puts the text outside the control and empties it; this predates the cycle).
- Status: the core may NOT become the integration base while FF-019 is open (it is a major, and the same class as the former SEC-29/30 blockers). The next step is decided below.

## Addendum 2: user decisions (2026-12-30)
- **One more narrow cycle.** The core builder fixes ONLY FF-019 and the commit-time safety-net gap that let it through, plus the minors FF-020 and FF-021 if cheap. The format-fidelity critic re-checks only those. The core may not become the integration base until FF-019 is closed.
- **Form filling is out of G1 scope.** FF-021 stays minor and does not block.
