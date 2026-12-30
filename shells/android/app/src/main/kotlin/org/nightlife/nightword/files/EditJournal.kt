package org.nightlife.nightword.files

import org.nightlife.nightword.bridge.Edit
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.RandomAccessFile
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.zip.CRC32

/**
 * The open document as it would have to be rebuilt after the process ends: one file holding what the
 * document was made from, followed by every edit committed since, appended as it happens. [start]
 * replaces the file in one rename, so a base can never be paired with the edits of another.
 *
 * With a pristine base, the very bytes the document was opened from, or none for a new document,
 * replaying the edits repeats what the core did, undo history included. A base that is a later
 * snapshot (compaction, or after a failed write) has no history behind it, and only what needs none
 * is appended to it.
 *
 * An append is in the file when the call returns, which is all that the death of the process needs.
 * For the death of the machine it is also synced, on another thread, within [SYNC_DELAY_MS] plus the
 * time of the sync; edits arriving meanwhile share it.
 *
 * One thread owns the object.
 */
class EditJournal(
    private val file: File,
    private val syncDirectory: (File) -> Unit = ::syncDirectoryIfPossible,
    private val synced: () -> Unit = {},
) {
    /**
     * What an earlier run left. An empty [base] is a new document. [unsaved]: it is more than what is
     * in the document's file. [truncated]: the last edit is there only in part and is left out.
     */
    class Recovered(
        val name: String?,
        val base: ByteArray,
        val edits: List<Edit>,
        val unsaved: Boolean,
        val truncated: Boolean,
    ) {
        /** False if rebuilding would only give back what is already saved. */
        val worthRecovering: Boolean get() = unsaved || truncated
    }

    private var out: FileOutputStream? = null
    private var pristine = false
    /** With a snapshot for a base: for each edit since that is still in effect, whether it changed text. */
    private val effective = ArrayList<Boolean>()
    private val syncPending = AtomicBoolean()

    val isOpen: Boolean get() = out != null
    /** Edits appended since the base was written. */
    var records = 0
        private set
    /** Whether there are edits since the last [markClean]. */
    private var changedSinceClean = false
    private var name: String? = null

    /** Replaces the journal with a base and no edits. [dirty]: the base itself is unsaved. */
    fun start(base: ByteArray, name: String?, dirty: Boolean, pristine: Boolean) {
        close()
        val dir = file.parentFile!!
        if (!dir.isDirectory && !dir.mkdirs()) throw IOException("Private storage could not be written")
        val temporary = File(dir, file.name + ".new")
        val stream = FileOutputStream(temporary)
        try {
            val header = ByteArrayOutputStream()
            DataOutputStream(header).run {
                writeInt(MAGIC)
                writeBoolean(dirty)
                writeBoolean(pristine)
                writeUTF(name.orEmpty().take(MAX_NAME))
                writeInt(base.size)
            }
            stream.write(header.toByteArray())
            stream.write(base)
            stream.fd.sync()
            if (!temporary.renameTo(file)) throw IOException("The edit journal could not be replaced")
        } catch (e: IOException) {
            stream.close()
            temporary.delete()
            throw e
        }
        syncDirectory(dir)
        out = stream
        this.pristine = pristine
        this.name = name
    }

    /**
     * Goes on appending to the journal an earlier run left, after its last whole record. False if there
     * is none that can be read.
     */
    fun resume(): Boolean {
        close()
        val found = parse() ?: return false
        RandomAccessFile(file, "rw").use { it.setLength(found.whole) }
        out = FileOutputStream(file, true)
        pristine = found.pristine
        records = found.recovered.edits.size
        changedSinceClean = found.recovered.unsaved
        name = found.recovered.name
        return true
    }

    /**
     * Records [edit]. False, with nothing written, if the journal is not open or the edit needs history
     * from before its snapshot: the caller then starts again from a new one.
     */
    fun append(edit: Edit): Boolean {
        if (out == null) return false
        if (!pristine) {
            when (edit) {
                // Only an undo of a text change recorded here is sure to have its step in a replay: a
                // format change that changed nothing may not be one.
                Edit.Undo -> if (effective.removeLastOrNull() != true) return false
                Edit.Redo -> return false
                is Edit.Transaction -> effective += edit.changesText
            }
        }
        write(record(edit))
        records++
        changedSinceClean = true
        return true
    }

    /** Notes that the document as it stands is what its file, now called [name], holds. */
    fun markClean(name: String?) {
        if (out == null || (!changedSinceClean && name == this.name)) return
        write(framed { data ->
            data.writeByte(CLEAN)
            data.writeUTF(name.orEmpty().take(MAX_NAME))
        })
        changedSinceClean = false
        this.name = name
    }

    fun read(): Recovered? = parse()?.recovered

    fun close() {
        out?.let { runCatching { it.close() } }
        out = null
        effective.clear()
        records = 0
        changedSinceClean = false
    }

    fun delete() {
        close()
        file.delete()
    }

    /** Keeps a journal that could not be rebuilt, out of the way. */
    fun setAside() {
        close()
        file.renameTo(File(file.parentFile, "unreadable.journal"))
    }

    private fun write(bytes: ByteArray) {
        val stream = out ?: return
        stream.write(bytes)
        if (syncPending.compareAndSet(false, true)) {
            scheduler.schedule({
                syncPending.set(false)
                // A journal replaced meanwhile is closed; its successor was synced before the rename.
                runCatching { stream.fd.sync() }.onSuccess { synced() }
            }, SYNC_DELAY_MS, TimeUnit.MILLISECONDS)
        }
    }

    /** Length, CRC-32, payload. */
    private fun framed(payload: (DataOutputStream) -> Unit): ByteArray {
        val bytes = ByteArrayOutputStream().also { payload(DataOutputStream(it)) }.toByteArray()
        val whole = ByteArrayOutputStream()
        DataOutputStream(whole).run {
            writeInt(bytes.size)
            writeInt(CRC32().apply { update(bytes) }.value.toInt())
            write(bytes)
        }
        return whole.toByteArray()
    }

    private fun record(edit: Edit): ByteArray = framed { data ->
        when (edit) {
            Edit.Undo -> data.writeByte(UNDO)
            Edit.Redo -> data.writeByte(REDO)
            is Edit.Transaction -> {
                data.writeByte(TRANSACTION)
                data.writeInt(edit.ops.size)
                for (op in edit.ops) {
                    data.writeByte(if (op is Edit.Insert) INSERT else if (op is Edit.Delete) DELETE else FORMAT)
                    data.writeInt(op.para)
                    data.writeInt(op.byteOffset)
                    when (op) {
                        is Edit.Insert -> op.text.encodeToByteArray().let { data.writeInt(it.size); data.write(it) }
                        is Edit.Delete -> data.writeInt(op.byteLength)
                        is Edit.Format -> {
                            data.writeInt(op.byteLength)
                            data.writeInt(op.mask)
                            data.writeInt(op.values)
                        }
                    }
                }
            }
        }
    }

    /** [whole] is the length of the file up to its last whole record. */
    private class Parsed(val recovered: Recovered, val pristine: Boolean, val whole: Long)

    private fun parse(): Parsed? {
        if (!file.isFile) return null
        return try {
            parse(file.readBytes())
        } catch (e: IOException) {
            null
        }
    }

    private fun parse(bytes: ByteArray): Parsed {
        val data = DataInputStream(ByteArrayInputStream(bytes))
        if (data.readInt() != MAGIC) throw IOException("Not an edit journal")
        var unsaved = data.readBoolean()
        val pristine = data.readBoolean()
        var name = data.readUTF().ifEmpty { null }
        val base = ByteArray(data.readInt().also { if (it < 0 || it > data.available()) throw IOException("Cut short") })
        data.readFully(base)
        val edits = ArrayList<Edit>()
        var whole = bytes.size - data.available()
        var truncated = false
        while (data.available() > 0) {
            val payload = payload(data)
            val record = payload?.let { DataInputStream(ByteArrayInputStream(it)) }
            try {
                when (record?.readByte()?.toInt()) {
                    TRANSACTION -> edits += transaction(record)
                    UNDO -> edits += Edit.Undo
                    REDO -> edits += Edit.Redo
                    CLEAN -> name = record.readUTF().ifEmpty { null }
                    else -> truncated = true
                }
            } catch (e: IOException) {
                truncated = true
            }
            if (truncated) break
            unsaved = payload!![0].toInt() != CLEAN
            whole = bytes.size - data.available()
        }
        return Parsed(Recovered(name, base, edits, unsaved, truncated), pristine, whole.toLong())
    }

    /** The next record's payload, or null if it is not whole. */
    private fun payload(data: DataInputStream): ByteArray? {
        if (data.available() < 8) return null
        val length = data.readInt()
        val crc = data.readInt()
        if (length <= 0 || length > data.available()) return null
        val bytes = ByteArray(length)
        data.readFully(bytes)
        return bytes.takeIf { CRC32().apply { update(it) }.value.toInt() == crc }
    }

    private fun transaction(data: DataInputStream) = Edit.Transaction(
        List(data.readInt()) {
            val kind = data.readByte().toInt()
            val para = data.readInt()
            val at = data.readInt()
            when (kind) {
                INSERT -> Edit.Insert(para, at, ByteArray(data.readInt()).also(data::readFully).decodeToString())
                DELETE -> Edit.Delete(para, at, data.readInt())
                FORMAT -> Edit.Format(para, at, data.readInt(), data.readInt(), data.readInt())
                else -> throw IOException("Unknown operation")
            }
        },
    )

    companion object {
        const val SYNC_DELAY_MS = 50L
        private const val MAGIC = 0x4E574A31
        private const val MAX_NAME = 1_000
        private const val TRANSACTION = 1
        private const val UNDO = 2
        private const val REDO = 3
        private const val CLEAN = 4
        private const val INSERT = 1
        private const val DELETE = 2
        private const val FORMAT = 3

        private val scheduler: ScheduledExecutorService = Executors.newSingleThreadScheduledExecutor { work ->
            Thread(work, "journal-sync").apply { isDaemon = true }
        }
    }
}
