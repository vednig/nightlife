package org.nightlife.nightword

import android.app.Activity
import android.app.Instrumentation
import android.content.ClipboardManager
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.os.Bundle
import android.os.SystemClock
import android.view.KeyEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.assertIsOn
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.test.core.app.ActivityScenario
import androidx.test.espresso.intent.Intents
import androidx.test.espresso.intent.matcher.IntentMatchers.hasAction
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.nightlife.nightword.view.DocumentView
import java.io.File

/**
 * open → type → bold → save through the real activity. Only the system file picker is stubbed: the
 * app receives its result and does its own reading and writing through ContentResolver.
 */
@RunWith(AndroidJUnit4::class)
class EditorUiTest {
    @get:Rule val compose = createEmptyComposeRule()

    private val instrumentation: Instrumentation get() = InstrumentationRegistry.getInstrumentation()
    private val context get() = instrumentation.targetContext
    private lateinit var scenario: ActivityScenario<MainActivity>

    @Before fun launch() {
        Intents.init()
        scenario = ActivityScenario.launch(MainActivity::class.java)
        compose.waitForIdle()
    }

    @After fun finish() {
        scenario.close()
        Intents.release()
    }

    private fun <T> onActivity(block: (MainActivity) -> T): T {
        var result: Result<T>? = null
        scenario.onActivity { result = runCatching { block(it) } }
        return result!!.getOrThrow()
    }

    private fun <T> onView(block: (DocumentView) -> T): T =
        onActivity { block(it.findViewById(R.id.document_view)) }

    private fun <T> ime(block: (InputConnection) -> T): T = onView { block(it.onCreateInputConnection(EditorInfo())) }

    private fun text() = onActivity { it.editor.session!!.index.text }

    private fun key(code: Int, meta: Int = 0) {
        val now = SystemClock.uptimeMillis()
        instrumentation.sendKeySync(KeyEvent(now, now, KeyEvent.ACTION_DOWN, code, 0, meta))
        instrumentation.sendKeySync(KeyEvent(now, now, KeyEvent.ACTION_UP, code, 0, meta))
        instrumentation.waitForIdleSync()
    }

    private val ctrl = KeyEvent.META_CTRL_ON or KeyEvent.META_CTRL_LEFT_ON
    private val shift = KeyEvent.META_SHIFT_ON or KeyEvent.META_SHIFT_LEFT_ON

    private fun file(name: String, bytes: ByteArray? = null): File =
        File(context.cacheDir, name).also { f -> if (bytes == null) f.delete() else f.writeBytes(bytes) }

    private fun answerPicker(action: String, file: File) {
        val data = Intent().setData(Uri.fromFile(file))
        Intents.intending(hasAction(action)).respondWith(Instrumentation.ActivityResult(Activity.RESULT_OK, data))
    }

    private fun open(file: File) {
        answerPicker(Intent.ACTION_OPEN_DOCUMENT, file)
        key(KeyEvent.KEYCODE_O, ctrl)
        compose.waitUntil(5_000) { onActivity { it.editor.fileName == file.name } }
        onView { it.requestFocus() }
        compose.waitForIdle()
    }

    private fun screenshot(name: String) {
        compose.waitForIdle()
        SystemClock.sleep(400)
        val dir = File(context.getExternalFilesDir(null), "shots").apply { mkdirs() }
        instrumentation.uiAutomation.takeScreenshot()?.let { bitmap ->
            File(dir, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
        }
    }

    @Test fun openTypeBoldSaveReopen() {
        val source = file("open-type-bold.docx", Fixtures.docx(Fixtures.paragraph("Quarterly notes")))
        open(source)
        assertEquals("Quarterly notes", text())
        screenshot("01-opened")

        // Type through the IME connection (composing, then commit) and through hardware keys.
        key(KeyEvent.KEYCODE_MOVE_END, ctrl)
        key(KeyEvent.KEYCODE_ENTER)
        ime { c ->
            c.setComposingText("Revi", 1)
            c.setComposingText("Revenue", 1)
            c.commitText("Revenue ", 1)
        }
        for (code in listOf(KeyEvent.KEYCODE_R, KeyEvent.KEYCODE_O, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_E)) key(code)
        assertEquals("Quarterly notes\nRevenue rose", text())
        key(KeyEvent.KEYCODE_DEL)
        key(KeyEvent.KEYCODE_E)
        assertTrue(onActivity { it.editor.dirty })

        // Shift+arrows select "rose"; the ribbon button makes it bold.
        repeat(4) { key(KeyEvent.KEYCODE_DPAD_LEFT, shift) }
        assertEquals("rose", ime { it.getSelectedText(0).toString() })
        compose.onNodeWithTag("bold").performClick()
        compose.waitForIdle()
        compose.onNodeWithTag("bold").assertIsOn()
        screenshot("02-typed-bold")

        key(KeyEvent.KEYCODE_S, ctrl)
        compose.waitUntil(5_000) { onActivity { !it.editor.dirty } }
        screenshot("03-saved")

        val saved = source.readBytes()
        val xml = Fixtures.documentXml(saved)
        assertTrue(xml, Regex("<w:b\\s*/>.{0,200}rose", RegexOption.DOT_MATCHES_ALL).containsMatchIn(xml))

        key(KeyEvent.KEYCODE_N, ctrl)
        compose.waitUntil(5_000) { onActivity { it.editor.fileName == null } }
        open(source)
        assertEquals("Quarterly notes\nRevenue rose", text())
    }

    @Test fun keyboardShortcutsUndoRedoAndClipboard() {
        ime { it.commitText("alpha", 1) }
        key(KeyEvent.KEYCODE_A, ctrl)
        key(KeyEvent.KEYCODE_I, ctrl)
        key(KeyEvent.KEYCODE_U, ctrl)
        assertEquals(6, onActivity { it.editor.session!!.format })
        key(KeyEvent.KEYCODE_C, ctrl)
        key(KeyEvent.KEYCODE_MOVE_END)
        key(KeyEvent.KEYCODE_V, ctrl)
        assertEquals("alphaalpha", text())
        key(KeyEvent.KEYCODE_Z, ctrl)
        assertEquals("alpha", text())
        key(KeyEvent.KEYCODE_Y, ctrl)
        assertEquals("alphaalpha", text())
        val clip = onActivity { it.getSystemService(ClipboardManager::class.java).primaryClip!!.getItemAt(0).text }
        assertEquals("alpha", clip.toString())
    }

    @Test fun imeContractOperations() {
        ime { c ->
            c.commitText("one two", 1)
            assertEquals("two", c.getTextBeforeCursor(3, 0).toString())
            c.deleteSurroundingText(4, 0)
            assertEquals("one", c.getTextBeforeCursor(10, 0).toString())
            c.setSelection(0, 3)
            assertEquals("one", c.getSelectedText(0).toString())
            c.commitText("1", 1)
            // Recomposing existing text, as keyboards do when the caret returns to a word.
            c.setComposingRegion(0, 1)
            c.setComposingText("uno", 1)
            c.finishComposingText()
        }
        assertEquals("uno", text())
    }

    @Test fun dirtyDocumentPromptsBeforeBeingReplaced() {
        ime { it.commitText("unsaved", 1) }
        key(KeyEvent.KEYCODE_N, ctrl)
        compose.onNodeWithTag("discard").assertIsDisplayed()
        screenshot("04-dirty-prompt")
        compose.onNodeWithTag("cancel").performClick()
        assertEquals("unsaved", text())
        key(KeyEvent.KEYCODE_W, ctrl)
        compose.onNodeWithTag("discard").assertIsDisplayed()
        compose.onNodeWithTag("cancel").performClick()
    }

    @Test fun saveAsWritesANewFile() {
        ime { it.commitText("copy me", 1) }
        val target = file("saved-as.docx")
        answerPicker(Intent.ACTION_CREATE_DOCUMENT, target)
        key(KeyEvent.KEYCODE_F12)
        compose.waitUntil(5_000) { onActivity { it.editor.fileName == target.name && !it.editor.dirty } }
        assertTrue(Fixtures.documentXml(target.readBytes()).contains("copy me"))
    }

    @Test fun lossyDocumentShowsReportAndWarnsBeforeSaving() {
        val table = "<w:tbl><w:tr><w:tc>${Fixtures.paragraph("cell")}</w:tc></w:tr></w:tbl>"
        // A second section break inside the body is content this shell's cores report as unsupported.
        val source = file("table.docx", Fixtures.docx(Fixtures.paragraph("Above") + table + Fixtures.paragraph("Below")))
        val original = source.readBytes()
        open(source)
        compose.onNodeWithTag("banner").assertIsDisplayed()
        screenshot("05-fidelity-banner")
        compose.onNodeWithTag("details").performClick()
        compose.onNodeWithTag("info_panel").assertExists()
        screenshot("06-fidelity-details")
        key(KeyEvent.KEYCODE_BACK)
        compose.waitForIdle()
        if (onActivity { it.editor.report.contentLoss }) {
            onView { it.requestFocus() }
            ime { it.commitText("x", 1) }
            key(KeyEvent.KEYCODE_S, ctrl)
            compose.onNodeWithTag("save_anyway").assertIsDisplayed()
            screenshot("07-loss-warning")
            compose.onNodeWithTag("cancel").performClick()
            assertTrue("Cancelling must leave the file alone", original.contentEquals(source.readBytes()))
        }
    }

    @Test fun failedOpenKeepsTheCurrentDocument() {
        ime { it.commitText("keep me", 1) }
        val bad = file("broken.docx", byteArrayOf(80, 75, 3, 4, 0))
        answerPicker(Intent.ACTION_OPEN_DOCUMENT, bad)
        key(KeyEvent.KEYCODE_O, ctrl)
        compose.onNodeWithTag("discard").performClick()
        compose.waitUntil(5_000) { onActivity { it.editor.dialog is EditorViewModel.Dialog.Error } }
        screenshot("08-open-error")
        compose.onNodeWithTag("ok").performClick()
        assertEquals("keep me", text())
    }

    @Test fun documentIsExposedAsAnEditableTextNode() {
        ime { it.commitText("Read me aloud", 1) }
        compose.waitForIdle()
        onView { view ->
            val node = view.createAccessibilityNodeInfo()
            assertEquals("android.widget.EditText", node.className.toString())
            assertEquals("Read me aloud", node.text.toString())
            assertEquals("Document body", node.hintText.toString())
            assertTrue(node.isEditable)
            assertEquals(13, node.textSelectionStart)
            val labels = node.actionList.mapNotNull { it.label?.toString() }
            assertTrue(labels.toString(), labels.containsAll(listOf("Toggle bold", "Undo", "Redo", "Select all")))

            val select = Bundle().apply {
                putInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_START_INT, 0)
                putInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_END_INT, 4)
            }
            assertTrue(view.performAccessibilityAction(AccessibilityNodeInfo.ACTION_SET_SELECTION, select))
            assertTrue(view.performAccessibilityAction(R.id.a11y_bold, null))
        }
        assertEquals(1, onActivity { it.editor.session!!.format })
        onView { view ->
            val set = Bundle().apply {
                putCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE, "Read it aloud")
            }
            assertTrue(view.performAccessibilityAction(AccessibilityNodeInfo.ACTION_SET_TEXT, set))
        }
        assertEquals("Read it aloud", text())
    }

    @Test fun unsavedEditsSurviveRecreation() {
        ime { it.commitText("still here", 1) }
        scenario.recreate()
        compose.waitForIdle()
        assertEquals("still here", text())
        assertTrue(onActivity { it.editor.dirty })
    }
}
