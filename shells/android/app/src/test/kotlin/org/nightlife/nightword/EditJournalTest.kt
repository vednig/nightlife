package org.nightlife.nightword

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.nightlife.nightword.bridge.Edit
import org.nightlife.nightword.files.EditJournal
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

/** The file format alone. That replaying it gives the document back is in [CoreContractChecks]. */
class EditJournalTest {
    @get:Rule val folder = TemporaryFolder()

    private val base = "a snapshot".encodeToByteArray()
    private val file get() = File(folder.root, "draft/journal")

    private fun typed(text: String) = Edit.Transaction(listOf(Edit.Insert(0, 0, text)))
    private val bold = Edit.Transaction(listOf(Edit.Format(0, 0, 1, 1, 1)))

    private fun texts() = EditJournal(file).read()!!.edits.map { edit ->
        if (edit is Edit.Transaction) edit.ops.joinToString { if (it is Edit.Insert) it.text else it.javaClass.simpleName }
        else edit.toString()
    }

    @Test fun anAppendIsInTheFileWhenItReturns() {
        val journal = EditJournal(file)
        journal.start(base, "report.docx", dirty = false, pristine = true)
        assertFalse(EditJournal(file).read()!!.worthRecovering)
        assertTrue(journal.append(typed("é€")))
        assertTrue(journal.append(Edit.Transaction(listOf(Edit.Delete(1, 2, 3), Edit.Format(4, 5, 6, 7, 0)))))
        val left = EditJournal(file).read()!!
        assertEquals("report.docx", left.name)
        assertArrayEquals(base, left.base)
        assertTrue(left.worthRecovering)
        assertEquals("é€", ((left.edits[0] as Edit.Transaction).ops.single() as Edit.Insert).text)
        val (delete, format) = (left.edits[1] as Edit.Transaction).ops
        assertEquals(listOf(1, 2, 3), (delete as Edit.Delete).let { listOf(it.para, it.byteOffset, it.byteLength) })
        assertEquals(listOf(4, 5, 6, 7, 0), (format as Edit.Format).let { listOf(it.para, it.byteOffset, it.byteLength, it.mask, it.values) })
    }

    @Test fun aRecordCutShortIsLeftOutAndSaidToBe() {
        val journal = EditJournal(file)
        journal.start(base, null, dirty = false, pristine = true)
        journal.append(typed("kept"))
        val whole = file.length()
        journal.append(typed("lost"))
        for (length in whole + 1 until file.length()) {
            val cut = File(folder.root, "cut").apply { writeBytes(this@EditJournalTest.file.readBytes().copyOf(length.toInt())) }
            val left = EditJournal(cut).read()!!
            assertEquals(1, left.edits.size)
            assertTrue("$length", left.truncated)
        }
        val damaged = file.readBytes().also { it[it.lastIndex]++ }
        file.writeBytes(damaged)
        assertEquals(listOf("kept"), texts())
    }

    @Test fun onAPristineBaseUndoAndRedoAreRecordedAsTheyCome() {
        val journal = EditJournal(file)
        journal.start(base, null, dirty = false, pristine = true)
        for (edit in listOf(typed("one"), Edit.Undo, Edit.Redo, bold, Edit.Undo)) assertTrue(journal.append(edit))
        assertEquals(listOf("one", "Undo", "Redo", "Format", "Undo"), texts())
    }

    @Test fun onASnapshotOnlyTheUndoOfATextEditRecordedSinceIsExpressible() {
        val journal = EditJournal(file)
        journal.start(base, null, dirty = false, pristine = false)
        assertFalse("Nothing to undo since the snapshot", journal.append(Edit.Undo))
        assertFalse(journal.append(Edit.Redo))
        journal.append(typed("one"))
        journal.append(typed("two"))
        assertTrue(journal.append(Edit.Undo))
        assertTrue(journal.append(Edit.Undo))
        assertFalse(journal.append(Edit.Undo))
        journal.append(bold)
        assertFalse("A format change may not be an undo step", journal.append(Edit.Undo))
        assertEquals(listOf("one", "two", "Undo", "Undo", "Format"), texts())
    }

    @Test fun aCleanMarkMeansNothingToRecoverUntilTheNextEdit() {
        val journal = EditJournal(file)
        journal.start(base, "Untitled", dirty = false, pristine = true)
        journal.append(typed("one"))
        journal.markClean("saved.docx")
        val length = file.length()
        journal.markClean("saved.docx")
        assertEquals("Marked once", length, file.length())
        val left = EditJournal(file).read()!!
        assertFalse(left.worthRecovering)
        assertEquals("saved.docx", left.name)
        journal.append(typed("two"))
        assertTrue(EditJournal(file).read()!!.worthRecovering)
        journal.markClean("saved.docx")
        journal.markClean("renamed.docx")
        assertEquals("A save under another name, with no edits, is still noted", "renamed.docx", EditJournal(file).read()!!.name)
    }

    @Test fun aResumedJournalDropsATornRecordAndGoesOn() {
        val first = EditJournal(file)
        first.start(base, null, dirty = false, pristine = true)
        first.append(typed("one"))
        file.appendBytes(byteArrayOf(0, 0, 1))
        val second = EditJournal(file)
        assertTrue(second.resume())
        assertEquals(1, second.records)
        assertTrue(second.append(typed("two")))
        assertEquals(listOf("one", "two"), texts())
        assertFalse(EditJournal(file).read()!!.truncated)
        assertFalse(EditJournal(File(folder.root, "none")).resume())
    }

    @Test fun aNewBaseReplacesTheEdits() {
        val journal = EditJournal(file)
        journal.start(base, "a", dirty = false, pristine = true)
        journal.append(typed("one"))
        journal.start("another".encodeToByteArray(), "b", dirty = true, pristine = false)
        val left = EditJournal(file).read()!!
        assertEquals("b", left.name)
        assertEquals("another", left.base.decodeToString())
        assertEquals(0, left.edits.size)
        assertTrue(left.worthRecovering)
        journal.delete()
        assertNull(EditJournal(file).read())
        assertFalse("A deleted journal takes no edits", journal.append(typed("x")))
    }

    @Test fun appendsAreSyncedSoonAfterAndShareASync() {
        val done = CountDownLatch(1)
        var syncs = 0
        val journal = EditJournal(file, synced = { syncs++; done.countDown() })
        journal.start(base, null, dirty = false, pristine = true)
        val started = System.nanoTime()
        repeat(20) { journal.append(typed("k")) }
        assertTrue("No sync", done.await(2, TimeUnit.SECONDS))
        val waited = TimeUnit.NANOSECONDS.toMillis(System.nanoTime() - started)
        // The delay is what the code chooses; the rest is this machine's disk and scheduler.
        assertTrue("Synced after $waited ms", waited >= EditJournal.SYNC_DELAY_MS && waited < 1_000)
        Thread.sleep(4 * EditJournal.SYNC_DELAY_MS)
        assertTrue("$syncs syncs for 20 appends", syncs < 5)
    }
}
