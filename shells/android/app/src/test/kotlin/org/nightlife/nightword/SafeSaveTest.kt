package org.nightlife.nightword

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.nightlife.nightword.files.DraftStore
import org.nightlife.nightword.files.SaveFailed
import org.nightlife.nightword.files.SaveTarget
import org.nightlife.nightword.files.safeSave
import java.io.File
import java.io.IOException
import java.io.InputStream

/** A save that goes wrong must not cost the file that was there. */
class SafeSaveTest {
    @get:Rule val folder = TemporaryFolder()

    private val old = "the old document".encodeToByteArray()
    private val new = "the new document, which is longer".encodeToByteArray()

    /** A provider holding a file, whose first [failures] writes stop half way. */
    private class Provider(var content: ByteArray, var failures: Int = 0, val silent: Boolean = false) : SaveTarget {
        var writes = 0

        override fun open(): InputStream = content.inputStream()

        override fun overwrite(content: InputStream) {
            val bytes = content.readBytes()
            writes++
            if (failures == 0) {
                this.content = bytes
                return
            }
            failures--
            this.content = bytes.copyOf(bytes.size / 2)
            if (!silent) throw IOException("provider stopped")
        }
    }

    private val backup get() = File(folder.root, "recovery/before-save.docx")

    @Test fun aVerifiedSaveReplacesTheFileAndKeepsNoCopy() {
        val provider = Provider(old)
        safeSave(provider, new, backup)
        assertArrayEquals(new, provider.content)
        assertFalse(backup.exists())
    }

    @Test fun aWriteThatFailsPartWayPutsTheOldFileBack() {
        val provider = Provider(old, failures = 1)
        val error = assertThrows(SaveFailed::class.java) { safeSave(provider, new, backup) }
        assertNull(error.keptCopy)
        assertArrayEquals(old, provider.content)
    }

    @Test fun aWriteThatIsCutShortWithoutAnErrorIsCaughtByReadingBack() {
        val provider = Provider(old, failures = 1, silent = true)
        assertThrows(SaveFailed::class.java) { safeSave(provider, new, backup) }
        assertArrayEquals(old, provider.content)
    }

    @Test fun whenTheFileCannotBePutBackItsContentIsKeptAndSurvivesTheNextSave() {
        val provider = Provider(old, failures = 2)
        val kept = assertThrows(SaveFailed::class.java) { safeSave(provider, new, backup) }.keptCopy!!
        assertArrayEquals(old, kept.readBytes())
        safeSave(provider, new, backup)
        assertArrayEquals(old, kept.readBytes())
    }

    @Test fun aFileThatCannotBeReadFirstIsNotTouched() {
        val provider = object : SaveTarget {
            override fun open(): InputStream = throw SecurityException("no access")
            override fun overwrite(content: InputStream) = throw AssertionError("must not be written")
        }
        assertNull(assertThrows(SaveFailed::class.java) { safeSave(provider, new, backup) }.keptCopy)
    }

    @Test fun aDraftLastsUntilItIsDeleted() {
        val store = DraftStore(File(folder.root, "draft"))
        assertNull(store.read())
        store.write(old, "report.docx")
        store.write(new, "report.docx")
        val draft = DraftStore(File(folder.root, "draft")).read()!!
        assertEquals("report.docx", draft.name)
        assertArrayEquals(new, draft.file.readBytes())
        store.delete()
        assertNull(store.read())
    }
}
