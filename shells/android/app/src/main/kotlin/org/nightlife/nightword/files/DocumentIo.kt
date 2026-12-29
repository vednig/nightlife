package org.nightlife.nightword.files

import android.content.ContentResolver
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.OpenableColumns
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream

/** Byte-level file access through the Storage Access Framework. The core never touches files. */
class DocumentIo(private val resolver: ContentResolver) {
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
     * A grant for one document gives no access to its folder, so there is no sibling to write and
     * rename over it: the document itself is truncated and rewritten, under [safeSave].
     */
    fun target(uri: Uri): SaveTarget = object : SaveTarget {
        override fun open(): InputStream =
            resolver.openInputStream(uri) ?: throw IOException("The provider returned no data")

        override fun overwrite(content: InputStream) {
            val file = resolver.openFileDescriptor(uri, "wt") ?: throw IOException("The provider cannot be written")
            ParcelFileDescriptor.AutoCloseOutputStream(file).use { out ->
                content.copyTo(out)
                out.flush()
                // Not every provider honours "t", and a pipe can be neither cut short nor synced: the
                // read-back is what decides.
                runCatching { out.channel.truncate(out.channel.position()) }
                runCatching { out.fd.sync() }
            }
        }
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
