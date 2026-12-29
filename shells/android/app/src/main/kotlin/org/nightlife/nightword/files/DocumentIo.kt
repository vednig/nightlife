package org.nightlife.nightword.files

import android.content.ContentResolver
import android.net.Uri
import android.provider.OpenableColumns
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException

/** Byte-level file access through the Storage Access Framework. The core never touches files. */
class DocumentIo(private val resolver: ContentResolver, filesDir: File) {
    /** Holds the bytes of a save until the provider has accepted them. */
    val recoveryFile = File(filesDir, "recovery/unwritten.docx")

    class TooLarge : IOException()

    fun read(uri: Uri): ByteArray {
        val input = resolver.openInputStream(uri) ?: throw IOException("The provider returned no data")
        input.use {
            val out = ByteArrayOutputStream()
            val chunk = ByteArray(64 * 1024)
            while (true) {
                val n = it.read(chunk)
                if (n < 0) break
                if (out.size() + n > MAX_BYTES) throw TooLarge()
                out.write(chunk, 0, n)
            }
            return out.toByteArray()
        }
    }

    /**
     * SAF has no atomic replace: "wt" truncates and rewrites. A copy is therefore kept in private
     * storage first and removed only after the stream has closed without error.
     */
    fun write(uri: Uri, bytes: ByteArray) {
        recoveryFile.parentFile?.mkdirs()
        recoveryFile.writeBytes(bytes)
        val output = resolver.openOutputStream(uri, "wt") ?: throw IOException("The provider cannot be written")
        output.use {
            it.write(bytes)
            it.flush()
        }
        recoveryFile.delete()
    }

    fun displayName(uri: Uri): String? {
        val fromProvider = runCatching {
            resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
                if (it.moveToFirst()) it.getString(0) else null
            }
        }.getOrNull()
        return fromProvider ?: uri.lastPathSegment?.substringAfterLast('/')
    }

    companion object {
        const val DOCX_MIME = "application/vnd.openxmlformats-officedocument.wordprocessingml.document"
        const val MAX_BYTES = 64 * 1024 * 1024
    }
}
