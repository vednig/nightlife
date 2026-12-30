package org.nightlife.nightword

import android.accessibilityservice.AccessibilityServiceInfo
import android.app.Activity
import android.app.Instrumentation
import android.content.ClipboardManager
import android.content.Intent
import android.graphics.Bitmap
import android.graphics.Rect
import android.net.Uri
import android.os.Bundle
import android.os.SystemClock
import android.view.InputDevice
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.view.accessibility.AccessibilityNodeProvider
import android.view.accessibility.AccessibilityWindowInfo
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager
import androidx.compose.ui.test.assertHasClickAction
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.assertIsFocused
import androidx.compose.ui.test.assertIsOn
import androidx.compose.ui.test.assertTextEquals
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.test.core.app.ActivityScenario
import androidx.test.espresso.intent.Intents
import androidx.test.espresso.intent.matcher.IntentMatchers.hasAction
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.nightlife.nightword.files.SaveTarget
import org.nightlife.nightword.view.DocumentView
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.util.concurrent.CopyOnWriteArrayList

/**
 * open → type → bold → save through the real activity. Only the system file picker is stubbed: the
 * app receives its result and does its own reading and writing through ContentResolver.
 */
@RunWith(AndroidJUnit4::class)
class EditorUiTest {
    private companion object {
        const val TIMEOUT = 20_000L
    }

    @get:Rule val compose = createEmptyComposeRule()

    private val instrumentation: Instrumentation get() = InstrumentationRegistry.getInstrumentation()
    private val context get() = instrumentation.targetContext
    private lateinit var scenario: ActivityScenario<MainActivity>

    @Before fun launch() {
        Intents.init()
        // What an earlier run left would put a recovery prompt in front of the test.
        File(context.filesDir, "draft").deleteRecursively()
        File(context.filesDir, "save").deleteRecursively()
        scenario = ActivityScenario.launch(MainActivity::class.java)
        compose.waitForIdle()
    }

    @After fun finish() {
        // A loaded emulator can time out while closing; that must not poison the next test.
        try {
            scenario.close()
        } finally {
            Intents.release()
        }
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

    /**
     * Hardware keys pass through the soft keyboard first, which may consume them and type through the
     * InputConnection later, so effects are awaited rather than read at once.
     */
    private fun await(what: String, condition: () -> Boolean) {
        val deadline = SystemClock.uptimeMillis() + TIMEOUT
        while (!condition()) {
            assertTrue("Timed out waiting for $what; text=<${text()}>", SystemClock.uptimeMillis() < deadline)
            SystemClock.sleep(50)
        }
    }

    private fun awaitText(expected: String) = await("text <$expected>") { text() == expected }

    /** Focus arrives a moment after the dialog's window does. */
    private fun awaitFocused(tag: String) = compose.waitUntil(TIMEOUT) {
        runCatching { compose.onNodeWithTag(tag).assertIsFocused() }.isSuccess
    }

    /** A dialog is its own window: keys sent before it has gone would go to it. */
    private fun cancelDialog() {
        compose.onNodeWithTag("cancel").performClick()
        compose.waitForIdle()
        await("window focus") { onActivity { it.hasWindowFocus() } }
    }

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
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.fileName == file.name } }
        onView { it.requestFocus() }
        awaitPageReady()
    }

    /** A key sent before the page holds the new document and is served by input can be lost. */
    private fun awaitPageReady() {
        compose.waitForIdle()
        await("the page to be ready for input") {
            onActivity { activity ->
                val view = activity.findViewById<DocumentView>(R.id.document_view)
                view.session === activity.editor.session && view.isFocused && view.hasWindowFocus() &&
                    !view.isLayoutRequested &&
                    activity.getSystemService(InputMethodManager::class.java).isActive(view)
            }
        }
        instrumentation.waitForIdleSync()
    }

    private fun caretIsOnScreen() = onView { view ->
        val session = view.session!!
        val x = view.pageLeft + session.geometry.caret(session.caret).x * view.pageScale
        x >= 0 && x <= view.width
    }

    private fun showPageView() {
        if (onView { it.reflow }) {
            compose.onNodeWithTag("view_mode").performClick()
            compose.waitForIdle()
        }
    }

    /** Two fingers on a horizontal line through the middle of the page, moving from [from] to [to] apart. */
    private fun pinch(from: Float, to: Float) = onView { view ->
        val start = SystemClock.uptimeMillis()
        var time = start
        val pointers = Array(2) { MotionEvent.PointerProperties().apply { id = it; toolType = MotionEvent.TOOL_TYPE_FINGER } }
        fun send(action: Int, count: Int, span: Float) {
            val coords = Array(count) {
                MotionEvent.PointerCoords().apply {
                    x = view.width / 2f + (if (it == 0) -span else span) / 2
                    y = view.height / 2f
                    pressure = 1f
                    size = 1f
                }
            }
            val event = MotionEvent.obtain(
                start, time, action, count, pointers, coords, 0, 0, 1f, 1f, 0, 0, InputDevice.SOURCE_TOUCHSCREEN, 0,
            )
            view.dispatchTouchEvent(event)
            event.recycle()
            time += 16
        }
        val second = 1 shl MotionEvent.ACTION_POINTER_INDEX_SHIFT
        send(MotionEvent.ACTION_DOWN, 1, from)
        send(MotionEvent.ACTION_POINTER_DOWN or second, 2, from)
        for (step in 1..10) send(MotionEvent.ACTION_MOVE, 2, from + (to - from) * step / 10)
        send(MotionEvent.ACTION_POINTER_UP or second, 2, to)
        send(MotionEvent.ACTION_UP, 1, to)
    }

    private fun screenshot(name: String) {
        compose.waitForIdle()
        SystemClock.sleep(400)
        val dir = File(context.getExternalFilesDir(null), "shots").apply { mkdirs() }
        instrumentation.uiAutomation.takeScreenshot()?.let { bitmap ->
            File(dir, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
        }
    }

    /**
     * Semantics say "displayed" even when a sibling paints over a node, so look at the pixels: a control
     * with a label or an icon is never one flat colour.
     */
    private fun assertPainted(tag: String) {
        compose.waitForIdle()
        SystemClock.sleep(400)
        val bounds = compose.onNodeWithTag(tag).fetchSemanticsNode().boundsInWindow
        val shot = instrumentation.uiAutomation.takeScreenshot()
        val colors = HashSet<Int>()
        for (x in bounds.left.toInt() until bounds.right.toInt() step 2) {
            for (y in bounds.top.toInt() until bounds.bottom.toInt() step 2) colors += shot.getPixel(x, y)
        }
        assertTrue("<$tag> is painted over: ${colors.size} colour(s) in $bounds", colors.size > 1)
    }

    /** The soft keyboard's window on the screen, or null while there is none. */
    private fun keyboardBounds(): Rect? = instrumentation.uiAutomation.windows
        .firstOrNull { it.type == AccessibilityWindowInfo.TYPE_INPUT_METHOD }
        ?.let { window -> Rect().also(window::getBoundsInScreen) }

    private fun showKeyboard() {
        val automation = instrumentation.uiAutomation
        automation.serviceInfo = automation.serviceInfo.apply {
            flags = flags or AccessibilityServiceInfo.FLAG_RETRIEVE_INTERACTIVE_WINDOWS
        }
        await("the keyboard to open") {
            onView { it.showKeyboard() }
            SystemClock.sleep(200)
            keyboardBounds() != null
        }
    }

    /** Compose draws a dialog only while the test keeps in step with it, so each look waits for that first. */
    private fun awaitKeyboardGone() = await("the keyboard to be put away") {
        compose.waitForIdle()
        keyboardBounds() == null
    }

    /**
     * The app's own requests to put the keyboard away, as they are made. Android hides it for some dialogs
     * by itself, so a keyboard that is gone does not show that the app did anything.
     */
    private fun watchKeyboardRequests(): MutableList<EditorViewModel.KeyboardRequest> {
        val seen = CopyOnWriteArrayList<EditorViewModel.KeyboardRequest>()
        onActivity {
            it.editor.putKeyboardAway = { from, hide ->
                seen.add(from)
                hide()
            }
        }
        return seen
    }

    /** One request from the page's window and one from the dialog's or sheet's own. */
    private fun assertAppPutTheKeyboardAway(seen: List<EditorViewModel.KeyboardRequest>) {
        val wanted = EditorViewModel.KeyboardRequest.entries
        // Where they never come, the assertion below says which are missing.
        runCatching { compose.waitUntil(TIMEOUT) { seen.containsAll(wanted) } }
        assertTrue("The app did not ask for the keyboard to be put away from all of $wanted, only $seen",
            seen.containsAll(wanted))
    }

    /** [tags] are on the screen and no part of the keyboard is over them. */
    private fun assertClearOfKeyboard(vararg tags: String) {
        compose.waitForIdle()
        val keyboard = keyboardBounds()
        for (tag in tags) {
            compose.onNodeWithTag(tag).assertIsDisplayed()
            val node = compose.onNodeWithTag(tag).fetchSemanticsNode()
            val at = node.positionOnScreen
            val button = Rect(at.x.toInt(), at.y.toInt(), at.x.toInt() + node.size.width, at.y.toInt() + node.size.height)
            assertTrue("<$tag> has no area", !button.isEmpty)
            assertTrue("<$tag> at $button is under the keyboard at $keyboard",
                keyboard == null || !Rect.intersects(button, keyboard))
        }
    }

    /**
     * A finger on the middle of [tag]. Compose's own click is handed to the dialog's window directly, so
     * only a touch sent through the system shows that nothing, a keyboard included, is in the way.
     */
    private fun tapOnScreen(tag: String) {
        compose.waitForIdle()
        compose.onNodeWithTag(tag).assertIsDisplayed().assertHasClickAction()
        val node = compose.onNodeWithTag(tag).fetchSemanticsNode()
        val x = node.positionOnScreen.x + node.size.width / 2f
        val y = node.positionOnScreen.y + node.size.height / 2f
        val start = SystemClock.uptimeMillis()
        for (action in listOf(MotionEvent.ACTION_DOWN, MotionEvent.ACTION_UP)) {
            val event = MotionEvent.obtain(start, SystemClock.uptimeMillis(), action, x, y, 0)
            event.source = InputDevice.SOURCE_TOUCHSCREEN
            assertTrue("The system refused the touch", instrumentation.uiAutomation.injectInputEvent(event, true))
            event.recycle()
        }
    }

    /**
     * The next save's provider takes half of the new bytes and dies; putting the old ones back works.
     * Returns how many times the file has been written since.
     */
    private fun failNextSave(): () -> Int {
        var writes = 0
        onActivity { activity ->
            val real = activity.editor.targetFor
            activity.editor.targetFor = { uri ->
                val target = real(uri)
                object : SaveTarget by target {
                    override fun overwrite(content: InputStream) {
                        if (writes++ > 0) return target.overwrite(content)
                        val bytes = content.readBytes()
                        target.overwrite(bytes.copyOf(bytes.size / 2).inputStream())
                        throw IOException("provider stopped")
                    }
                }
            }
        }
        return { writes }
    }

    @Test fun openTypeBoldSaveReopen() {
        val source = file("open-type-bold.docx", Fixtures.docx(Fixtures.paragraph("Quarterly notes")))
        open(source)
        assertEquals("Quarterly notes", text())
        screenshot("01-opened")

        // Type through the IME connection (composing, then commit) and through hardware keys.
        key(KeyEvent.KEYCODE_MOVE_END, ctrl)
        key(KeyEvent.KEYCODE_ENTER)
        // The key passes through the soft keyboard; wait, or the text below can overtake it.
        awaitText("Quarterly notes\n")
        ime { c ->
            c.setComposingText("Revi", 1)
            c.setComposingText("Revenue", 1)
            c.commitText("Revenue ", 1)
        }
        for (code in listOf(KeyEvent.KEYCODE_R, KeyEvent.KEYCODE_O, KeyEvent.KEYCODE_S, KeyEvent.KEYCODE_E)) key(code)
        awaitText("Quarterly notes\nRevenue rose")
        key(KeyEvent.KEYCODE_DEL)
        awaitText("Quarterly notes\nRevenue ros")
        key(KeyEvent.KEYCODE_E)
        awaitText("Quarterly notes\nRevenue rose")
        assertTrue(onActivity { it.editor.dirty })

        // Shift+arrows select "rose"; the ribbon button makes it bold.
        repeat(4) { key(KeyEvent.KEYCODE_DPAD_LEFT, shift) }
        await("'rose' selected") { ime { it.getSelectedText(0)?.toString() } == "rose" }
        compose.onNodeWithTag("bold").performClick()
        compose.waitForIdle()
        compose.onNodeWithTag("bold").assertIsOn()
        // With the keyboard up the page still has a useful share of the window.
        val page = compose.onNodeWithTag("document").fetchSemanticsNode().boundsInWindow.height
        val window = onActivity { it.window.decorView.height }
        assertTrue("The page is $page px of a $window px window", page > window / 4)
        screenshot("02-typed-bold")

        key(KeyEvent.KEYCODE_S, ctrl)
        compose.waitUntil(TIMEOUT) { onActivity { !it.editor.dirty } }
        screenshot("03-saved")

        val saved = source.readBytes()
        val xml = Fixtures.documentXml(saved)
        assertTrue(xml, Regex("<w:b\\s*/>.{0,200}rose", RegexOption.DOT_MATCHES_ALL).containsMatchIn(xml))

        key(KeyEvent.KEYCODE_N, ctrl)
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.fileName == null } }
        open(source)
        assertEquals("Quarterly notes\nRevenue rose", text())
    }

    @Test fun aLongDocumentFollowsTheCaretFromEndToEnd() {
        val body = (0 until 300).joinToString("") { Fixtures.paragraph("line $it") }
        open(file("long.docx", Fixtures.docx(body)))
        fun caretIsHeldIn(para: Int) = onView { view ->
            val session = view.session!!
            session.caret.para == para && session.geometry.covers(session.caret)
        }
        key(KeyEvent.KEYCODE_MOVE_END, ctrl)
        try {
            await("the caret on the last line") { caretIsHeldIn(299) }
        } catch (e: AssertionError) {
            val state = onView { v -> "para=${v.session!!.caret.para} held=${v.session!!.geometry.covers(v.session!!.caret)} focused=${v.isFocused} window=${v.hasWindowFocus()} height=${v.height}" }
            throw AssertionError("DIAG $state", e)
        }
        ime { it.commitText("!", 1) }
        assertTrue(text().endsWith("line 299!"))
        screenshot("13-long-document-end")
        key(KeyEvent.KEYCODE_MOVE_HOME, ctrl)
        await("the caret on the first line") { caretIsHeldIn(0) }
    }

    @Test fun theCaretStaysInViewAlongALineWiderThanTheWindow() {
        val line = "word ".repeat(16) + "end"
        open(file("wide.docx", Fixtures.docx(Fixtures.paragraph(line))))
        showPageView()
        onView { view ->
            repeat(4) { view.zoomIn() }
            view.scrollToCaret()
        }
        assertTrue("The caret starts out of view", caretIsOnScreen())
        key(KeyEvent.KEYCODE_MOVE_END)
        await("the caret at the end of the line") { onView { it.session!!.caret.byte > 0 } }
        assertTrue("The caret at the line end is out of view", caretIsOnScreen())
        key(KeyEvent.KEYCODE_MOVE_HOME)
        await("the caret back at the start") { onView { it.session!!.caret.byte == 0 } }
        assertTrue("The caret at the line start is out of view", caretIsOnScreen())
    }

    @Test fun pinchingZoomsAndSoDoTheZoomCommands() {
        open(file("zoom.docx", Fixtures.docx(Fixtures.paragraph("Zoom me"))))
        showPageView()
        val width = onView { it.width.toFloat() }
        val readable = onView { it.pageScale }
        pinch(from = width * 0.45f, to = width * 0.9f)
        assertTrue("Pinching out did not zoom in", onView { it.pageScale } > readable * 1.3f)
        compose.onNodeWithTag("file").performClick()
        compose.onNodeWithTag("zoom_fit").performScrollTo().performClick()
        compose.waitForIdle()
        assertTrue("Fit page leaves the left edge out", onView { it.pageLeft } >= 0f)
        assertTrue("Fit page leaves the right edge out", onView { it.pageLeft + 612_000 * it.pageScale } <= width)
        compose.onNodeWithTag("file").performClick()
        compose.onNodeWithTag("zoom_reset").performScrollTo().performClick()
        compose.waitForIdle()
        assertEquals(readable, onView { it.pageScale }, readable / 100)
    }

    @Test fun reflowAndPageViewsAreOneTapApart() {
        open(file("reflow.docx", Fixtures.docx(Fixtures.paragraph("A sentence that is long enough to wrap. ".repeat(12)))))
        val phone = context.resources.configuration.smallestScreenWidthDp < 600
        assertEquals("Reflow is the default on phones only", phone, onView { it.reflow })
        fun checkAndShoot() {
            compose.waitForIdle()
            val reflow = onView { it.reflow }
            compose.onNodeWithTag("view_mode").assertTextEquals(if (reflow) "View: Reflow" else "View: Page")
            val (left, right, width) = onView { view ->
                val list = view.session!!.geometry.list
                val from = if (reflow) list.margin else 0
                val to = if (reflow) list.pageWidth - list.marginRight else list.pageWidth
                Triple(view.pageLeft + from * view.pageScale, view.pageLeft + to * view.pageScale, view.width)
            }
            // Reflow frames the text column. Page view starts with the whole page on a phone and
            // centred on a tablet: in both, nothing is cut off.
            assertTrue("$left..$right in $width", left >= -1f && right <= width + 1f)
            if (!reflow) assertEquals(612_000, onView { it.session!!.geometry.list.pageWidth })
            screenshot(if (reflow) "14-reflow" else "15-page-view")
        }
        checkAndShoot()
        compose.onNodeWithTag("view_mode").performClick()
        checkAndShoot()
    }

    @Test fun hardwareKeyboardTypesWithoutTouchingThePageFirst() {
        await("the page to take focus") { onView { it.isFocused } }
        for (code in listOf(KeyEvent.KEYCODE_H, KeyEvent.KEYCODE_I)) key(code)
        await("typed text") { text().equals("hi", ignoreCase = true) }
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
        awaitText("alphaalpha")
        key(KeyEvent.KEYCODE_Z, ctrl)
        awaitText("alpha")
        key(KeyEvent.KEYCODE_Y, ctrl)
        awaitText("alphaalpha")
        val clip = onActivity { it.getSystemService(ClipboardManager::class.java).primaryClip!!.getItemAt(0).text }
        assertEquals("alpha", clip.toString())
        // Cut deletes only after reading the clipboard back, so this needs the real one to allow that.
        key(KeyEvent.KEYCODE_A, ctrl)
        key(KeyEvent.KEYCODE_X, ctrl)
        awaitText("")
        key(KeyEvent.KEYCODE_V, ctrl)
        awaitText("alphaalpha")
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
        await("the unsaved-changes prompt") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Dirty } }
        compose.waitForIdle()
        compose.onNodeWithTag("discard").assertIsDisplayed()
        awaitFocused("dirty_save")
        screenshot("04-dirty-prompt")
        cancelDialog()
        assertEquals("unsaved", text())
        key(KeyEvent.KEYCODE_W, ctrl)
        await("the prompt on close") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Dirty } }
        compose.waitForIdle()
        compose.onNodeWithTag("discard").assertIsDisplayed()
        cancelDialog()
    }

    @Test fun saveAsWritesANewFile() {
        ime { it.commitText("copy me", 1) }
        // The system picker creates the document, empty, before the app writes it.
        val target = file("saved-as.docx", ByteArray(0))
        answerPicker(Intent.ACTION_CREATE_DOCUMENT, target)
        key(KeyEvent.KEYCODE_F12)
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.fileName == target.name && !it.editor.dirty } }
        assertTrue(Fixtures.documentXml(target.readBytes()).contains("copy me"))
    }

    @Test fun unsupportedContentShowsTheBannerAndReport() {
        val table = "<w:tbl><w:tr><w:tc>${Fixtures.paragraph("cell")}</w:tc></w:tr></w:tbl>"
        val source = file("table.docx", Fixtures.docx(Fixtures.paragraph("Above") + table + Fixtures.paragraph("Below")))
        open(source)
        compose.onNodeWithTag("banner").assertIsDisplayed()
        assertPainted("banner")
        // The table is not laid out, so it must appear as a labelled box that accessibility can reach.
        onView { view ->
            val block = view.session!!.geometry.list.blocks.single()
            assertTrue(block.label, block.label.contains("Table"))
            val provider = view.accessibilityNodeProvider!!
            val host = provider.createAccessibilityNodeInfo(AccessibilityNodeProvider.HOST_VIEW_ID)!!
            assertEquals(1, host.childCount)
            assertEquals(block.label, provider.createAccessibilityNodeInfo(block.y)!!.contentDescription.toString())
        }
        screenshot("05-fidelity-banner")
        compose.onNodeWithTag("details").performClick()
        compose.onNodeWithTag("info_panel").assertExists()
        screenshot("06-fidelity-details")
    }

    @Test fun editThatCostsContentWarnsBeforeSaving() {
        assumeTrue("The test double does not model signatures", !BuildConfig.USING_FAKE_CORE)
        val source = file("signed.docx", Fixtures.docx(Fixtures.paragraph("Signed"), signed = true))
        val original = source.readBytes()
        open(source)
        ime { it.commitText("x", 1) }
        // As after a tap, when buttons take no focus until something leaves touch mode.
        instrumentation.setInTouchMode(true)
        key(KeyEvent.KEYCODE_S, ctrl)
        await("the loss warning") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Loss } }
        compose.waitForIdle()
        compose.onNodeWithTag("save_anyway").assertIsDisplayed()
        awaitFocused("save_copy")
        screenshot("07-loss-warning")
        cancelDialog()
        assertTrue("Cancelling must leave the file alone", original.contentEquals(source.readBytes()))
        key(KeyEvent.KEYCODE_S, ctrl)
        compose.onNodeWithTag("save_anyway").performClick()
        compose.waitUntil(TIMEOUT) { onActivity { !it.editor.dirty } }
        assertTrue(Fixtures.documentXml(source.readBytes()).contains("Signed"))
    }

    @Test fun failedOpenKeepsTheCurrentDocument() {
        ime { it.commitText("keep me", 1) }
        val bad = file("broken.docx", byteArrayOf(80, 75, 3, 4, 0))
        answerPicker(Intent.ACTION_OPEN_DOCUMENT, bad)
        key(KeyEvent.KEYCODE_O, ctrl)
        compose.onNodeWithTag("discard").performClick()
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.dialog is EditorViewModel.Dialog.Error } }
        screenshot("08-open-error")
        compose.onNodeWithTag("ok").performClick()
        assertEquals("keep me", text())
    }

    @Test fun aSaveThatFailsPartWayLeavesTheFileAsItWasAndTheDocumentUnsaved() {
        val source = file("fails.docx", Fixtures.docx(Fixtures.paragraph("Original")))
        val original = source.readBytes()
        open(source)
        ime { it.commitText("Changed ", 1) }
        val writes = failNextSave()
        key(KeyEvent.KEYCODE_S, ctrl)
        await("the save error") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Error } }
        screenshot("17-save-failed")
        assertEquals("Written, then put back", 2, writes())
        assertEquals(
            "The file was not saved and is as it was before. Your changes are still open and unsaved. " +
                "Try again, or use Save As to choose another file.",
            onActivity { (it.editor.dialog as EditorViewModel.Dialog.Error).message },
        )
        assertTrue(original.contentEquals(source.readBytes()))
        assertTrue(onActivity { it.editor.dirty })
        compose.onNodeWithTag("ok").performClick()
        compose.waitForIdle()
        await("window focus") { onActivity { it.hasWindowFocus() } }
        key(KeyEvent.KEYCODE_S, ctrl)
        compose.waitUntil(TIMEOUT) { onActivity { !it.editor.dirty } }
        assertTrue(Fixtures.documentXml(source.readBytes()).contains("Changed"))
    }

    /**
     * Backspace at [caret] is an edit the core refuses: its [sentence] is on screen, and neither the
     * document nor the edit journal has changed. The journal is then shown to be the one in use.
     */
    private fun assertBackspaceRefused(source: File, caret: (String) -> Int, sentence: String, shot: String) {
        open(source)
        val journal = File(context.filesDir, "draft/journal")
        val text = text()
        val at = caret(text)
        ime { it.setSelection(at, at) }
        val journalled = journal.readBytes()

        key(KeyEvent.KEYCODE_DEL)
        await("the refusal") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Error } }
        compose.waitForIdle()
        compose.onNodeWithText(sentence).assertIsDisplayed()
        screenshot(shot)
        assertEquals(text, text())
        assertFalse(onActivity { it.editor.dirty })
        assertArrayEquals("The refused edit was journalled", journalled, journal.readBytes())

        tapOnScreen("ok")
        await("the dialog to close") { onActivity { it.editor.dialog == null } }
        compose.waitForIdle()
        await("window focus") { onActivity { it.hasWindowFocus() } }
        assertEquals(at to at, onView { it.session!!.selectionStart to it.session!!.selectionEnd })
        // The next edit, at the start of the document, is accepted and reaches the journal.
        ime { it.setSelection(0, 0) }
        ime { it.commitText("Now: ", 1) }
        awaitText("Now: $text")
        assertFalse(journalled.contentEquals(journal.readBytes()))
    }

    /** The start of the second paragraph, where Backspace would join it to the first. */
    @Test fun aCommitTheCoreRefusesIsSaidOnScreenAndNotJournalled() = assertBackspaceRefused(
        file("refused-commit.docx", Fixtures.refusedCommit()),
        { it.indexOf('\n') + 1 },
        "This change can't be saved correctly, so it was not made. Nothing was changed.",
        "20-refused-commit",
    )

    /** Inside the title that is bound to the file's data. */
    @Test fun textLinkedToOtherDataSaysSoOnScreenAndIsNotJournalled() = assertBackspaceRefused(
        file("content-controls.docx", Fixtures.contentControls()),
        { it.indexOf("Old Title") + 3 },
        "This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed.",
        "21-locked-content",
    )

    @Test fun aParagraphThatCannotBeEditedIsDrawnAsALabelledBox() {
        open(file("crowded-end.docx", Fixtures.crowdedEnd()))
        onView { view ->
            val block = view.session!!.geometry.list.blocks.single()
            assertEquals("Paragraph \u2014 not editable in this version", block.label)
            val provider = view.accessibilityNodeProvider!!
            assertEquals(block.label, provider.createAccessibilityNodeInfo(block.y)!!.contentDescription.toString())
        }
        screenshot("22-paragraph-kept-whole")
    }

    @Test fun theSaveErrorsButtonCanBeTappedWhenTheKeyboardWasUp() {
        val source = file("keyboard-fails.docx", Fixtures.docx(Fixtures.paragraph("Original")))
        open(source)
        ime { it.commitText("Changed ", 1) }
        failNextSave()
        showKeyboard()
        val requests = watchKeyboardRequests()
        onActivity { it.editor.requestSave() }
        await("the save error") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Error } }
        assertAppPutTheKeyboardAway(requests)
        awaitKeyboardGone()
        assertClearOfKeyboard("ok")
        screenshot("19-save-error-after-keyboard")
        tapOnScreen("ok")
        await("the dialog to close") { onActivity { it.editor.dialog == null } }
    }

    @Test fun theKeyboardIsPutAwayForTheUnsavedPromptAndTheFileSheet() {
        ime { it.commitText("unsaved", 1) }
        showKeyboard()
        val requests = watchKeyboardRequests()
        onActivity { it.editor.requestNew() }
        await("the unsaved-changes prompt") { onActivity { it.editor.dialog is EditorViewModel.Dialog.Dirty } }
        assertAppPutTheKeyboardAway(requests)
        awaitKeyboardGone()
        assertClearOfKeyboard("dirty_save", "discard", "cancel")
        tapOnScreen("cancel")
        await("the dialog to close") { onActivity { it.editor.dialog == null } }
        compose.waitForIdle()
        await("window focus") { onActivity { it.hasWindowFocus() } }
        showKeyboard()
        requests.clear()
        compose.onNodeWithTag("file").performClick()
        assertAppPutTheKeyboardAway(requests)
        awaitKeyboardGone()
        assertClearOfKeyboard("new", "open", "sheet_save", "save_as")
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
