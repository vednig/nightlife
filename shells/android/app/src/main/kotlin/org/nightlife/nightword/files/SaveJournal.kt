package org.nightlife.nightword.files

import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.security.MessageDigest
import java.util.Properties
import java.util.concurrent.ConcurrentHashMap

/** A destination that a save reads and overwrites. Calls block and may throw. */
interface SaveTarget {
    fun open(): InputStream

    /** Replaces the content with [content], flushed and synced as far as the destination allows. */
    fun overwrite(content: InputStream)
}

/**
 * A save that did not happen. With [pending] null the destination holds what it held before;
 * otherwise it could not be put back, and [pending] still has the earlier and the new content.
 */
class SaveFailed(val pending: SaveJournal.Pending?, cause: Throwable) : IOException(cause.message, cause)

/**
 * Saves over a destination so that neither a failure nor the end of the process costs the old content.
 * The destination has to be truncated and rewritten, so before it is opened each save writes a
 * directory of its own under [root]: the new bytes, a copy of the old ones, and a journal that says
 * WRITING. The journal says DONE, and the copies go, only once the destination reads back right. A
 * journal still saying WRITING belongs to a save that did not finish; [pending] lists those.
 *
 * Calls block. [syncDirectory] makes a rename durable, as far as the platform lets it.
 */
class SaveJournal(private val root: File, private val syncDirectory: (File) -> Unit = ::syncDirectoryIfPossible) {
    /** A save that was not finished: [previous] is what [uri] held, [next] what it was to hold. */
    class Pending(val dir: File, val uri: String, val name: String?, val previous: File, val next: File)

    /**
     * Writes [bytes] over [target], which is [uri]. Returning means the destination holds [bytes]; any
     * older unfinished save to it is then moot and is dropped.
     */
    fun save(uri: String, name: String?, target: SaveTarget, bytes: ByteArray) {
        val dir = newDirectory()
        active += dir.path
        try {
            val previous = File(dir, PREVIOUS)
            val next = File(dir, NEXT)
            try {
                if (!dir.mkdirs()) throw IOException("Private storage could not be written")
                writeSynced(next, bytes.inputStream())
                target.open().use { writeSynced(previous, it) }
                writeState(dir, WRITING, uri, name)
            } catch (e: Exception) {
                // Without a copy and a journal nothing is overwritten.
                dir.deleteRecursively()
                throw SaveFailed(null, e)
            }
            // Whatever is thrown past here, or if the process ends, the journal stays.
            try {
                target.overwrite(bytes.inputStream())
                verify(target, next)
            } catch (e: Exception) {
                val restored = try {
                    previous.inputStream().use(target::overwrite)
                    verify(target, previous)
                    true
                } catch (again: Exception) {
                    e.addSuppressed(again)
                    false
                }
                if (!restored) throw SaveFailed(Pending(dir, uri, name, previous, next), e)
                finish(dir, uri, name)
                throw SaveFailed(null, e)
            }
            finish(dir, uri, name)
        } finally {
            active -= dir.path
        }
        resolve(uri)
    }

    /**
     * Unfinished saves, oldest first: the oldest holds the last content known to be whole. Also clears
     * away what needs no decision: a finished save, or one that never reached the destination.
     */
    fun pending(): List<Pending> = root.listFiles().orEmpty()
        .filter { it.isDirectory && it.path !in active }
        .sortedBy { it.name }
        .mapNotNull { dir ->
            val journal = readState(dir)
            val uri = journal?.getProperty("uri")
            val previous = File(dir, PREVIOUS)
            val next = File(dir, NEXT)
            if (journal?.getProperty("state") != WRITING || uri == null || !previous.isFile || !next.isFile) {
                dir.deleteRecursively()
                null
            } else {
                Pending(dir, uri, journal.getProperty("name")?.ifEmpty { null }, previous, next)
            }
        }

    /** The user has dealt with [uri]: the file holds what they want, or the copy is saved elsewhere. */
    fun resolve(uri: String) {
        pending().filter { it.uri == uri }.forEach { finish(it.dir, it.uri, it.name) }
    }

    /** Drops one entry, for an attempt whose copy is of an already damaged file. */
    fun discard(entry: Pending) = finish(entry.dir, entry.uri, entry.name)

    private fun finish(dir: File, uri: String, name: String?) {
        // Should this fail the journal still says WRITING and the user is asked once more: harmless.
        runCatching { writeState(dir, DONE, uri, name) }
        dir.deleteRecursively()
    }

    private fun newDirectory(): File {
        var stamp = System.currentTimeMillis()
        while (true) {
            val dir = File(root, "%015d".format(stamp))
            if (!dir.exists()) return dir
            stamp++
        }
    }

    private fun writeState(dir: File, state: String, uri: String, name: String?) {
        val journal = Properties()
        journal["state"] = state
        journal["uri"] = uri
        journal["name"] = name ?: ""
        journal["previous"] = File(dir, PREVIOUS).path
        journal["next"] = File(dir, NEXT).path
        val temporary = File(dir, "$JOURNAL.new")
        FileOutputStream(temporary).use {
            journal.store(it, null)
            it.fd.sync()
        }
        if (!temporary.renameTo(File(dir, JOURNAL))) throw IOException("The save journal could not be written")
        syncDirectory(dir)
        syncDirectory(root)
    }

    private fun readState(dir: File): Properties? = runCatching {
        Properties().apply { FileInputStream(File(dir, JOURNAL)).use { load(it) } }
    }.getOrNull()

    private fun writeSynced(file: File, content: InputStream) {
        FileOutputStream(file).use {
            content.copyTo(it)
            it.fd.sync()
        }
    }

    private fun verify(target: SaveTarget, expected: File) {
        if (fingerprint(target.open()) != fingerprint(expected.inputStream())) {
            throw IOException("What was written does not read back the same")
        }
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

    private companion object {
        const val JOURNAL = "journal"
        const val PREVIOUS = "previous.docx"
        const val NEXT = "next.docx"
        const val WRITING = "WRITING"
        const val DONE = "DONE"

        /** Saves this process is in the middle of, which are not unfinished ones. */
        val active: MutableSet<String> = ConcurrentHashMap.newKeySet()
    }
}

/** Android needs `Os.fsync` for a directory and passes its own; this serves the host JVM. */
fun syncDirectoryIfPossible(dir: File) {
    runCatching { java.io.RandomAccessFile(dir, "r").use { it.fd.sync() } }
}
