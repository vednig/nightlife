package org.nightlife.nightword

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.nightlife.nightword.files.SaveFailed
import org.nightlife.nightword.files.SaveJournal
import org.nightlife.nightword.files.SaveTarget
import java.io.File
import java.io.IOException
import java.io.InputStream

/** Neither a save that goes wrong nor a process that ends during one may cost the file that was there. */
class SaveJournalTest {
    @get:Rule val folder = TemporaryFolder()

    private val old = "the old document".encodeToByteArray()
    private val new = "the new document, which is longer".encodeToByteArray()

    /** Not an Exception: nothing in the save catches it, so it leaves on disk what a kill would. */
    private class Killed : Error()

    /** A provider holding one file. [onWrite] stands in for each overwrite, by its number from 1. */
    private class Provider(var content: ByteArray) : SaveTarget {
        var writes = 0
        var onWrite: Provider.(Int, ByteArray) -> Unit = { _, bytes -> this.content = bytes }

        override fun open(): InputStream = content.inputStream()

        override fun overwrite(content: InputStream) = onWrite(++writes, content.readBytes())
    }

    private val root get() = File(folder.root, "save")
    private fun journal() = SaveJournal(root)
    private fun SaveJournal.save(target: SaveTarget, bytes: ByteArray = new) = save(URI, "report.docx", target, bytes)

    private fun assertNothingKept() {
        assertEquals(emptyList<Any>(), journal().pending())
        assertEquals(emptyList<String>(), root.list().orEmpty().toList())
    }

    @Test fun aVerifiedSaveReplacesTheFileAndKeepsNothing() {
        val provider = Provider(old)
        journal().save(provider)
        assertArrayEquals(new, provider.content)
        assertNothingKept()
    }

    @Test fun theJournalAndBothVersionsAreOnDiskBeforeTheDestinationIsOpened() {
        val provider = Provider(old)
        provider.onWrite = { _, bytes ->
            val dir = root.listFiles()!!.single()
            val journal = File(dir, "journal").readText()
            assertTrue(journal, journal.contains("state=WRITING") && journal.contains("uri=content"))
            assertArrayEquals(old, File(dir, "previous.docx").readBytes())
            assertArrayEquals(new, File(dir, "next.docx").readBytes())
            content = bytes
        }
        journal().save(provider)
    }

    /** Partial write, a write cut short in silence, flush and read-back. */
    @Test fun eachFailureOfTheWritePutsTheOldFileBack() {
        val failures: Map<String, Provider.(ByteArray) -> Unit> = mapOf(
            "open for writing" to { _ -> throw IOException("no descriptor") },
            "partial write" to { bytes -> content = bytes.copyOf(7); throw IOException("provider stopped") },
            "silent truncation" to { bytes -> content = bytes.copyOf(bytes.size - 1) },
            "flush" to { bytes -> content = bytes.copyOf(bytes.size / 2); throw IOException("flush failed") },
            "wrong content read back" to { bytes -> content = bytes.reversedArray() },
        )
        for ((what, failure) in failures) {
            val provider = Provider(old)
            provider.onWrite = { n, bytes -> if (n == 1) failure(bytes) else content = bytes }
            val error = assertThrows(what, SaveFailed::class.java) { journal().save(provider) }
            assertNull(what, error.pending)
            assertArrayEquals(what, old, provider.content)
            assertNothingKept()
        }
    }

    @Test fun aReadBackThatThrowsPutsTheOldFileBack() {
        var reads = 0
        val provider = Provider(old)
        val flaky = object : SaveTarget by provider {
            // The first read takes the copy; the second is the read-back.
            override fun open(): InputStream = if (++reads == 2) throw IOException("gone") else provider.open()
        }
        assertNull(assertThrows(SaveFailed::class.java) { journal().save(flaky) }.pending)
        assertArrayEquals(old, provider.content)
    }

    @Test fun aFileThatCannotBeReadFirstIsNotTouched() {
        val provider = object : SaveTarget {
            override fun open(): InputStream = throw SecurityException("no access")
            override fun overwrite(content: InputStream) = throw AssertionError("must not be written")
        }
        assertNull(assertThrows(SaveFailed::class.java) { journal().save(provider) }.pending)
        assertNothingKept()
    }

    @Test fun whenTheFileCannotBePutBackBothVersionsStayUntilDealtWith() {
        val provider = Provider(old)
        provider.onWrite = { _, bytes -> content = bytes.copyOf(3); throw IOException("provider stopped") }
        val pending = assertThrows(SaveFailed::class.java) { journal().save(provider) }.pending!!
        assertArrayEquals(old, pending.previous.readBytes())
        val later = journal().pending().single()
        assertEquals(URI, later.uri)
        assertEquals("report.docx", later.name)
        assertArrayEquals(old, later.previous.readBytes())
        assertArrayEquals(new, later.next.readBytes())
    }

    /** Killed after truncating, at several offsets, and after the last byte but before the read-back. */
    @Test fun aKillAtAnyPointOfTheWriteLeavesTheOldFileRecoverable() {
        for (offset in listOf(0, 1, new.size / 2, new.size - 1, new.size)) {
            val provider = Provider(old)
            provider.onWrite = { n, bytes ->
                content = bytes.copyOf(offset)
                if (n == 1) throw Killed()
            }
            assertThrows(Killed::class.java) { journal().save(provider) }
            assertEquals("No restore ran at $offset", 1, provider.writes)

            val next = Provider(provider.content)
            val relaunched = journal()
            val pending = relaunched.pending().single()
            assertArrayEquals("at $offset", old, pending.previous.readBytes())
            assertArrayEquals("at $offset", new, pending.next.readBytes())
            relaunched.save(next, pending.previous.readBytes())
            assertArrayEquals("at $offset", old, next.content)
            assertNothingKept()
        }
    }

    @Test fun aKillDuringTheRestoreStillLeavesTheOldFileRecoverable() {
        val provider = Provider(old)
        provider.onWrite = { n, bytes ->
            content = bytes.copyOf(2)
            if (n == 1) throw IOException("provider stopped") else throw Killed()
        }
        assertThrows(Killed::class.java) { journal().save(provider) }
        assertArrayEquals(old, journal().pending().single().previous.readBytes())
    }

    /** The second save copies the damaged file; the first copy must still be asked about first. */
    @Test fun theOldestCopyComesFirstAndAVerifiedSaveMakesAllOfThemMoot() {
        val provider = Provider(old)
        provider.onWrite = { _, bytes -> content = bytes.copyOf(2); throw Killed() }
        assertThrows(Killed::class.java) { journal().save(provider) }
        assertThrows(Killed::class.java) { journal().save(provider) }
        val pending = journal().pending()
        assertEquals(2, pending.size)
        assertArrayEquals(old, pending.first().previous.readBytes())
        journal().save(Provider(provider.content), old)
        assertNothingKept()
    }

    @Test fun whatNeverReachedTheDestinationOrFinishedIsClearedAway() {
        File(root, "1").apply { mkdirs() }.resolve("previous.docx").writeText("copied, then killed")
        File(root, "2").apply { mkdirs() }.resolve("journal").writeText("state=DONE\nuri=$URI\n")
        assertNothingKept()
    }

    private companion object {
        const val URI = "content://provider/report"
    }
}
