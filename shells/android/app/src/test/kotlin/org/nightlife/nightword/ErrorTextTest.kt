package org.nightlife.nightword

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.editor.ClipboardRefused
import org.nightlife.nightword.editor.ErrorText
import org.nightlife.nightword.editor.logSummary
import org.nightlife.nightword.files.SaveFailed
import org.nightlife.nightword.files.SaveJournal
import org.nightlife.nightword.files.SaveTarget
import java.io.File
import java.io.FileNotFoundException
import java.io.IOException
import java.io.InputStream
import javax.xml.parsers.DocumentBuilderFactory

/** What the user and the log are told about a failure, composed from the app's own strings. */
class ErrorTextTest {
    @get:Rule val folder = TemporaryFolder()

    private val names = R.string::class.java.fields.associate { it.getInt(null) to it.name }
    private val strings: Map<String, String> = DocumentBuilderFactory.newInstance().newDocumentBuilder()
        .parse(File("src/main/res/values/strings.xml")).getElementsByTagName("string").let { nodes ->
            (0 until nodes.length).associate {
                val node = nodes.item(it)
                node.attributes.getNamedItem("name").nodeValue to node.textContent.replace("\\'", "'")
            }
        }
    private val errors = ErrorText { id, args ->
        val value = strings.getValue(names.getValue(id))
        if (args.isEmpty()) value else value.format(*args)
    }

    private val notSaved = "The file was not saved and is as it was before. Your changes are still open and unsaved. "
    private val notOpened = "The file could not be opened. "
    private val path = "/storage/emulated/0/Private/diary.docx"
    private val address = "content://com.example.cloud/account/jane@example.com/document/7"

    @Test fun aSaveThatFailsSaysSoWithoutTheProvidersWords() {
        var held = "old".toByteArray()
        var writes = 0
        val target = object : SaveTarget {
            override fun open(): InputStream = held.inputStream()
            override fun overwrite(content: InputStream) {
                held = content.readBytes()
                if (writes++ == 0) throw IOException("provider stopped")
            }
        }
        try {
            SaveJournal(folder.newFolder()).save("uri", "a.docx", target, "new".toByteArray())
            fail("The save should have failed")
        } catch (e: SaveFailed) {
            assertEquals(null, e.pending)
            assertEquals(notSaved + "Try again, or use Save As to choose another file.", errors.saveFailed(e))
        }
    }

    @Test fun aSaveNamesAReasonOnlyWhenTheFailureShowsIt() {
        fun saved(cause: Exception) = errors.saveFailed(SaveFailed(null, cause))
        assertEquals(notSaved + "There is not enough free space.",
            saved(IOException("write failed: ENOSPC (No space left on device)")))
        assertEquals(notSaved + "NightWord is not allowed to write this file. Use Save As to choose another.",
            saved(FileNotFoundException("$path: open failed: EACCES (Permission denied)")))
        assertEquals(notSaved + "NightWord is not allowed to write this file. Use Save As to choose another.",
            saved(SecurityException("Permission Denial: writing $address from pid=1, uid=10234")))
        assertEquals(notSaved + "The file could not be found. Use Save As to choose another.",
            saved(FileNotFoundException("$path: open failed: ENOENT (No such file or directory)")))
        assertEquals(notSaved + "Try again, or use Save As to choose another file.",
            saved(IllegalStateException("java.lang.NullPointerException at $path")))
    }

    @Test fun anOpenThatFailsKeepsTheEnginesSentenceAndNothingElse() {
        val damaged = "This file is damaged or is not a DOCX document, so it cannot be opened."
        assertEquals(notOpened + damaged, errors.openFailed(NightlifeError.Format(damaged)))
        assertEquals(notOpened + "It could not be read. Try again, or choose another file.",
            errors.openFailed(IOException("$path: read failed: EIO (I/O error)")))
        assertEquals(notOpened + "NightWord is not allowed to read it.",
            errors.openFailed(SecurityException("Permission Denial: reading $address")))
        assertEquals(notOpened + "It may have been moved or deleted.",
            errors.openFailed(FileNotFoundException("$path: open failed: ENOENT (No such file or directory)")))
        assertEquals(notOpened + "There is not enough free space to read it.",
            errors.openFailed(IOException("write failed: ENOSPC (No space left on device)")))
    }

    @Test fun anythingUnexpectedGetsAPlainSentence() {
        assertEquals("That did not work. Try again.", errors.of(RuntimeException("java.lang.Foo: $path")))
        assertEquals("That did not work. Try again.", errors.of(IOException()))
    }

    @Test fun everyMessageIsAWholeSentence() {
        val failures = listOf("ENOSPC", "EACCES", "ENOENT", "anything").map { IOException("$path: $it") }
        val messages = failures.map { errors.saveFailed(it) } + failures.map { errors.openFailed(it) } +
            ClipboardRefused.Reason.entries.map { errors.of(ClipboardRefused(it)) } + errors.of(RuntimeException())
        for (message in messages) {
            assertTrue(message, message.first().isUpperCase() && message.endsWith("."))
            assertFalse(message, listOf(path, "diary", "Exception", "%", "provider").any { it in message })
        }
    }

    @Test fun theLogNamesTheFailureAndNotTheFile() {
        val cause = FileNotFoundException("$path: open failed: EACCES (Permission denied)")
        cause.addSuppressed(SecurityException("Permission Denial: reading $address"))
        val line = logSummary(SaveFailed(null, cause))
        for (kept in listOf("SaveFailed", "java.io.FileNotFoundException EACCES", "SecurityException", "ErrorTextTest")) {
            assertTrue("$kept in $line", kept in line)
        }
        for (secret in listOf("diary", "Private", "/storage", "content:", "jane@")) {
            assertFalse("$secret in $line", secret in line)
        }
    }

    @Test fun theLogKeepsTheEnginesNotesWithoutPaths() {
        val error = NightlifeError.Internal("That did not work. Try again.")
        error.initCause(IllegalStateException("bad node in w:tbl near $path for $address"))
        val line = logSummary(error)
        assertTrue(line, "bad node in w:tbl near <path> for <uri>" in line)
        assertFalse(line, "diary" in line || "jane@" in line)
    }
}
