package org.nightlife.nightword.files

import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.security.MessageDigest

/** A destination that a save reads and overwrites. Calls block and may throw. */
interface SaveTarget {
    fun open(): InputStream

    /** Replaces the content with [content], flushed and synced as far as the destination allows. */
    fun overwrite(content: InputStream)
}

/**
 * A save that did not happen. With [keptCopy] null the destination holds what it held before;
 * otherwise it could not be put back, and [keptCopy] is the earlier content.
 */
class SaveFailed(val keptCopy: File?, cause: Throwable) : IOException(cause.message, cause)

/**
 * Writes [bytes] over [target] so that a failure does not cost the old content. The old content is
 * first copied to [backup], the result is read back, and anything short of the same length and hash
 * puts the copy back. Returning means the destination holds [bytes].
 */
fun safeSave(target: SaveTarget, bytes: ByteArray, backup: File) {
    try {
        backup.parentFile?.mkdirs()
        FileOutputStream(backup).use { out ->
            target.open().use { it.copyTo(out) }
            out.fd.sync()
        }
    } catch (e: Exception) {
        // Without a copy nothing is overwritten.
        backup.delete()
        throw SaveFailed(null, e)
    }
    try {
        target.overwrite(bytes.inputStream())
        if (fingerprint(target.open()) != fingerprint(bytes.inputStream())) {
            throw IOException("What was written does not read back the same")
        }
    } catch (e: Exception) {
        val restored = try {
            backup.inputStream().use(target::overwrite)
            fingerprint(target.open()) == fingerprint(backup.inputStream())
        } catch (again: Exception) {
            e.addSuppressed(again)
            false
        }
        if (restored) {
            backup.delete()
            throw SaveFailed(null, e)
        }
        // Out of the way of the next save, which would otherwise copy the damaged file over it.
        val kept = File(backup.parentFile, "previous-${System.currentTimeMillis()}.docx")
        throw SaveFailed(if (backup.renameTo(kept)) kept else backup, e)
    }
    backup.delete()
}

/** Length and SHA-256. */
private fun fingerprint(stream: InputStream): Pair<Long, String> = stream.use {
    val digest = MessageDigest.getInstance("SHA-256")
    val chunk = ByteArray(64 * 1024)
    var length = 0L
    while (true) {
        val count = it.read(chunk)
        if (count < 0) break
        digest.update(chunk, 0, count)
        length += count
    }
    length to digest.digest().joinToString("") { byte -> "%02x".format(byte) }
}
