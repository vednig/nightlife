package org.nightlife.nightword

import android.graphics.Bitmap
import android.os.ParcelFileDescriptor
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
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.nightlife.nightword.view.DocumentView
import java.io.File

/**
 * Unsaved text after the process is killed. A test cannot outlive its process, so this is two runs,
 * driven by testsupport/process_death_test.sh; in a run of the whole suite both are skipped.
 */
@RunWith(AndroidJUnit4::class)
class ProcessDeathTest {
    private companion object {
        const val TEXT = "Unsaved before the kill"
    }

    @get:Rule val compose = createEmptyComposeRule()

    private val instrumentation get() = InstrumentationRegistry.getInstrumentation()
    private val context get() = instrumentation.targetContext
    private val phase get() = InstrumentationRegistry.getArguments().getString("death")

    /** Ends with the app force-stopped, so the runner reports a crashed process: that is the kill. */
    @Test fun typeAndBeKilled() {
        assumeTrue(phase == "kill")
        File(context.filesDir, "draft").deleteRecursively()
        val scenario = ActivityScenario.launch(MainActivity::class.java)
        compose.waitForIdle()
        scenario.onActivity {
            it.findViewById<DocumentView>(R.id.document_view).onCreateInputConnection(EditorInfo()).commitText(TEXT, 1)
        }
        // Nothing stops the activity: the draft has to come from the timer alone.
        val draft = File(context.filesDir, "draft/draft.docx")
        val deadline = SystemClock.uptimeMillis() + 10_000
        while (!draft.isFile || !Fixtures.documentXml(draft.readBytes()).contains(TEXT)) {
            assertTrue("No draft was written", SystemClock.uptimeMillis() < deadline)
            SystemClock.sleep(100)
        }
        ParcelFileDescriptor.AutoCloseInputStream(
            instrumentation.uiAutomation.executeShellCommand("am force-stop ${context.packageName}"),
        ).use { it.readBytes() }
        SystemClock.sleep(10_000)
        throw AssertionError("The process survived force-stop")
    }

    @Test fun relaunchAndRecover() {
        assumeTrue(phase == "recover")
        val scenario = ActivityScenario.launch(MainActivity::class.java)
        compose.waitForIdle()
        compose.onNodeWithTag("recover").assertIsDisplayed()
        compose.waitUntil(10_000) { runCatching { compose.onNodeWithTag("recover").assertIsFocused() }.isSuccess }
        SystemClock.sleep(600)
        val shots = File(context.getExternalFilesDir(null), "shots").apply { mkdirs() }
        instrumentation.uiAutomation.takeScreenshot()?.let { bitmap ->
            File(shots, "16-recovery-prompt.png").outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
        }
        compose.onNodeWithTag("recover").performClick()
        compose.waitForIdle()
        scenario.onActivity {
            assertEquals(TEXT, it.editor.session!!.index.text)
            assertTrue("Recovered changes are still unsaved", it.editor.dirty)
        }
        File(context.filesDir, "draft").deleteRecursively()
        scenario.close()
    }
}
