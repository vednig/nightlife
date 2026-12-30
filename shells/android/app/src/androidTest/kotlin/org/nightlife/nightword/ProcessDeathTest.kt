package org.nightlife.nightword

import android.graphics.Bitmap
import android.net.Uri
import android.os.Process
import android.os.SystemClock
import android.view.inputmethod.EditorInfo
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.assertIsFocused
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.nightlife.nightword.files.SaveTarget
import org.nightlife.nightword.view.DocumentView
import java.io.File
import java.io.InputStream

/**
 * What is left after the process is killed. A test cannot outlive its process, so each case is two
 * runs, driven by testsupport/process_death_test.sh; in a run of the whole suite all are skipped.
 * The kill is the process's own SIGKILL, so nothing of the app runs after the line that asks for it.
 */
@RunWith(AndroidJUnit4::class)
class ProcessDeathTest {
    private companion object {
        const val TEXT = "Unsaved before the kill"
        const val TIMEOUT = 20_000L
    }

    @get:Rule val compose = createEmptyComposeRule()

    private val instrumentation get() = InstrumentationRegistry.getInstrumentation()
    private val context get() = instrumentation.targetContext
    private val arguments get() = InstrumentationRegistry.getArguments()
    private val phase get() = arguments.getString("death")

    // The file a save is killed over, and a copy of what it held, for the second run.
    private val document get() = File(context.filesDir, "death/report.docx")
    private val original get() = File(context.filesDir, "death/original.docx")

    private lateinit var scenario: ActivityScenario<MainActivity>

    private fun forgetEarlierRuns() = listOf("draft", "save", "death").forEach { File(context.filesDir, it).deleteRecursively() }

    private fun launch() {
        scenario = ActivityScenario.launch(MainActivity::class.java)
        compose.waitForIdle()
    }

    private fun <T : Any> onActivity(block: (MainActivity) -> T): T {
        lateinit var result: T
        scenario.onActivity { result = block(it) }
        return result
    }

    private fun MainActivity.commit(text: String) {
        findViewById<DocumentView>(R.id.document_view).onCreateInputConnection(EditorInfo()).commitText(text, 1)
    }

    private fun die(): Nothing {
        Process.killProcess(Process.myPid())
        SystemClock.sleep(10_000)
        throw AssertionError("The process survived being killed")
    }

    /**
     * One edit, then the kill `after` milliseconds later: by default in the very message that made it,
     * before any timer or sync can have run.
     */
    @Test fun typeAndBeKilled() {
        assumeTrue(phase == "type")
        forgetEarlierRuns()
        launch()
        val after = arguments.getString("after")?.toLong() ?: 0
        scenario.onActivity {
            it.commit(TEXT)
            if (after == 0L) die()
        }
        SystemClock.sleep(after)
        die()
    }

    @Test fun relaunchAndRecover() {
        assumeTrue(phase == "recover")
        launch()
        awaitFocused("recover")
        screenshot("16-recovery-prompt")
        compose.onNodeWithTag("recover").performClick()
        compose.waitForIdle()
        scenario.onActivity {
            assertEquals(TEXT, it.editor.session!!.index.text)
            assertTrue("Recovered changes are still unsaved", it.editor.dirty)
        }
        finish()
    }

    /**
     * Opens a file, edits it and saves, and is killed with the destination truncated and only `keep`
     * percent of the new bytes in it.
     */
    @Test fun saveAndBeKilled() {
        assumeTrue(phase == "save")
        forgetEarlierRuns()
        document.parentFile!!.mkdirs()
        document.writeBytes(Fixtures.docx(Fixtures.paragraph("Original")))
        document.copyTo(original)
        launch()
        scenario.onActivity { it.editor.open(Uri.fromFile(document)) }
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.fileName == document.name } }
        val keep = arguments.getString("keep")?.toInt() ?: 0
        scenario.onActivity { activity ->
            activity.commit("Changed ")
            val real = activity.editor.targetFor
            activity.editor.targetFor = { uri ->
                val target = real(uri)
                object : SaveTarget by target {
                    override fun overwrite(content: InputStream) {
                        val bytes = content.readBytes()
                        target.overwrite(bytes.copyOf(bytes.size * keep / 100).inputStream())
                        die()
                    }
                }
            }
            activity.editor.requestSave()
        }
        SystemClock.sleep(10_000)
        throw AssertionError("The save did not reach the destination")
    }

    /** The previous version goes back byte for byte, and the new one is still on offer. */
    @Test fun relaunchAndRestore() {
        assumeTrue(phase == "restore")
        assertFalse("The kill left the file whole", original.readBytes().contentEquals(document.readBytes()))
        launch()
        awaitFocused("restore_previous")
        screenshot("18-interrupted-save")
        compose.onNodeWithTag("restore_previous").performClick()
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.interrupted == null } }
        assertArrayEquals(original.readBytes(), document.readBytes())
        compose.onNodeWithTag("recover").assertIsDisplayed()
        compose.onNodeWithTag("recover").performClick()
        compose.waitForIdle()
        scenario.onActivity { assertEquals("Changed Original", it.editor.session!!.index.text) }
        assertArrayEquals("Recovering writes nothing", original.readBytes(), document.readBytes())
        finish()
    }

    @Test fun relaunchAndKeepTheNewVersion() {
        assumeTrue(phase == "keep")
        launch()
        compose.onNodeWithTag("keep_new").performClick()
        compose.waitUntil(TIMEOUT) { onActivity { it.editor.interrupted == null && it.editor.fileName == document.name } }
        assertTrue(Fixtures.documentXml(document.readBytes()).contains("Changed"))
        scenario.onActivity {
            assertEquals("Changed Original", it.editor.session!!.index.text)
            assertFalse(it.editor.dirty)
            assertTrue("Nothing further to recover", it.editor.recovery == null)
        }
        finish()
    }

    private fun awaitFocused(tag: String) {
        compose.onNodeWithTag(tag).assertIsDisplayed()
        compose.waitUntil(TIMEOUT) { runCatching { compose.onNodeWithTag(tag).assertIsFocused() }.isSuccess }
    }

    private fun screenshot(name: String) {
        compose.waitForIdle()
        SystemClock.sleep(600)
        val shots = File(context.getExternalFilesDir(null), "shots").apply { mkdirs() }
        instrumentation.uiAutomation.takeScreenshot()?.let { bitmap ->
            File(shots, "$name.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
        }
    }

    private fun finish() {
        scenario.close()
        forgetEarlierRuns()
    }
}
