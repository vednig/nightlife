# Contributing to Nightlife

Thank you for helping. Nightlife is pre-alpha, so the most valuable contributions right now are testing on platforms
the maintainers can't reach, test documents, and careful reviews.

By taking part you agree to follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Contents

- [Ways to help](#ways-to-help)
- [Ground rules](#ground-rules)
- [Before you start](#before-you-start)
- [Development setup](#development-setup)
- [Making a change](#making-a-change)
- [Evidence: what "it works" means here](#evidence-what-it-works-means-here)
- [Assets, names and intellectual property](#assets-names-and-intellectual-property)
- [Changing the bridge (C ABI)](#changing-the-bridge-c-abi)
- [Commit messages](#commit-messages)
- [Pull requests and review](#pull-requests-and-review)
- [Decision records](#decision-records)
- [Reporting bugs and requesting features](#reporting-bugs-and-requesting-features)
- [License of contributions](#license-of-contributions)

## Ways to help

- **Run the untested platforms.** Windows and Linux have never run the apps. If you have either, building a shell and
  reporting exactly what happens is a large contribution, even if the answer is "it fails at step 2".
- **Test documents.** Write DOCX files that exercise a specific feature or edge case. They must be your own work,
  made from scratch. Never submit documents you received from someone else, or ones that contain personal data.
- **Accessibility.** Try the apps with VoiceOver, TalkBack, Narrator or Orca, and report what you hear.
- **Bugs and fixes** in the core or a shell.
- **Documentation** fixes.

## Ground rules

These rules are not negotiable. A pull request that breaks one won't be merged, however good the rest of it is.

1. **Never lose user content silently.** If the core can't keep something on save, it must appear in the fidelity
   report with `content_loss: true`, and the shell must warn the user before saving. Never drop content to make a
   test pass.
2. **Never execute macros** or other embedded code, and never add a path that could.
3. **Shared logic belongs in the Blood core.** Shells do UI and OS integration only. If two shells need the same
   logic, it goes in the core behind the bridge.
4. **No Skia, web views or cross-platform UI toolkits** in the shells. Use each platform's native stack.
5. **No proprietary assets or names** (see [below](#assets-names-and-intellectual-property)).
6. **Privacy:** telemetry stays off by default. No secrets, document contents or personal data in logs, crash dumps,
   test output or committed files.
7. **Honesty:** don't present a stub as a feature, or claim something works without evidence.
8. **When two requirements conflict,** stop and raise it in an issue rather than silently choosing one.

## Before you start

- For anything bigger than a small fix, **open an issue first** so the approach can be agreed before you write code.
- Check the [P0 parity matrix](docs/parity-matrix.md) and the [decision records](docs/decisions) to see whether the
  behaviour is already specified.
- Read [`docs/SPEC.md`](docs/SPEC.md) and, for core or shell work, [`docs/BRIDGE.md`](docs/BRIDGE.md).

## Development setup

The README's [Building from source](README.md#building-from-source) section lists the toolchains. Each shell has its
own `README.md` with full build and test instructions. [`docs/TESTING.md`](docs/TESTING.md) has every test command.

Some practical notes:

- **Blood builds share one cache** (`~/.cache/blood`). Run one Blood build at a time: `bridge/env.sh` provides a
  `blood_alone` wrapper that waits for the lock.
- **Test doubles are test-only.** Each shell has a fake core for fast tests. Release and device-test builds refuse to
  link it, and any evidence you report must say whether it came from the real core or the double.
- Use `bridge/tests/run_tests.sh --serial --no-device` unless you intend to use a simulator or emulator.

## Making a change

1. Fork the repository and create a branch from the branch you're changing (currently `g0-g1` for docs, or the
   relevant code branch).
2. Keep each pull request to one logical change.
3. Add or update tests with every behaviour change. Core changes need a Blood test. Changes to saving or opening
   files also need a corpus document, or an entry in the randomised round-trip test.
4. Run the tests for every part you touched, and for every shell if you changed the bridge.
5. Update documentation in the same pull request: the shell `README.md`, `docs/BRIDGE.md`, or the parity matrix.

### Style

- **Blood:** follow the existing code in `core/`, and run `blood fmt` if your toolchain has it.
- **Swift:** the Swift API Design Guidelines. **Kotlin:** the official Kotlin style. **C#:** .NET conventions, with
  nullable enabled. **C (Linux shell):** C17, no compiler warnings in Release builds.
- Messages shown to users are plain, short and say what happened and what to do next. Never show raw status codes or
  exception text to users.

## Evidence: what "it works" means here

Every claim in a pull request, issue or report needs evidence someone else can check. At least one of:

- a **test name** and its output;
- a **screenshot** (and, for visual changes, a before/after pair);
- a **file and line** (`path/to/file.swift:42`);
- a **measured number** with its method: device, build type, power state and how many runs.

Also say **where** it ran: platform, OS version, architecture, device or emulator, and the core commit. "Tested on
macOS with GTK" isn't evidence for Linux. A simulator isn't a device. If you couldn't test something, say so plainly;
that's useful information, not a failure.

## Assets, names and intellectual property

- **Don't copy or trace** any proprietary icon, logo, wordmark, template, font or trade dress, including those of
  commercial office suites. Matching a familiar *layout grammar* (a ribbon, a backstage view) is fine; copying the
  *artwork* is not.
- **Don't decompile or extract** anything from another vendor's installer or app.
- **Don't use other products' trademarks** as names in the product or its interface.
- **Every new asset needs provenance.** Add an entry to the `PROVENANCE.md` nearest the asset, with who made it, how,
  when, and under which license. Icons must sit on the 16/20/24/32/48 px grid.
- **Fonts and third-party code** must use a license compatible with MIT (for example MIT, BSD, Apache 2.0 or OFL).
  Add them to the relevant third-party notices.
- **Test documents** must be created from scratch and contain no personal data.

## Changing the bridge (C ABI)

The bridge is the contract between the core and five shells, so changes are deliberate:

- **Raise `NL_ABI_MINOR`** when you add a function, when a call can return a new status, or when a documented
  refusal changes. Document it in `docs/BRIDGE.md` in the same change.
- Never change an existing function's signature or meaning within a major version.
- Check that the library still exports exactly the functions in `nightlife.h` (the build scripts do this).
- Update every shell, or open tracking issues for the shells you can't update.

## Commit messages

- First line: a short summary in the imperative, prefixed with the area, under about 72 characters. Examples:
  `core: keep empty-paragraph format through save`, `shells/android: warn before saving with content loss`,
  `docs: clarify refused commits in BRIDGE`.
- Body: what changed and why, and which finding or issue it addresses (for example `Fixes FF-020` or `#123`).
- One logical change per commit. Don't commit build outputs, local paths, logs with device-wide data, or secrets.

## Pull requests and review

- Fill in the pull request template, including the evidence section.
- CI must pass where it exists.
- A maintainer reviews every pull request. Changes to the core, the bridge, file saving, security or assets may also
  be checked by the relevant critic charter in [`critics/`](critics).
- **A pull request with an open blocker is never merged.** One reviewer can't waive a blocker raised by another.
- Expect questions about evidence. That's the project's normal process, not a sign of distrust.

## Decision records

Significant decisions, and any conflict between requirements, are recorded in
[`docs/decisions/`](docs/decisions) as `DR-NNNN-short-title.md`. Each record covers context, the decision,
alternatives and consequences, and anything still needing the maintainer's decision. If your change makes a
significant decision, propose a new record in the same pull request.

## Reporting bugs and requesting features

Use the issue templates. For bugs, include:

- the platform, OS version, architecture, and device or emulator;
- the app build or commit;
- exact steps to reproduce;
- what you expected and what happened;
- a test document if possible. It must be made from scratch, with no private content.

**Security issues** go through [SECURITY.md](SECURITY.md), not public issues.

## License of contributions

Nightlife is licensed under the [MIT License](LICENSE). By submitting a contribution you confirm that you have the
right to submit it, and you agree that it is licensed under the same terms.
