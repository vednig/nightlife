# DR-0003 — Scope interpretations for G0/G1

- Status: Accepted by orchestrator, flagged for user review
- Date: 2026-12-29

1. **"Initial P0 parity matrix for all five apps" (Prompt A §12.1).** The prompts name three apps (NightWord,
   NightGrid, NightDeck; Prompt B §1.1) and five *platforms*. The matrix covers 3 apps × 5 platforms. If two more
   apps were intended (e.g. mail, notes), the user must name them. That's a requirement ambiguity, so no app is invented.
2. **G1 = open → edit → save DOCX** with a minimal model (paragraphs, runs, bold/italic/underline). Anything else in the
   DOCX is preserved verbatim where safe, or listed in the fidelity report (see `docs/BRIDGE.md`). G1 is **not** F4
   and must not be presented as Office parity.
3. **G1 layout** uses Carlito advance widths in core with no shaping (deterministic integer milli-pt layout). Complex
   scripts, bidi, IME composition rendering and hyphenation are out of G1 and listed in `docs/EXCLUSIONS.md` for G1 only.
4. **G1 open/save is synchronous** on the UI thread (v1.0 ABI). Async core-scheduled I/O is ABI v1.1 (G2). The G1
   perf critic measures what is shipped and does not waive this.
5. **Reference builds** in BASELINE.md are pinned by version string. Only the presentation reference app is installed on the host (the document and spreadsheet ones are not),
   so reference-relative budgets (cold start ≤ ref+10%) cannot be measured in G1. Recorded as unmeasured.
