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
import org.nightlife.nightword.bridge.Boundary
import org.nightlife.nightword.bridge.JniNative
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.bridge.NlNative
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.editor.MAX_PASTE_BYTES
import org.nightlife.nightword.editor.readClipText
import org.nightlife.nightword.editor.ClipboardRefused
import org.nightlife.nightword.editor.MAX_CLIP_CHARS
import org.nightlife.nightword.editor.TextClipboard
import org.nightlife.nightword.editor.copyTo
import org.nightlife.nightword.editor.cutTo
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.Pos
import org.nightlife.nightword.view.PageModel
import java.io.IOException
import java.io.InputStream
import java.util.concurrent.CountDownLatch
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.runBlocking
import org.nightlife.nightword.editor.ClipContent
import org.nightlife.nightword.editor.PASTE_INDICATOR_DELAY_MS
import org.nightlife.nightword.editor.Paster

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
        fun at(from: Int, kind: Boundary, forward: Boolean) = core.boundary(doc, 0, from, kind, forward)
        assertEquals(3, at(1, Boundary.GRAPHEME, true)) // é is two bytes
        assertEquals(1, at(3, Boundary.GRAPHEME, false))
        assertEquals(0, at(0, Boundary.GRAPHEME, false))
        assertEquals(3, at(0, Boundary.WORD, true))
        assertEquals(5, at(8, Boundary.WORD, false))
        assertEquals(8, at(8, Boundary.WORD, true))
    }

    @Test fun wordStartsAndEndsSkipSpacesAndPunctuation() {
        val doc = core.openDocx(Fixtures.docx(Fixtures.paragraph("One,  two -- three.")))
        fun walk(from: Int, kind: Boundary, forward: Boolean) =
            generateSequence(from) { core.boundary(doc, 0, it, kind, forward).takeIf { next -> next != it } }.toList()
        // Past the last word the result is the paragraph's end or start.
        assertEquals(listOf(0, 3, 9, 18, 19), walk(0, Boundary.WORD_END, forward = true))
        assertEquals(listOf(19, 13, 6, 0), walk(19, Boundary.WORD_START, forward = false))
        assertEquals(listOf(0, 6, 13, 19), walk(0, Boundary.WORD_START, forward = true))
        assertEquals(listOf(19, 18, 9, 3, 0), walk(19, Boundary.WORD_END, forward = false))
    }

    /** What Ctrl+Left, Ctrl+Right, Ctrl+Backspace and Ctrl+Delete do. */
    @Test fun movingByWordCrossesParagraphsAndDeletesWholeWords() {
        val body = Fixtures.paragraph("alpha beta.") + Fixtures.paragraph("gamma")
        val session = EditorSession(core, core.openDocx(Fixtures.docx(body)))
        fun step(forward: Boolean): Pos {
            session.moveHorizontal(forward, extend = false, word = true)
            return session.caret
        }
        assertEquals(listOf(Pos(0, 5), Pos(0, 10), Pos(0, 11), Pos(1, 0), Pos(1, 5)), List(5) { step(true) })
        assertEquals(listOf(Pos(1, 0), Pos(0, 11), Pos(0, 6), Pos(0, 0)), List(4) { step(false) })

        session.deleteForward(word = true)
        assertEquals(" beta.\ngamma", session.index.text)
        session.select(Pos(0, 6))
        session.backspace(word = true)
        assertEquals(" \ngamma", session.index.text)

        // A double tap still takes the word under it.
        session.selectWordAt(Pos(1, 2))
        assertEquals(Pos(1, 0) to Pos(1, 5), session.start to session.end)
    }

    /**
     * NL_E_UNSUPPORTED from an edit: the user gets a sentence and the document is as it was. The
     * refusal is injected here so that both cores can be asked; see the next test for a real one.
     */
    @Test fun aRefusedEditChangesNothingAndTheDocumentStaysUsable() {
        var refuse = false
        val spy = object : NlNative by JniNative {
            override fun txnInsertText(ctx: Long, txn: Long, para: Long, offset: Long, text: ByteArray): Int =
                if (refuse) 5 else JniNative.txnInsertText(ctx, txn, para, offset, text)

            override fun txnDeleteText(ctx: Long, txn: Long, para: Long, offset: Long, length: Long): Int =
                if (refuse) 5 else JniNative.txnDeleteText(ctx, txn, para, offset, length)

            override fun txnSetFormat(ctx: Long, txn: Long, para: Long, offset: Long, length: Long, mask: Int, values: Int): Int =
                if (refuse) 5 else JniNative.txnSetFormat(ctx, txn, para, offset, length, mask, values)
        }
        NightlifeCore(spy).use { spied ->
            val session = EditorSession(spied, spied.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
            fun assertRefused(edit: () -> Unit) {
                val text = session.index.text
                val selection = session.anchor to session.caret
                val saved = Fixtures.documentXml(spied.saveDocx(session.doc))
                refuse = true
                val error = assertThrows(NightlifeError.Unsupported::class.java) { edit() }
                refuse = false
                assertTrue(error.message!!.isNotEmpty())
                assertEquals(text, session.index.text)
                assertEquals(selection, session.anchor to session.caret)
                assertEquals(saved, Fixtures.documentXml(spied.saveDocx(session.doc)))
            }

            session.select(Pos(0, 4))
            assertRefused { session.insert("!") }
            assertRefused { session.backspace() }
            session.select(Pos(0, 0), Pos(0, 4))
            assertRefused { session.toggle(1) }
            assertRefused { session.insert("gone") }

            // A composed word: the refused update must not take the earlier one with it.
            session.select(Pos(0, 4))
            session.setComposing(" mo")
            val composing = session.composingRange
            assertRefused { session.setComposing(" more") }
            assertEquals("keep mo", session.index.text)
            assertEquals(composing, session.composingRange)
            session.setComposing(" mine")
            session.finishComposing()
            assertEquals("keep mine", session.index.text)
            assertTrue(session.undo())
            assertEquals("The word is still one undo step", "keep", session.index.text)
        }
    }

    @Test fun anEditTooBigForTheCoreIsRefusedInASentenceAndChangesNothing() {
        assumeTrue("The test double has no limits", !fakeCore)
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
        session.select(Pos(0, 4))
        session.setComposing(" me")
        val error = assertThrows(NightlifeError.Unsupported::class.java) { session.setComposing("x".repeat(4 shl 20)) }
        // The core's own sentence, not the status text, which speaks of an unsupported kind of document.
        assertNotEquals("This kind of document is not supported.", error.message)
        println("Refused edit: ${error.message}")
        assertEquals("keep me", session.index.text)
        session.finishComposing()
        session.insert("!")
        assertEquals("keep me!", session.index.text)
    }

    private open class MemoryClipboard : TextClipboard {
        var held: String? = "what was there"
        override fun put(text: String) {
            held = text
        }

        override fun holds(text: String) = held == text

        override fun get(): ClipContent? = held?.let { ClipContent.Text(it) }
    }

    /** A clipboard whose first item sits behind a stream. */
    private fun behind(read: () -> String?, abort: () -> Unit = {}) = object : MemoryClipboard() {
        override fun get(): ClipContent = ClipContent.Stream(read, abort)
    }

    /**
     * Pastes and waits for the outcome, on this thread, which owns the core. Returns why it was
     * refused, whether that came back at once or later.
     */
    private fun paste(session: EditorSession, clipboard: TextClipboard): List<RuntimeException> = runBlocking {
        val refused = ArrayList<RuntimeException>()
        val paster = Paster(this, Dispatchers.IO, { session }, {}, { refused += it })
        try {
            paster.paste(clipboard)
        } catch (e: ClipboardRefused) {
            refused += e
        }
        refused
    }

    private fun reasons(refused: List<RuntimeException>) = refused.map { (it as ClipboardRefused).reason }

    @Test fun aCutThatCannotReachTheClipboardDeletesNothing() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep this"))))
        session.select(Pos(0, 9))
        session.insert(" text")
        session.select(Pos(0, 0), Pos(0, 4))
        val failing = mapOf(
            // What setPrimaryClip throws when the clip does not fit through binder.
            "put throws" to object : MemoryClipboard() {
                override fun put(text: String) = throw RuntimeException("android.os.TransactionTooLargeException")
            },
            "put is silently ignored" to object : MemoryClipboard() {
                override fun put(text: String) = Unit
            },
            "read-back throws" to object : MemoryClipboard() {
                override fun holds(text: String): Boolean = throw SecurityException("not allowed")
            },
        )
        for ((how, clipboard) in failing) {
            assertTrue(core.isDirty(session.doc))
            val error = assertThrows(how, ClipboardRefused::class.java) { session.cutTo(clipboard) }
            assertEquals(how, ClipboardRefused.Reason.NOT_COPIED, error.reason)
            assertEquals(how, "keep this text", session.index.text)
            assertEquals(how, Pos(0, 0) to Pos(0, 4), session.start to session.end)
            assertTrue(how, core.isDirty(session.doc))
        }
        assertTrue(session.undo())
        assertEquals("No cut went on the undo stack", "keep this", session.index.text)
    }

    @Test fun aSelectionTooLongForTheClipboardIsNeitherCutNorCopied() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph(""))))
        session.insert("x".repeat(MAX_CLIP_CHARS + 1))
        session.selectAll()
        val clipboard = MemoryClipboard()
        for (action in listOf<() -> Unit>({ session.cutTo(clipboard) }, { session.copyTo(clipboard) })) {
            val error = assertThrows(ClipboardRefused::class.java) { action() }
            assertEquals(ClipboardRefused.Reason.TOO_LARGE, error.reason)
            assertEquals("what was there", clipboard.held)
            assertEquals(MAX_CLIP_CHARS + 1, session.index.text.length)
            assertTrue(core.isDirty(session.doc))
        }
        // At the limit it goes through, and only then is the text deleted.
        session.select(Pos(0, 0), Pos(0, MAX_CLIP_CHARS))
        session.cutTo(clipboard)
        assertEquals(MAX_CLIP_CHARS, clipboard.held!!.length)
        assertEquals("x", session.index.text)
    }

    @Test fun aPasteThatCannotReadTheClipboardChangesNothing() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
        session.selectAll()
        val unreadable = object : MemoryClipboard() {
            override fun get(): ClipContent = throw RuntimeException("android.os.TransactionTooLargeException")
        }
        assertEquals(listOf(ClipboardRefused.Reason.NOT_PASTED), reasons(paste(session, unreadable)))
        assertEquals("keep", session.index.text)
        assertFalse(core.isDirty(session.doc))
    }

    /** What a URI-backed clip is read through. */
    @Test fun clipTextBehindAStreamIsReadUpToTheLimitAndNoFurther() {
        assertEquals("né\ntwo", readClipText("né\ntwo".byteInputStream()))
        assertEquals(MAX_PASTE_BYTES, readClipText(ByteArray(MAX_PASTE_BYTES) { 'x'.code.toByte() }.inputStream()).length)
        var given = 0L
        val endless = object : InputStream() {
            override fun read() = 'x'.code
            override fun read(b: ByteArray, off: Int, len: Int): Int {
                b.fill('x'.code.toByte(), off, off + len)
                given += len
                return len
            }
        }
        val error = assertThrows(ClipboardRefused::class.java) { readClipText(endless) }
        assertEquals(ClipboardRefused.Reason.PASTE_TOO_LARGE, error.reason)
        assertTrue("$given bytes were read", given <= MAX_PASTE_BYTES + 64 * 1024)
    }

    @Test fun aPasteOverTheLimitOrCutShortChangesNothing() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
        session.selectAll()
        val tooLong = ByteArray(MAX_PASTE_BYTES + 1) { 'x'.code.toByte() }
        val broken = object : InputStream() {
            override fun read(): Int = throw IOException("the provider went away")
        }
        val cases = listOf(
            Triple("a stream over the limit", behind({ readClipText(tooLong.inputStream()) }), ClipboardRefused.Reason.PASTE_TOO_LARGE),
            // Two bytes each, so over the limit although the character count is not.
            Triple(
                "text over the limit",
                MemoryClipboard().apply { held = "é".repeat(MAX_PASTE_BYTES / 2 + 1) },
                ClipboardRefused.Reason.PASTE_TOO_LARGE,
            ),
            Triple("a stream that fails", behind({ readClipText(broken) }), ClipboardRefused.Reason.NOT_PASTED),
        )
        for ((what, from, reason) in cases) {
            assertEquals(what, listOf(reason), reasons(paste(session, from)))
            assertEquals(what, "keep", session.index.text)
            assertEquals(what, Pos(0, 0) to Pos(0, 4), session.start to session.end)
            assertFalse(what, core.isDirty(session.doc))
        }
        assertEquals(emptyList<RuntimeException>(), paste(session, behind({ readClipText("pasted".byteInputStream()) })))
        assertEquals("pasted", session.index.text)
    }

    /** A stream that gives nothing until [release], or until closed if it can be. */
    private class Stalling(private val closable: Boolean = false) : InputStream() {
        private val gate = CountDownLatch(1)
        @Volatile var closed = false
        @Volatile var finished = false
        private var given = false

        override fun read(): Int {
            gate.await()
            if (closed && closable) throw IOException("closed")
            if (given) return -1.also { finished = true }
            given = true
            return 'z'.code
        }

        override fun close() {
            closed = true
            if (closable) gate.countDown()
        }

        fun release() = gate.countDown()

        fun clip() = ClipContent.Stream({ readClipText(this) }, ::close)
    }

    private fun clipboardOf(content: ClipContent) = object : MemoryClipboard() {
        override fun get() = content
    }

    @Test fun aStalledPasteIsAbandonedAtTheTimeLimitWithoutBlockingTheCaller() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
        // It cannot be closed out of its read, as a pipe from a hung provider may not be.
        val stalled = Stalling()
        val waiting = ArrayList<Boolean>()
        val refused = ArrayList<RuntimeException>()
        var ticks = 0
        val started = System.nanoTime()
        runBlocking {
            val paster = Paster(this, Dispatchers.IO, { session }, { waiting += it }, { refused += it }, timeoutMillis = 800)
            paster.paste(clipboardOf(stalled.clip()))
            assertEquals("Nothing is said at first", emptyList<Boolean>(), waiting)
            // This thread stands for the main thread, and it goes on running while the read hangs.
            while (refused.isEmpty() && ticks < 500) {
                delay(20)
                ticks++
            }
        }
        val millis = (System.nanoTime() - started) / 1_000_000
        assertEquals(listOf(ClipboardRefused.Reason.PASTE_TIMED_OUT), reasons(refused))
        assertTrue("Took $millis ms", millis in 700..4_000)
        assertTrue("$ticks ticks", ticks > 10)
        assertEquals("Shown after the delay, then taken away", listOf(true, false), waiting)
        assertTrue("The read was told to stop", stalled.closed)
        stalled.release()
        assertEquals("keep", session.index.text)
        assertFalse(core.isDirty(session.doc))
    }

    @Test fun aWaitingPasteCanBeCancelledAndSaysNothing() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
        val stalled = Stalling(closable = true)
        val waiting = ArrayList<Boolean>()
        val refused = ArrayList<RuntimeException>()
        runBlocking {
            val paster = Paster(this, Dispatchers.IO, { session }, { waiting += it }, { refused += it })
            paster.paste(clipboardOf(stalled.clip()))
            delay(PASTE_INDICATOR_DELAY_MS + 200)
            paster.cancel()
        }
        assertEquals(listOf(true, false), waiting)
        assertTrue(stalled.closed)
        assertEquals(emptyList<RuntimeException>(), refused)
        assertEquals("keep", session.index.text)
    }

    @Test fun aPasteArrivingAfterAChangeIsDroppedWithAReason() {
        val changes = mapOf<String, (EditorSession) -> Unit>(
            "typing" to { it.insert("!") },
            "moving the caret" to { it.select(Pos(0, 0)) },
            "selecting" to { it.select(Pos(0, 0), Pos(0, 4)) },
            "typing and undoing it" to {
                it.insert("!")
                it.undo()
            },
        )
        for ((what, change) in changes) {
            val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep"))))
            session.select(Pos(0, 4))
            val slow = Stalling()
            val refused = ArrayList<RuntimeException>()
            var after = ""
            runBlocking {
                val paster = Paster(this, Dispatchers.IO, { session }, {}, { refused += it })
                paster.paste(clipboardOf(slow.clip()))
                change(session)
                after = session.index.text
                slow.release()
            }
            assertEquals(what, listOf(ClipboardRefused.Reason.PASTE_OUTDATED), reasons(refused))
            assertEquals(what, after, session.index.text)
        }
    }

    @Test fun aPasteArrivingAfterAnotherDocumentOpenedGoesNowhere() {
        val first = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("first"))))
        val second = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("second"))))
        var open = first
        val slow = Stalling()
        val refused = ArrayList<RuntimeException>()
        runBlocking {
            val paster = Paster(this, Dispatchers.IO, { open }, {}, { refused += it })
            paster.paste(clipboardOf(slow.clip()))
            open = second
            slow.release()
        }
        assertEquals(listOf(ClipboardRefused.Reason.PASTE_OUTDATED), reasons(refused))
        assertEquals("first" to "second", first.index.text to second.index.text)
    }

    @Test fun anotherPasteTakesThePlaceOfAWaitingOne() {
        val session = EditorSession(core, core.openDocx(Fixtures.docx(Fixtures.paragraph("keep "))))
        session.select(Pos(0, 5))
        val stalled = Stalling(closable = true)
        val refused = ArrayList<RuntimeException>()
        runBlocking {
            val paster = Paster(this, Dispatchers.IO, { session }, {}, { refused += it })
            paster.paste(clipboardOf(stalled.clip()))
            delay(100) // The first read is under way.
            paster.paste(MemoryClipboard().apply { held = "this" })
        }
        assertEquals("keep this", session.index.text)
        assertTrue(stalled.closed)
        assertEquals(emptyList<RuntimeException>(), refused)
    }

    /** Bold must judge the whole selection, fetching it a few pages at a time. */
    @Test fun aToggleOverManyPagesLooksAtAllOfThem() {
        val asked = ArrayList<Long>()
        val spy = object : NlNative by JniNative {
            override fun docLayoutRange(ctx: Long, doc: Long, width: Int, yFrom: Long, yTo: Long, out: LongArray): Int {
                asked += yTo - yFrom
                return JniNative.docLayoutRange(ctx, doc, width, yFrom, yTo, out)
            }
        }
        NightlifeCore(spy).use { spied ->
            val bold = "<w:p><w:r><w:rPr><w:b/></w:rPr><w:t>bold</w:t></w:r></w:p>"
            val body = bold.repeat(150) + Fixtures.paragraph("plain") + Fixtures.paragraph("") + bold.repeat(150)
            val session = EditorSession(spied, spied.openDocx(Fixtures.docx(body)))
            val pageHeight = session.geometry.list.pageHeight
            asked.clear()
            session.selectAll()
            session.toggle(1)
            val boldRuns = { Regex("<w:b\\s*/>").findAll(Fixtures.documentXml(spied.saveDocx(session.doc))).count() }
            assertEquals("One plain run in the middle, so bold goes on", 301, boldRuns())
            assertTrue("A range of ${asked.max()}", asked.max() <= maxOf(2L * pageHeight, 1_600_000L))
            session.toggle(1)
            assertEquals("All bold, so it comes off", 0, boldRuns())
        }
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
        var ranged = 0
        val spy = object : NlNative by JniNative {
            override fun docLayoutRange(ctx: Long, doc: Long, width: Int, yFrom: Long, yTo: Long, out: LongArray): Int {
                ranged++
                return JniNative.docLayoutRange(ctx, doc, width, yFrom, yTo, out)
            }
        }
        NightlifeCore(spy).use { spied ->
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
