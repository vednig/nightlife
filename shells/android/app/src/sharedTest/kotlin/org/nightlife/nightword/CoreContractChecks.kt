package org.nightlife.nightword

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Test
import org.nightlife.nightword.bridge.JniNative
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.bridge.NlNative
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.Pos
import org.nightlife.nightword.view.PageModel

/**
 * The JNI glue, the checked wrapper and the editor session against whichever core is linked.
 * No Android classes: the device tests and the host-JVM runner (testsupport/host_tests.sh) share it.
 * All calls happen on the test thread, which owns the context.
 */
abstract class CoreContractChecks {
    abstract val fakeCore: Boolean
    protected lateinit var core: NightlifeCore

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
        assertTrue("Saving alone must not mark the document clean", core.isDirty(doc))
        core.markSaved(doc)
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
        assumeTrue("Only the test double can be made to trap", fakeCore)
        // A library of its own as far as the latch is concerned, so later tests can still call the core.
        val trapping = NightlifeCore(object : NlNative by JniNative {})
        val doc = trapping.newDocument()
        val trap = assertThrows(NightlifeError.Trap::class.java) {
            trapping.transaction(doc) { insert(0, 0, "\u0001TRAP") }
        }
        assertEquals(7, trap.trapCode)
        assertThrows(NightlifeError.Trap::class.java) { trapping.paragraphs(doc) }
        trapping.close()
    }

    @Test fun aLossCausedByEditingShowsInTheReport() {
        assumeTrue("The test double does not model signatures", !fakeCore)
        val doc = core.openDocx(Fixtures.docx(Fixtures.paragraph("Signed"), signed = true))
        assertTrue(!core.fidelityReport(doc).contentLoss)
        core.transaction(doc) { insert(0, 0, "x") }
        assertTrue(core.fidelityReport(doc).contentLoss)
    }

    @Test fun boundariesMoveByCharacterAndWordInsideAParagraph() {
        val doc = core.openDocx(Fixtures.docx(Fixtures.paragraph("né  two")))
        assertEquals(3, core.boundary(doc, 0, 1, word = false, forward = true)) // é is two bytes
        assertEquals(1, core.boundary(doc, 0, 3, word = false, forward = false))
        assertEquals(3, core.boundary(doc, 0, 0, word = true, forward = true))
        assertEquals(5, core.boundary(doc, 0, 8, word = true, forward = false))
        assertEquals(0, core.boundary(doc, 0, 0, word = false, forward = false))
        assertEquals(8, core.boundary(doc, 0, 8, word = true, forward = true))
    }

    @Test fun anEditAfterSavingStaysDirtyWhenTheSaveIsMarked() {
        val doc = core.openDocx(sample)
        core.transaction(doc) { insert(0, 0, "a") }
        core.saveDocx(doc)
        core.transaction(doc) { insert(0, 0, "b") }
        core.markSaved(doc)
        assertTrue(core.isDirty(doc))
    }

    @Test fun aRangeAcrossParagraphsIsDeletedWithOneCall() {
        val lengths = ArrayList<Long>()
        val spy = object : NlNative by JniNative {
            override fun txnDeleteText(ctx: Long, txn: Long, para: Long, offset: Long, length: Long): Int {
                lengths += length
                return JniNative.txnDeleteText(ctx, txn, para, offset, length)
            }
        }
        NightlifeCore(spy).use { spied ->
            val body = listOf("alpha", "béta", "gamma", "delta").joinToString("") { Fixtures.paragraph(it) }
            val session = EditorSession(spied, spied.openDocx(Fixtures.docx(body)))

            session.select(Pos(0, 2), Pos(3, 1))
            session.insert("")
            assertEquals(listOf("alelta"), spied.paragraphs(session.doc))
            // (5 - 2) + (5 + 1) + (5 + 1) + 1 + 1: each paragraph break is one byte.
            assertEquals(listOf(17L), lengths)

            assertTrue(session.undo())
            lengths.clear()
            session.select(Pos(1, 0))
            session.deleteAround(2, 1) // "a", the break and "b"
            assertEquals(listOf("alphéta", "gamma", "delta"), spied.paragraphs(session.doc))
            assertEquals(listOf(3L), lengths)
        }
    }

    /**
     * DR-0006: Reflow view asks the core for one width. Typing cannot change it; turning the screen
     * and committing a zoom do. Driven through [PageModel], which is what the view calls.
     */
    @Test fun theLayoutWidthChangesWithTheWindowAndZoomButNeverWithTyping() {
        val asked = ArrayList<Int>()
        val spy = object : NlNative by JniNative {
            override fun docLayout(ctx: Long, doc: Long, width: Int, out: LongArray): Int {
                asked += width
                return JniNative.docLayout(ctx, doc, width, out)
            }

            override fun docLayoutRange(ctx: Long, doc: Long, width: Int, yFrom: Long, yTo: Long, out: LongArray): Int {
                asked += width
                return JniNative.docLayoutRange(ctx, doc, width, yFrom, yTo, out)
            }
        }
        NightlifeCore(spy).use { spied ->
            val body = Fixtures.paragraph("words ".repeat(40))
            val session = EditorSession(spied, spied.openDocx(Fixtures.docx(body)))
            val model = PageModel()
            model.session = session
            fun window(width: Int) = model.viewport.setWindow(width, 21f, 126f, 42f, 3.5f)

            model.viewport.reflow = true
            window(1080)
            assertTrue(model.applyLayout())
            val portrait = asked.last()
            assertColumn(session, model.viewport.textWidth)

            asked.clear()
            session.moveDocumentEdge(toEnd = true, extend = false)
            "more words\nand a new paragraph".forEach { session.insert(it.toString()) }
            session.backspace()
            session.undo()
            session.redo()
            session.selectAll()
            session.toggle(1)
            model.viewport.follow(session.geometry.caret(session.caret).x)
            assertTrue("${asked.size} layouts", asked.size > 20)
            assertEquals(setOf(portrait), asked.toSet())

            // The keyboard opening changes only the height, which the width does not depend on.
            asked.clear()
            window(1080)
            assertFalse(model.applyLayout())
            assertEquals(emptyList<Int>(), asked)

            window(2280)
            assertTrue(model.applyLayout())
            val landscape = asked.last()
            assertNotEquals(portrait, landscape)
            assertColumn(session, model.viewport.textWidth)

            // A pinch under way re-wraps nothing, even if a key arrives during it.
            asked.clear()
            model.viewport.zoomBy(1.5f, 500f)
            session.moveDocumentEdge(toEnd = true, extend = false)
            session.insert("x")
            assertEquals(setOf(landscape), asked.toSet())
            assertTrue("The committed zoom re-wraps", model.applyLayout())
            assertNotEquals(landscape, asked.last())

            model.viewport.reflow = false
            assertTrue(model.applyLayout())
            assertEquals(0, asked.last())
            assertEquals(612_000, session.geometry.list.pageWidth)
            asked.clear()
            session.insert("y")
            assertEquals(setOf(0), asked.toSet())
        }
    }

    /** The core gives a page margins of its own; the column must still be the one asked for. */
    @Test fun theReflowColumnFitsTheWindowWhateverTheDocumentsMargins() {
        for (twips in listOf(0, 360, 1440, 2880)) {
            val margins = "<w:sectPr><w:pgSz w:w=\"12240\" w:h=\"15840\"/><w:pgMar w:top=\"$twips\" " +
                "w:right=\"$twips\" w:bottom=\"$twips\" w:left=\"$twips\"/></w:sectPr>"
            val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("words ".repeat(60)) + margins)))
            for (textWidth in listOf(90_000, 272_000, 700_000)) {
                session.reflow(textWidth)
                assertColumn(session, textWidth)
            }
        }
    }

    private fun assertColumn(session: EditorSession, textWidth: Int) {
        val list = session.geometry.list
        val column = list.pageWidth - list.margin - list.marginRight
        assertTrue("A column of $column for $textWidth", kotlin.math.abs(column - textWidth) <= 1_000)
        for (line in list.lines) {
            // Trailing spaces hang past the margin; everything else is inside the column.
            val right = line.runs.maxOfOrNull { run ->
                val visible = run.text.trimEnd(' ')
                run.x + run.advances.take(visible.codePointCount(0, visible.length)).sum()
            } ?: continue
            assertTrue("A line ends at $right in a column ending at ${list.margin + column}", right <= list.margin + column + 1_000)
        }
    }

    /** What the view does around a jump, for window heights from a sliver to several pages. */
    @Test fun theCaretIsHeldAtBothEndsForAnyViewportHeight() {
        val body = (0 until 300).joinToString("") { Fixtures.paragraph("line $it") }
        val session = EditorSession(core, core.openDocx(Fixtures.docx(body)))
        fun assertHeld(what: String) =
            assertTrue("$what: caret ${session.caret} is not among the lines held", session.geometry.covers(session.caret))
        for (height in listOf(20_000, 90_000, 200_000, 420_000, 800_000, 2_500_000)) {
            for (end in listOf(true, false)) {
                session.setViewport(0, height)
                session.moveDocumentEdge(toEnd = end, extend = false)
                assertEquals(if (end) 299 else 0, session.caret.para)
                assertHeld("after the jump, height $height")
                // The view scrolls to the caret, then reports where it is.
                val caret = session.geometry.caret(session.caret)
                val top = if (end) caret.y + caret.height - height else caret.y
                session.setViewport(top.coerceAtLeast(0), height)
                assertHeld("scrolled to the caret, height $height")
                // The keyboard opens: a shorter window at the same place, then the view reveals the caret.
                session.setViewport(top.coerceAtLeast(0), height / 3)
                session.reveal()
                assertHeld("after shrinking from $height")
            }
        }
    }

    @Test fun rangeLayoutFetchesTheViewportAndFollowsTheCaret() {
        var full = 0
        var ranged = 0
        val spy = object : NlNative by JniNative {
            override fun docLayout(ctx: Long, doc: Long, width: Int, out: LongArray): Int {
                full++
                return JniNative.docLayout(ctx, doc, width, out)
            }

            override fun docLayoutRange(ctx: Long, doc: Long, width: Int, yFrom: Long, yTo: Long, out: LongArray): Int {
                ranged++
                return JniNative.docLayoutRange(ctx, doc, width, yFrom, yTo, out)
            }
        }
        NightlifeCore(spy).use { spied ->
            assertTrue(spied.hasLayoutRange)
            val body = (0 until 300).joinToString("") { Fixtures.paragraph("line $it") }
            val session = EditorSession(spied, spied.openDocx(Fixtures.docx(body)))
            fun paragraphsHeld() = session.geometry.list.lines.map { it.para }
            fun boldRuns() = Regex("<w:b\\s*/>").findAll(Fixtures.documentXml(spied.saveDocx(session.doc))).count()

            session.setViewport(0, 400_000)
            assertEquals(0, paragraphsHeld().first())
            assertTrue("${paragraphsHeld().size} lines held", paragraphsHeld().size < 150)

            session.moveDocumentEdge(toEnd = true, extend = false)
            assertEquals(299, paragraphsHeld().last())
            session.moveDocumentEdge(toEnd = false, extend = false)
            assertEquals(0, paragraphsHeld().first())
            session.select(Pos(150, 2))
            assertTrue(session.geometry.covers(session.caret))
            session.moveVertical(40, extend = false)
            assertEquals(190, session.caret.para)
            session.moveVertical(-40, extend = false)
            assertEquals(150, session.caret.para)

            // Bold the end only. Selecting all then holds nothing but bold lines, yet the toggle must bold the rest.
            session.select(Pos(250, 0), session.index.end)
            session.toggle(1)
            assertEquals(50, boldRuns())
            session.selectAll()
            session.toggle(1)
            assertEquals(300, boldRuns())

            assertEquals(0, full)
            assertTrue(ranged > 0)
        }
    }

    @Test fun anUnreadableFileIsExplainedInASentenceForTheUser() {
        val error = assertThrows(NightlifeError.Format::class.java) { core.openDocx(byteArrayOf(1, 2, 3)) }
        assertTrue(error.message!!, error.message!!.trim().endsWith(".") || fakeCore)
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
