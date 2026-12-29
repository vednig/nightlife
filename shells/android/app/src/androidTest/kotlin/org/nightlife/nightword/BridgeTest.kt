package org.nightlife.nightword

import android.graphics.Paint
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.nightlife.nightword.bridge.JniNative
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.editor.DisplayList
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.Pos
import org.nightlife.nightword.view.PageFonts

/**
 * The JNI glue and wrapper against whichever core is linked (the APK under test says which in
 * BuildConfig.USING_FAKE_CORE). All calls happen on the test thread, which owns the context.
 */
@RunWith(AndroidJUnit4::class)
class BridgeTest {
    private lateinit var core: NightlifeCore

    @Before fun open() {
        core = NightlifeCore(JniNative)
    }

    @After fun close() = core.close()

    private val sample = Fixtures.docx(Fixtures.paragraph("Hello bridge") + Fixtures.paragraph("Second é€ line"))

    @Test fun openEditSaveReopen() {
        val doc = core.openDocx(sample)
        assertEquals(listOf("Hello bridge", "Second é€ line"), core.paragraphs(doc))
        assertTrue(!core.isDirty(doc))
        core.transaction(doc) {
            insert(0, 5, " there\nnew")
            setFormat(0, 0, 5, 1, 1)
        }
        assertTrue(core.isDirty(doc))
        assertEquals(listOf("Hello there", "new bridge", "Second é€ line"), core.paragraphs(doc))
        val bytes = core.saveDocx(doc)
        assertTrue(!core.isDirty(doc))
        assertTrue(Fixtures.documentXml(bytes).contains(Regex("<w:b\\s*/>")))
        assertEquals(core.paragraphs(doc), core.paragraphs(core.openDocx(bytes)))
        assertTrue(core.undo(doc))
        assertEquals(listOf("Hello bridge", "Second é€ line"), core.paragraphs(doc))
        assertTrue(core.redo(doc))
        core.closeDocument(doc)
        assertThrows(NightlifeError.InvalidHandle::class.java) { core.paragraphs(doc) }
    }

    @Test fun errorsArriveWithTheirStatusAndMessage() {
        val doc = core.openDocx(sample)
        val range = assertThrows(NightlifeError.Range::class.java) {
            core.transaction(doc) { insert(1, 8, "x") } // inside é
        }
        assertTrue(range.message!!.isNotBlank() && !range.message!!.startsWith("Engine error"))
        // The failed transaction was aborted, so another can start.
        core.transaction(doc) { insert(0, 0, "x") }
        assertThrows(NightlifeError.Format::class.java) { core.openDocx(byteArrayOf(1, 2, 3)) }
        var other: Throwable? = null
        Thread { other = runCatching { core.newDocument() }.exceptionOrNull() }.apply { start(); join() }
        assertTrue(other is NightlifeError.WrongThread)
    }

    @Test fun trapsAreReportedNotSwallowed() {
        assumeTrue("Only the test double can be made to trap", BuildConfig.USING_FAKE_CORE)
        val doc = core.newDocument()
        val trap = assertThrows(NightlifeError.Trap::class.java) {
            core.transaction(doc) { insert(0, 0, "\u0001TRAP") }
        }
        assertEquals(7, trap.trapCode)
    }

    /** The shell draws runs with Android's Carlito; its widths must agree with the core's layout. */
    @Test fun androidTextAdvancesMatchTheDisplayList() {
        val doc = core.openDocx(Fixtures.docx(Fixtures.paragraph("AVATAR Wavy fi fl To. 0123456789 minimum")))
        val fonts = PageFonts(InstrumentationRegistry.getInstrumentation().targetContext.assets)
        val list = DisplayList.parse(core.layout(doc, 612_000))
        val run = list.lines.first().runs.first()
        // With the em size set to the font size in milli-points, pixels are milli-points.
        val paint: Paint = fonts.paintFor(run.format, run.size.toFloat())
        val drawn = paint.measureText(run.text)
        assertEquals(run.width.toFloat(), drawn, run.width * 0.005f)
    }

    @Test fun everyG1ShortcutComesFromTheCore() {
        val registry = CommandRegistry.parse(core.commandList())
        assertTrue(registry.conflicts.isEmpty())
        val expected = mapOf(
            CommandRegistry.NEW to "Ctrl+N", CommandRegistry.OPEN to "Ctrl+O", CommandRegistry.SAVE to "Ctrl+S",
            CommandRegistry.SAVE_AS to "F12", CommandRegistry.UNDO to "Ctrl+Z", CommandRegistry.REDO to "Ctrl+Y",
            CommandRegistry.BOLD to "Ctrl+B", CommandRegistry.ITALIC to "Ctrl+I",
            CommandRegistry.UNDERLINE to "Ctrl+U",
        )
        for ((id, chord) in expected) assertEquals(id, chord, registry.shortcut(id))
    }

    @Test fun compositionIsOneUndoStepAndKeepsTheDocumentLaidOut() {
        val session = EditorSession(core, core.newDocument())
        session.insert("say ")
        for (partial in listOf("h", "he", "hel", "hell", "hello")) session.setComposing(partial)
        assertEquals("say hello", session.index.text)
        assertEquals(4 to 9, session.composingRange)
        session.commit("hello ")
        assertEquals("say hello ", session.index.text)
        session.undo()
        assertEquals("say ", session.index.text)
        session.undo()
        assertEquals("", session.index.text)
    }

    @Test fun selectionEditsAcrossParagraphs() {
        val session = EditorSession(core, core.openDocx(sample))
        session.select(Pos(0, 5), Pos(1, 6))
        session.toggle(4)
        assertEquals(4, session.format and 4)
        session.insert("")
        assertEquals("Hello é€ line", session.index.text)
        session.undo()
        session.select(Pos(1, 0))
        session.backspace()
        assertEquals("Hello bridgeSecond é€ line", session.index.text)
        session.insert("\n")
        assertEquals(2, session.index.paragraphs.size)
        session.select(Pos(0, 0))
        session.deleteAround(0, 6)
        assertEquals("bridge", session.index.paragraphs[0])
    }
}
