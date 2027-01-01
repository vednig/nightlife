# Security policy

Nightlife opens documents from untrusted sources, so security bugs in file parsing matter a great deal. Thank you for
reporting them responsibly.

## Supported versions

Nightlife is pre-alpha and has no releases. Security fixes go into the current development branches only.

| Version | Supported |
|---|---|
| Development branches (`g0-g1` and the code branches) | Yes |
| Anything else | No |

## Reporting a vulnerability

**Don't open a public issue, discussion or pull request for a security problem.**

Report it privately through GitHub:

1. Go to the repository's **Security** tab.
2. Choose **Report a vulnerability**. This uses GitHub's private vulnerability reporting.

If that option isn't available, contact the repository owner through their GitHub profile and ask for a private
channel. Don't include exploit details in the first message.

Please include:

- which component is affected: the core (which parser or codec), the bridge, or which shell;
- the commit or build;
- steps to reproduce, and a proof-of-concept file if you have one;
- what an attacker could do: crash, hang, memory corruption, reading or writing files, code execution, or leaking data;
- your platform, OS version and architecture.

Please keep proof-of-concept files minimal and free of personal data.

## What happens next

- We aim to acknowledge a report within **7 days**.
- We'll confirm the problem, agree a severity with you, and keep you informed while we work on a fix.
- Once a fix is available we'll publish an advisory and credit you, unless you'd rather stay anonymous.
- Please give us a reasonable time to fix the problem (normally up to **90 days**) before disclosing it publicly.

## In scope

- Memory-safety, crash, hang or excessive resource use when opening, editing or saving a crafted file (DOCX and other
  formats as they're added). Examples: zip bombs, deeply nested XML, huge start tags, malformed UTF-8.
- Anything that causes **macros or embedded code to run**. Nightlife must never execute them.
- Path traversal or unsafe file writes, including during atomic save, recovery or autosave.
- Silent data loss caused by a crafted file: content dropped without appearing in the fidelity report.
- Secrets, document contents or personal data appearing in logs, crash dumps, telemetry or temporary files.
- Faults crossing the C ABI bridge that crash the host app instead of being trapped and reported.
- Supply-chain problems in the build: unpinned downloads, or unverified toolchains or libraries.

## Out of scope

- Bugs in third-party operating systems, toolchains or libraries. Please report those upstream, though we'd like to
  know if Nightlife is affected.
- Problems that need an already-compromised machine or account.
- Social engineering, or physical attacks.
- Missing hardening on a platform with no actual vulnerability. Please open a normal issue for those.

## Security design notes

- Macros are never executed. Macro-enabled files are kept as they are, or refused with an explicit message.
- The core refuses encrypted, corrupt, truncated and legacy files with a status code rather than guessing.
- Faults inside the core are trapped and returned as status codes; the host app keeps running.
- Telemetry is off by default.
