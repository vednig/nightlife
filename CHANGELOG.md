# Changelog

This file records notable changes. It follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Nightlife has
no releases yet, so everything is under **Unreleased**.

## [Unreleased]

### Added

- G0: product specification, parity baseline with pinned benchmark builds, P0 parity matrix (NightWord, NightGrid and
  NightDeck on five platforms), exclusions, and orchestration rules.
- Critic roster with 21 charters, a verdict JSON schema, and known-good and known-bad calibration fixtures for every
  critic.
- Critic verdicts for G1 rounds 1–3 and their targeted re-checks (`reports/`).
- Decision records DR-0001 to DR-0009.
- Bridge contract (`docs/BRIDGE.md`), now at **v1.5** with 28 functions:
  - v1.4: a refused commit returns `NL_E_UNSUPPORTED` with the transaction already undone; the empty-line format is
    kept through save; oversized root or body start tags are refused.
  - v1.5: locked and data-bound content controls are read-only; a US-ASCII part containing other bytes is refused;
    a paragraph mark with more than four tracked changes becomes a read-only block.
- Project documentation: README, contributing guide, code of conduct, security policy, testing guide, issue and pull
  request templates.

### Not yet released

- The Blood core and the five platform shells are developed on separate branches that aren't yet published or merged
  (see the README).
