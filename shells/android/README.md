# NightWord for Android (G1 shell)

Kotlin, Jetpack Compose chrome, a custom `View` for the page, and a thin C JNI layer over
`bridge/include/nightlife.h`. arm64-v8a only, minSdk 28, compileSdk 37.2, targetSdk 37.

## Build

JDK 21, the Android SDK with platform 37.2, NDK 29.0.13846066, CMake 3.22.1. Set `sdk.dir` in
`local.properties` or export `ANDROID_HOME`.

1. Build the core (`bridge/build_all.sh`) and put `libnightlife_core.so` in `app/src/main/jniLibs/arm64-v8a/`
   (git-ignored).
2. `./gradlew assembleDebug`

The header is read from `bridge/include/nightlife.h`. **This branch has no `bridge/`**, so until it is merged pass
`-PnlHeaderDir=<directory containing the header that matches the .so>`. The shell needs ABI 1.5 or later.

**Only a debug build of the app may use the test double.** Without the core `.so`, `assembleDebug` links the double and
sets `BuildConfig.USING_FAKE_CORE`. Every release and `androidTest` build (so `connectedDebugAndroidTest` too) fails in
`:app:checkRealCore` if `libnightlife_core.so` is missing from `jniLibs/`, is not an arm64 shared library, or is the
double (which carries the string `NIGHTLIFE_FAKE_CORE`). The library is not in git, so a clean checkout must get it
from the core build first. `assembleRelease` produces an unsigned APK. Where Java stalls on downloads, add
`-Djava.net.preferIPv4Stack=true` to `JAVA_OPTS` and `org.gradle.jvmargs`.

## Test

On a device or arm64 emulator: `./gradlew connectedDebugAndroidTest`, and for what survives a kill, with both debug
APKs installed, `testsupport/process_death_test.sh`.
On the host JVM (JNI layer and editor logic on macOS, **not Android evidence**):
`testsupport/host_tests.sh fake` or `testsupport/host_tests.sh real [REPO_ROOT]` (needs the Blood toolchain).

## UI rationale: Reflow and Page views

The repository has no separate rationale document for the Android shell, so the decisions are recorded here. The two
views are DR-0006 (`docs/decisions/` on `g0-g1`). The top bar names the view in use ("View: Reflow" or "View: Page")
and tapping it switches. Saved files do not depend on the view.

**Reflow view** is the default when the smallest screen width is under 600 dp, so a phone stays in it when turned.

- The core lays the document out so that its text column is as wide as the window, with 11 pt body text at 16 sp
  (following the system text size). The shell assumes 11 pt and does not read the
  document's body size, so larger or smaller text is drawn in proportion. The core's width is a page width and it adds margins of its own, so the shell
  asks for more and corrects from the margins it gets back.
- **The width changes only when the window's width changes (rotation, resize) or a zoom is committed.** Typing does
  not change it, and the keyboard opening changes only the height. A pinch scales the lines and re-wraps them when
  the fingers lift.
- Zoom is the text size, 50 % to 400 % of the 16 sp size.
- **Margins and page breaks are not shown.** Line and page breaks are not the document's: this view makes no claim
  about page layout.

**Page view** is the default on tablets.

- The core lays the page out at the document's own width (width 0), so line breaks match the document. Zoom only
  scales it, 25 % to 400 %, where 100 % is 4/3 dp to the point.
- It starts with 11 pt text at 16 sp, or with the whole page across the window if that is smaller, as on a phone.
- **Margins are never cut or squeezed.** Zoomed in past the window's width, the page starts scrolled to the text
  column, so the side margins are off screen until you pan or zoom out. The view follows the caret sideways and
  returns to the start of the column for a new line. A visible caret never moves the page.

In both, the File sheet has Zoom in, Zoom out and Reset zoom (and in Page view, Fit page width), so no gesture is
required. Ctrl + mouse wheel zooms.

## Saving and recovery

**Save (AND-01).** The document's file has to be truncated and rewritten: the picker grants access to one document and
not to its folder, so there is no sibling to write and rename, and no atomic replace. The old content is made safe first.

1. The core writes the document to memory. Those bytes are reopened by the core and their paragraphs compared.
2. A directory in private storage gets the new bytes, a copy of what the file holds now, and a **save journal**: the
   URI, both paths and `WRITING`, all synced. If any of this fails, the file is not touched.
3. The file is opened with mode `"wt"`, written in one pass, truncated to the bytes written, flushed, and synced where
   the provider allows it. It is read back and compared by length and SHA-256.
4. If that fails, the old content is written back and checked, and the document stays unsaved.
5. Only after a verified write does the journal say `DONE`, the copies go, and the document count as saved.

**A journal still saying `WRITING` at the next start** means the process ended during a save. The app asks: "Your last
save of <name> was interrupted. Restore the previous version, or keep the new version?" Restoring writes the copy back
and leaves the new version on offer as unsaved changes. Keeping writes the new bytes again and opens them. If the file
cannot be written (permission gone, file deleted), the chosen version can be saved to another file, or the question
left for the next start. The same applies when a failed save could not be undone. The app takes a persistable URI
permission for every file it opens or saves, where the provider offers one.

**Unsaved changes (AND-02).** `files/draft/journal` holds what the document was made from (the bytes it was opened
from, or "new") followed by every committed transaction, undo and redo, in order. Each is appended before the call that
made it returns, which is enough to survive the death of the process, and synced on another thread about 50 ms later,
for the death of the machine. Recovery opens the base and runs the edits again; the core is deterministic, so the
result saves to the same bytes, undo history included. The journal then carries on. At the next start the app asks
"Recover unsaved changes to <name>?" A recovered document has no file, so Save asks where to put it.

A full snapshot replaces base and edits (**compaction**) after 5,000 edits, or after a write to the journal fails (a
notice says so). A snapshot has no history behind it: an undo that reaches past it takes another snapshot.

## Editing

- **By word.** Ctrl+Right goes to the end of the next word and Ctrl+Left to the start of the previous one, skipping
  spaces and punctuation, as Android text fields do. Ctrl+Delete and Ctrl+Backspace remove the same span. A double tap
  selects the word, space or punctuation run under it.
- **Format at a caret.** With nothing selected, Bold, Italic and Underline (buttons or Ctrl+B, I, U) are held by the
  shell and applied to the next text inserted, in the same undo step. Moving the caret drops them. A selection set to
  where it already is, which input methods do, does not.
- **Refused edits.** The core refuses an edit that would take a document over its limits, when asked or at the commit.
  Its sentence is shown in a dialog; the document, caret and selection are as they were; the edit journal does not
  record it. A refused commit is already undone and closed by the core, so the shell does not abort it.
  `tests/corpus/refused-commit.docx` of the core has one edit the real core always refuses at commit.
  Text in a content control that is bound to data or locked cannot be changed (v1.5). The core refuses the call and
  leaves the transaction open; the shell aborts it, so a larger edit that reaches into the control does nothing at all.
  A keyboard's mark over such text is dropped, so the next word typed is not tried there again. The text is not drawn
  differently: the display list does not say which it is. A cut there leaves a copy on the clipboard and the document
  as it was.
- **Paragraphs the shell is given as boxes** (tables, or a paragraph with more tracked changes than the format has) are
  drawn with the core's label and have no number; the text around them is edited as usual.
- **Range layout only.** The shell never asks for a whole layout.
- **Clipboard.** Cut and copy take at most 200,000 UTF-16 units; above that they show an error. Cut deletes only after
  reading the clipboard back, so a write that fails or is silently ignored deletes nothing. A clipboard call that
  throws (binder's size limit included) is reported in a dialog, for paste too, and the document is left alone.
  Paste takes at most 8 MiB of UTF-8. Text behind a content URI is read through a stream that stops at that limit,
  and more is refused with a message. The core may refuse a smaller paste that would take the document over its own
  limits.
- **A slow clipboard.** Text behind a URI is read off the main thread. After 300 ms a progress line with Cancel
  appears, and after 5 s the read is abandoned with a message. The text goes in only if the document and the selection
  are as they were; otherwise it is dropped with a message. A second paste replaces a waiting one, and New, Open or
  Close cancels it without one.

## Messages and dialogs

- **An error message is a whole sentence from the app or the engine.** What an exception says for itself (a provider's
  words, a path, a URI) is never shown. A save or open failure names a reason only when the exception shows it: no
  space, not allowed, file gone; otherwise it says to try again or choose another file.
- The app's own log lines give the kind of failure, the system's error name and the stack, without those messages. The
  engine's notes are kept, with paths and URIs taken out.
- **A dialog, and the File sheet, put the on-screen keyboard away**, so that it cannot cover their buttons.

## Test double: test-only

`testsupport/nightlife_FAKE_core.c` (with `nightlife_FAKE_advances.h` and `testsupport/contract/nightlife.h`)
imitates the ABI. It is not the product, is linked only into debug builds that lack the real library, and is never in
a release build.

## Evidence

No physical device. The device results are emulator results from 2026-12-30: code `f8758dd`, real core `986fe57`
(ABI 1.4, `libnightlife_core.so` SHA-256 `60a7dc939cac29fec8a3b4b8a8368e55f17dee7316a6755c6da290aaf4fa17c1`), API 36.
Logs are in `reports/g1/android/logs/f8758dd/`; `test-results.txt` there names every test. Each run's logcat is kept
only as far as the allowlist in [Logs](#logs) goes. Runs of earlier commits are in the other folders of `logs/`.

### Instrumented suite

| AVD | Run | Tests | Passed | Failed | Skipped by assumption | Log |
|---|---|---|---|---|---|---|
| `Medium_Phone_API_36.0` (1080x2400, under 600 dp) | full suite | 67 | 61 | 0 | 6 | `phone-suite.log` |
| `Pixel_Tablet` (2560x1600, over 600 dp) | full suite | 67 | 61 | 0 | 6 | `tablet-suite.log` |
| Phone | keyboard tests, hide calls removed | 2 | 0 | **2** | 0 | `phone-keyboard-unfixed.log` |
| Phone | keyboard tests | 2 | 2 | 0 | 0 | `phone-keyboard-fixed.log` |
| Tablet | keyboard tests, hide calls removed | 2 | 0 | **2** | 0 | `tablet-keyboard-unfixed.log` |
| Tablet | keyboard tests | 2 | 2 | 0 | 0 | `tablet-keyboard-fixed.log` |
| Phone | the refused commit on screen | 1 | 1 | 0 | 0 | `phone-refused-commit.log` |
| Tablet | the refused commit on screen | 1 | 1 | 0 | 0 | `tablet-refused-commit.log` |

The six skipped are `trapsAreReportedNotSwallowed` (the real core has no way to be made to trap) and the five
`ProcessDeathTest` phases, which only run from the script below. In the UI tests only the system file picker is stubbed,
with `file://` results.

**Core `38d9d61` (contract v1.5), code `f89fac4`** ran afterwards, a shorter pass the same day
(`logs/f89fac4/`; `libnightlife_core.so` SHA-256 `b400ef785a3c0ba08ae81050b3883f1be78407062695159a6015f54a2ac844c4`):

| AVD | Run | Tests | Passed | Failed | Skipped by assumption | Log |
|---|---|---|---|---|---|---|
| Phone | refused commit, locked content, kept paragraph, each on screen | 3 | 3 | 0 | 0 | `phone-refusals.log` |
| Tablet | the same three | 3 | 3 | 0 | 0 | `tablet-refusals.log` |
| Phone | full suite | 71 | 65 | 0 | 6 | `phone-suite.log` |

The full suite on the tablet and the process-death script were **not** run with this core; their results are those of
`f8758dd` above.

**The keyboard tests** require the app's own request to hide the keyboard, from the page's window and from the dialog's
or sheet's, then check that no button is under the keyboard and tap one. With the two calls removed
(`git apply shells/android/testsupport/keyboard_unfixed.patch` from the repository root; `-R` puts them back) all four
runs failed on that requirement: "only []". A keyboard that is merely gone proves nothing here, since Android 16 hides it
for some dialogs itself. That is why the older versions of these tests passed without the fix (`logs/1f67a66/unfixed/`).

**One phone attempt is not counted** (`phone-attempt1-invalid/`). A "System UI isn't responding" dialog of the freshly
booted emulator was on top of the app; the unfixed and the fixed build each had 2 failures, one opening the file and one
waiting for the keyboard. The counted runs started after the device had settled; on the phone the dialog came up once
more during that time and was answered with Wait before the first test. No counted run had it.

**An earlier run** of `8445422` had 13 failures on the phone under an Android "not responding" dialog, and passed when run
again: `logs/run1-classification.md`.

### Logs

A raw logcat is system-wide and holds other processes' tokens, addresses and accounts. **Never commit one.** Capture it
outside the repository, then:

```
python3 -I testsupport/log_hygiene.py sanitize /somewhere/outside/logcat.txt ../../reports/g1/android/logs/<run>/logcat.txt
python3 -I testsupport/log_hygiene.py redact <instrumentation logs>
python3 -I testsupport/log_hygiene.py check
```

`sanitize` keeps the `NightWord` and `TestRunner` tags, `ActivityManager` and `ActivityTaskManager` lines that name
`org.nightlife.nightword`, and `AndroidRuntime`, `ImeTracker` and `InsetsController` lines from the app's own process,
with URI, account, credential, path, object-id and document-text values replaced. `check` fails on any other logcat
line, or any such value, in the logs tracked under `reports/g1/android`; `host_tests.sh` runs it first. It matches
shapes, so it is a net under the allowlist, not proof that a file holds nothing private.

### Process death

`testsupport/process_death_test.sh`, all nine cases passed on both AVDs on `f8758dd`
(`logs/f8758dd/phone-death.log`, `tablet-death.log`):

| Case | Checked after the next start |
|---|---|
| Kill 0, 20, 100, 500 and 1500 ms after an edit | "Recover unsaved changes" is offered; the text is there and unsaved |
| Save killed with 0, 50 and 100 % of the new bytes written, then **Restore** | "A save was interrupted" is offered; the file is its old content byte for byte; recovery is then offered and gives the edited text |
| Save killed with 0 % written, then **Keep new version** | The file holds the new version, the document is open and not unsaved, nothing more is offered |

The kill is the app's own `SIGKILL`, on a file in its private storage, with the partial write staged by the test. It is
**not** a power loss and **not** a real document provider. Keep new was tried only at 0 %.

### Not run

The real system picker (last used by hand on `0a72fbb`), a cloud or other third-party document provider, the persisted
URI permission after a restart, TalkBack, a physical device.

**An intermittent failure** seen once on the tablet with `0a72fbb` (`aLongDocumentFollowsTheCaretFromEndToEnd`, caret
not reaching the last line after Ctrl+End) did not show in the clean runs. Its cause was never observed.

### Host tests (macOS JVM, not Android evidence)

`testsupport/host_tests.sh`, core `38d9d61` (ABI 1.5; the Android `libnightlife_core.so` of that build has SHA-256
`b400ef785a3c0ba08ae81050b3883f1be78407062695159a6015f54a2ac844c4`):

| Core | Tests | Failures | Skipped by assumption |
|---|---|---|---|
| Real, built for macOS, with its DOCX corpus | 111 | 0 | trap |
| Test double | 111 | 0 | the core's refused commit; its content controls and kept paragraph; loss by editing; an edit over the core's limits; corpus walk; undo back to clean; the empty line's format (two tests) |

| Tests | Show |
|---|---|
| `SaveJournalTest` | Failures at open for writing, part-way, by silent truncation, at flush and at read-back all put the old file back; a kill after truncation and at several offsets, and during the restore, leaves a journal from which it is restored byte for byte |
| `ErrorTextTest` | The sentences shown for save, open and other failures, from the app's own strings: none carries a provider's words, a path or a URI; the log line names the failure and not the file |
| `EditJournalTest` | The file format: an append is there when it returns; torn records; what a snapshot can express; syncing within the delay, grouped |
| `CoreContractChecks`, recovery | Replaying the journal equals the live document after each scripted edit and each of 3,000 random ones (byte for byte, IME composition, undo and redo included); after compaction, also with random edits and snapshots along the way; after resuming a torn journal |
| `CoreContractChecks`, commit and format | A refused commit, the real core's own and a staged one for every kind of edit, is not aborted or journalled and keeps the document, selection and redo; an edit that reaches into a bound or locked control is aborted, kept in no part and not journalled; a paragraph kept whole is a box between editable ones; a format chosen at a caret goes on the next text in one undo step; an empty line keeps its format through a save |
| `CoreContractChecks`, the rest | Word movement and deletion; refused edits change nothing; a cut that cannot reach the clipboard deletes nothing; oversize, broken, stalled, cancelled and late pastes change nothing; a toggle over many pages |
| `theLayoutWidthChangesWithTheWindowAndZoomButNeverWithTyping`, `theReflowColumnFitsTheWindowWhateverTheDocumentsMargins` | The DR-0006 width rules, and the reflow column for margins from 0 to 2 inches |
| `PageViewportTest`, `PageGapsTest` | Zoom, framing, panning, and the removal of page margins in Reflow |

### Screenshots (`reports/g1/android/`)

| Files | From |
|---|---|
| 01-08, 13 | Phone, `1f67a66` |
| 14-reflow, 15-page-view | Both views of one document, phone |
| 16-recovery-prompt, 17-save-failed, 18-interrupted-save | Phone: the prompt after a kill, the injected save failure, the prompt after a save was killed |
| 19-save-error-after-keyboard, keyboard-up-before-error | Phone: the keyboard before a failed save, and the dialog after |
| tablet-02, 05, 07, 14-19, tablet-keyboard-up-before-error | The same from the tablet |
| 20-refused-commit, tablet-20-refused-commit | `f8758dd`: the core's refused commit |
| 21-locked-content, 22-paragraph-kept-whole, and the same with tablet- | `f89fac4`: an edit in bound text; a paragraph drawn as a box |
| 09-12 | **From `0a72fbb`, not repeated:** 09-10 through the real system picker by hand, 11 dark theme, 12 the tablet ribbon. That build had neither view and cropped the side margins |

## G1 behaviour

| Behaviour | Status |
|---|---|
| New, Open, Save, Save As, reopen | Verified (stubbed picker); Open and Save through the real picker on `0a72fbb` only |
| Save keeps the old file on failure | Verified with an injected failure. **Not tried against a real provider** |
| Save survives the process dying mid-write | Verified on both AVDs with a staged partial write to a `file://` document; restore is offered at the next start |
| Edits survive the process dying | Verified on both AVDs, killed 0 to 1500 ms after an edit |
| Unsaved-changes prompt | Verified on New, Open, Ctrl+W; Back seen by hand on `0a72fbb`. The dialog's Save button is not exercised |
| Carlito at display-list positions, kerning and ligatures off | Verified |
| Typing, Enter, Backspace, Shift+arrows, bold | Verified |
| Italic, underline, undo, redo | Verified by shortcut; on-screen buttons not tapped |
| Cut, copy, paste, clipboard limits and failures | Verified; failures are injected with a stand-in clipboard |
| Paste of a URI-backed clip, the progress line | Waiting, limits and dropping are tested with stand-in streams. **The content provider calls and the progress line have not run** |
| Shortcuts from `nl_command_list` | Verified |
| IME composition and surrounding text | Verified through `InputConnection` |
| Fidelity banner, Info, placeholder box, loss warning | Verified |
| Ctrl+arrows by word, refused edits | The editor operations are verified, with injected refusals; **the Ctrl+arrow key events are not sent by any test** |
| Long document with range layout | Verified |
| Page stays above an open on-screen keyboard | Verified on both AVDs |
| Reflow view, view switch, zoom commands, Page view caret following | Verified |
| Pinch zoom | Verified with injected touch events, not fingers |
| Tablet ribbon | Drawn and not painted over; its Bold button is clicked by a test |
| Accessibility node and actions | Verified through the node API. **TalkBack not run** |
| Forward Delete, unshifted arrows, page movement | Not verified on device |
| Touch caret placement and drag | Not verified on device (JVM geometry tests only) |
| Focus order, high contrast, large text, rotation, window resize | Not verified |

## Known defects and gaps

- A screenshot of `8445422` (`tablet-17-save-failed.png` in `cde5f60`) has the keyboard over the error's OK button.
  Whether it stayed there was never checked, and it did not recur reliably on the wiped tablet.
- In Reflow view a wider gap can show between two lines (`13-long-document-end.png`, lines 287 and 288), probably the
  unfilled end of one of the core's pages.
- Page view on a phone is either small (the whole width) or needs sideways panning.
- The view and zoom chosen are forgotten when the process ends. Ctrl with + or - does not zoom, because the command
  registry assigns zoom no shortcut.
- Opening in Reflow view lays the document out twice or more: at its own width, then at the window's. Rotation and
  zoom commit re-lay out on the main thread.
- On the tablet with the on-screen keyboard open, title bar, ribbon and keyboard leave about a quarter of the screen
  for the page.
- Info lists the report in the core's own codes (`w:tbl`, `placeholder-rendered`).
- Composition is minimal: the composing text is in the document (one undo step per word), a cursor position other than
  the end is not honoured, and cancelling an empty composition can leave a redo entry.
- No selection handles, magnifier or context menu.
- A save is not atomic (see Saving and recovery): after a kill mid-write the file is damaged until the app is next
  started and the question answered. Another app reading it meanwhile sees the damage.
- A provider that publishes a write later than the read-back would be reported as a failed save and have the old
  content written back. One that grants no persistable permission leaves only "save to another file" after a restart.
- A recovered document has no link to its file, and content already dropped by a compaction snapshot is not listed in
  its report.
- The journal's base is written and synced on the main thread when a document is opened, and each edit is appended on
  it. Two windows of the app would share one journal.
- Swiping the app away does not prompt. The journal covers that case; it has not been tried with a swipe.
- The hardware Tab key moves focus and cannot type a tab. Clipboard is plain text. No print, find or replace.
- No shaping or bidirectional layout. No per-character bounds for accessibility services.
- After a core trap the app makes no further core calls. Edits committed before it are in the journal.
- Every edit still reads all paragraph texts from the core, so keystroke cost grows with document length even with
  range layout.
- Placeholders are in the accessibility tree only while near the viewport.
- A provider that ignores both cancellation and the closing of its stream keeps one background thread blocked until
  the process ends.
- Opening and saving run on the main thread. No CI workflow.
- `design/icons/PROVENANCE.md` was created on this branch; other shell branches may create it too.
