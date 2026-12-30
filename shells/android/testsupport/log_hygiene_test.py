#!/usr/bin/env python3
"""python3 -I testsupport/log_hygiene_test.py. Every secret-shaped value here is made up."""
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import log_hygiene  # noqa: E402


def line(pid, tag, message, level="I"):
    return f"12-30 10:00:00.000  {pid}  {pid} {level} {tag}: {message}"


KEPT = [
    line(600, "ActivityManager", "Start proc 4242:org.nightlife.nightword/u0a1 for test"),
    line(4242, "TestRunner", "started: openTypeBoldSaveReopen(org.nightlife.nightword.EditorUiTest)"),
    line(4242, "NightWord", "Save failed: org.nightlife.nightword.files.SaveFailed", "W"),
    line(4242, "NightWord", "    at org.nightlife.nightword.files.SaveJournal.save(SaveJournal.kt:74)", "W"),
    line(4242, "ImeTracker", "org.nightlife.nightword:0a1b2c3d: onRequestHide at ORIGIN_CLIENT reason HIDE_SOFT_INPUT"),
]
DROPPED = [
    "--------- beginning of main",
    line(600, "ActivityManager", "Start proc 4243:com.example.other/u0a2 for service"),
    line(700, "SyncManager", "account jane@example.com token=abc123"),
    line(700, "ImeTracker", "system_server:0a1b2c3d: onShown"),
    line(4242, "OtherLibrary", "something from the app's process with another tag"),
]
# Made-up values, one for each kind that must never be committed.
SECRETS = {
    "uri": "opened content://com.example.provider/document/17",
    "account": "signed in as jane.doe@example.com",
    "credential": "password=hunter2hunter",
    "path": "read /storage/emulated/0/Download/diary.docx",
    "object id": "Window{1a2b3c4 u0 x}",
    "token": "value Zx9aQ4mN7pLk2VbT8rWc5YhJ3dFs",
    "document text": "Timed out waiting; text=<my diary>",
    "document xml": "<w:p><w:r><w:t>my diary</w:t></w:r></w:p>",
}


class LogHygieneTest(unittest.TestCase):
    def check(self, lines, name="logcat.txt"):
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory, name)
            path.write_text("\n".join(lines) + "\n", encoding="utf-8")
            return list(log_hygiene.findings(path))

    def test_only_allowlisted_lines_survive(self):
        kept = log_hygiene.sanitize(KEPT + DROPPED)
        self.assertEqual(len(KEPT), len(kept))
        self.assertNotIn("example", "\n".join(kept))
        self.assertIn("onRequestHide at ORIGIN_CLIENT reason HIDE_SOFT_INPUT", kept[-1])
        self.assertEqual([], self.check(kept))

    def test_every_line_outside_the_allowlist_is_found(self):
        for dropped in DROPPED:
            self.assertEqual([(len(KEPT) + 1, "line outside the allowlist")],
                             self.check(log_hygiene.sanitize(KEPT) + [dropped]), dropped)

    def test_every_kind_of_value_is_found_and_redacted(self):
        for rule, message in SECRETS.items():
            for name, raw in (("logcat.txt", line(4242, "NightWord", message)), ("instr.log", message)):
                found = self.check([KEPT[1], raw] if name == "logcat.txt" else [raw], name)
                self.assertIn(rule, [kind for _, kind in found], f"{rule} in {name}")
            clean = log_hygiene.redact(message)
            self.assertEqual(clean, log_hygiene.redact(clean), rule)
            self.assertEqual([], self.check([clean], "instr.log"), rule)
            for secret in ("jane", "hunter2", "diary", "1a2b3c4", "Zx9aQ4mN", "com.example.provider"):
                self.assertNotIn(secret, clean, rule)

    def test_what_a_report_needs_is_left_alone(self):
        for message in (
            "free_kib=4518000",
            "androidTest results, commit 1f67a66, core commit 727bce5",
            "libnightlife_core.so SHA-256 4be92ac06b40a8ba1b4da07fcccc29a53f2f26d76a28fe825b723ffd0bf8f3a2",
            "java.lang.AssertionError: expected:<6> but was:<0>",
            "INSTRUMENTATION_STATUS: class=org.nightlife.nightword.EditorUiTest",
            "\tat androidx.compose.ui.test.junit4.AndroidComposeTestRule$apply$testWithDisposal$1.evaluate(Unknown Source:8)",
        ):
            self.assertEqual(message, log_hygiene.redact(message))


if __name__ == "__main__":
    unittest.main()
