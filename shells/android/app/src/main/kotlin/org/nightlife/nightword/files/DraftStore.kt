package org.nightlife.nightword.files

import java.io.File
import java.io.FileOutputStream
import java.io.IOException

/**
 * The one unsaved document, kept in private storage so that it outlives the process. A draft is there
 * exactly as long as there are changes the user has neither saved nor discarded.
 */
class DraftStore(private val dir: File) {
    class Draft(val name: String?, val file: File)

    private val document = File(dir, "draft.docx")
    private val name = File(dir, "name")

    fun read(): Draft? =
        if (document.isFile) Draft(name.takeIf { it.isFile }?.readText()?.ifEmpty { null }, document) else null

    fun write(bytes: ByteArray, documentName: String?) {
        dir.mkdirs()
        replace(name, (documentName ?: "").encodeToByteArray())
        replace(document, bytes)
    }

    fun delete() {
        document.delete()
        name.delete()
    }

    /** Keeps a draft the core cannot open, out of the way. */
    fun setAside() {
        document.renameTo(File(dir, "unreadable.docx"))
        name.delete()
    }

    /** A process ending part-way leaves the old file, not half of the new one. */
    private fun replace(file: File, bytes: ByteArray) {
        val next = File(dir, file.name + ".new")
        FileOutputStream(next).use {
            it.write(bytes)
            it.fd.sync()
        }
        if (!next.renameTo(file)) throw IOException("The draft could not be replaced")
    }
}
