package org.nightlife.nightword.bridge

import java.util.Collections
import java.util.IdentityHashMap

/** NL_BOUNDARY_*. */
enum class Boundary(val code: Int) {
    GRAPHEME(1),

    /** Every UAX #29 word boundary, on both sides of spaces and punctuation. */
    WORD(2),

    /** Where a word with a letter or digit starts; else the paragraph's edge. */
    WORD_START(3),

    /** Where such a word ends; else the paragraph's edge. */
    WORD_END(4),
}

/** A change the core has committed, in the terms it was asked in. */
sealed interface Edit {
    /** One operation of a transaction. */
    sealed interface Op {
        val para: Int
        val byteOffset: Int
    }

    class Insert(override val para: Int, override val byteOffset: Int, val text: String) : Op
    class Delete(override val para: Int, override val byteOffset: Int, val byteLength: Int) : Op
    class Format(override val para: Int, override val byteOffset: Int, val byteLength: Int, val mask: Int, val values: Int) : Op

    class Transaction(val ops: List<Op>) : Edit {
        val changesText: Boolean get() = ops.any { it !is Format }
    }

    data object Undo : Edit
    data object Redo : Edit
}

/**
 * Checked Kotlin face of nightlife.h. Every call goes through [call], which reads the Blood trap
 * record before trusting the status, because a trapped export returns 0 and 0 means success.
 *
 * A context belongs to the thread that created it, so does this object. The first trap is latched
 * for the library: from then on nothing calls into it again, not even to free buffers or contexts.
 */
class NightlifeCore(private val native: NlNative) : AutoCloseable {
    private val owner = Thread.currentThread()
    private var ctx = 0L
    val abiMajor: Int
    val abiMinor: Int
    /** Told of each committed change before the call that made it returns. Must not throw. */
    var onEdit: ((doc: Long, edit: Edit) -> Unit)? = null
    init {
        trapped()?.let { throw it }
        // JVM threads are foreign to the Blood runtime and must register before calling in.
        native.threadEnter()
        val version = native.abiVersion()
        check(0)
        abiMajor = version ushr 16
        abiMinor = version and 0xffff
        val out = LongArray(1)
        // Range layout and the word boundary kinds are needed; an older core refuses the request.
        call { native.ctxNew(CLIENT_MAJOR, CLIENT_MINOR, out) }
        ctx = out[0]
    }

    override fun close() {
        if (ctx == 0L) return
        requireOwner()
        val handle = ctx
        // A trapped core keeps its memory until the process ends.
        if (trapped() == null) call { native.ctxFree(handle) }
        ctx = 0L
    }

    fun newDocument(): Long = handle { native.docNew(ctx, it) }

    fun openDocx(bytes: ByteArray): Long = handle { native.docOpenDocx(ctx, bytes, it) }

    fun saveDocx(doc: Long): ByteArray = buffer { native.docSaveDocx(ctx, doc, it) }

    fun closeDocument(doc: Long) = call { native.docClose(ctx, doc) }

    fun paragraphs(doc: Long): List<String> {
        val count = handle { native.docParagraphCount(ctx, doc, it) }
        return List(Math.toIntExact(count)) { i ->
            buffer { native.docParagraphText(ctx, doc, i.toLong(), it) }.decodeToString()
        }
    }

    fun fidelityReport(doc: Long): FidelityReport {
        val json = buffer { native.docFidelityReport(ctx, doc, it) }.decodeToString()
        return try {
            FidelityReport.parse(json)
        } catch (e: org.json.JSONException) {
            val error = NightlifeError.Internal("The list of content this document cannot keep could not be read.")
            error.initCause(e)
            throw error
        }
    }

    fun isDirty(doc: Long): Boolean {
        val out = IntArray(1)
        call { native.docIsDirty(ctx, doc, out) }
        return out[0] != 0
    }

    /**
     * Runs [block] inside one transaction (one undo step). Any failure leaves the document as it was.
     * A commit the core refuses ([NightlifeError.Unsupported]) has been undone and closed by the core
     * itself. Every other failure is aborted here, a refused edit included, whose transaction the core
     * leaves open (docs/BRIDGE.md, v1.5), so that nothing of it is kept. Either way [onEdit] is not told.
     */
    fun <T> transaction(doc: Long, block: Transaction.() -> T): T {
        val txn = handle { native.txnBegin(ctx, doc, it) }
        val transaction = Transaction(txn)
        var open = true
        val result = try {
            val result = transaction.block()
            try {
                call { native.txnCommit(ctx, txn) }
            } catch (e: NightlifeError.Unsupported) {
                open = false
                throw e
            }
            open = false
            result
        } finally {
            if (open) runCatching { call { native.txnAbort(ctx, txn) } }
        }
        // Empty ones too: whether the core makes an undo step of one is its business, and a replay must match.
        onEdit?.invoke(doc, Edit.Transaction(transaction.ops))
        return result
    }

    inner class Transaction internal constructor(private val txn: Long) {
        internal val ops = ArrayList<Edit.Op>()

        fun insert(para: Int, byteOffset: Int, text: String) {
            val bytes = text.encodeToByteArray()
            call { native.txnInsertText(ctx, txn, para.toLong(), byteOffset.toLong(), bytes) }
            ops += Edit.Insert(para, byteOffset, text)
        }

        fun delete(para: Int, byteOffset: Int, byteLength: Int) {
            call { native.txnDeleteText(ctx, txn, para.toLong(), byteOffset.toLong(), byteLength.toLong()) }
            ops += Edit.Delete(para, byteOffset, byteLength)
        }

        fun setFormat(para: Int, byteOffset: Int, byteLength: Int, mask: Int, values: Int) {
            call {
                native.txnSetFormat(ctx, txn, para.toLong(), byteOffset.toLong(), byteLength.toLong(), mask, values)
            }
            ops += Edit.Format(para, byteOffset, byteLength, mask, values)
        }
    }

    fun undo(doc: Long): Boolean {
        val out = IntArray(1)
        call { native.docUndo(ctx, doc, out) }
        if (out[0] != 0) onEdit?.invoke(doc, Edit.Undo)
        return out[0] != 0
    }

    fun redo(doc: Long): Boolean {
        val out = IntArray(1)
        call { native.docRedo(ctx, doc, out) }
        if (out[0] != 0) onEdit?.invoke(doc, Edit.Redo)
        return out[0] != 0
    }

    /**
     * The lines and blocks that intersect [yFrom, yTo), in milli-points down the stacked pages. The
     * shell never asks for a whole layout.
     */
    fun layoutRange(doc: Long, widthMilliPt: Int, yFrom: Long, yTo: Long): String =
        buffer { native.docLayoutRange(ctx, doc, widthMilliPt, yFrom, yTo, it) }.decodeToString()

    fun commandList(): String = buffer { native.commandList(ctx, it) }.decodeToString()

    /** Call once the bytes of the latest [saveDocx] are durably written; only this clears dirty. */
    fun markSaved(doc: Long) = call { native.docMarkSaved(ctx, doc) }

    /** The next or previous boundary of the given kind inside [para]. */
    fun boundary(doc: Long, para: Int, byteOffset: Int, kind: Boundary, forward: Boolean): Int {
        val dir = if (forward) DIR_NEXT else DIR_PREV
        return Math.toIntExact(handle { native.docBoundary(ctx, doc, para.toLong(), byteOffset.toLong(), kind.code, dir, it) })
    }

    private fun trapped(): NightlifeError.Trap? = traps[native]

    private fun requireOwner() {
        if (Thread.currentThread() !== owner) {
            val error = NightlifeError.WrongThread(NOT_DONE)
            error.initCause(IllegalStateException("Bridge called from a thread that does not own the context"))
            throw error
        }
    }

    private inline fun call(block: () -> Int) {
        requireOwner()
        trapped()?.let { throw it }
        check(block())
    }

    private inline fun handle(block: (LongArray) -> Int): Long {
        val out = LongArray(1)
        call { block(out) }
        return out[0]
    }

    private inline fun buffer(block: (LongArray) -> Int): ByteArray {
        val buf = handle(block)
        try {
            val length = handle { native.bufLen(ctx, buf, it) }
            val bytes = ByteArray(Math.toIntExact(length))
            call { native.bufCopy(ctx, buf, bytes) }
            return bytes
        } finally {
            if (trapped() == null) call { native.bufFree(ctx, buf) }
        }
    }

    /** Must run directly after the native call, on the same thread. */
    private fun check(status: Int) {
        latchTrap()?.let { throw it }
        // A core that trapped earlier answers NL_E_TRAP without a new record.
        if (status == STATUS_TRAP) throw latch(0, "an earlier call trapped")
        if (status != 0) throw failure(status)
    }

    /**
     * For an unreadable or unsupported file and for internal errors the core's message is a sentence
     * for the user. The rest are shell mistakes: the user gets the status text, and the core's note
     * travels as the cause, for the log.
     */
    private fun failure(status: Int): NightlifeError {
        val detail = lastError(status)
        val forUser = status in USER_SENTENCE && detail.isNotEmpty()
        val error = NightlifeError.of(status, if (forUser) detail else statusText(status))
        if (!forUser && detail.isNotEmpty()) error.initCause(IllegalStateException(detail))
        return error
    }

    private fun statusText(status: Int): String =
        native.statusText(status).decodeToString().ifEmpty { NOT_DONE }

    private fun latchTrap(): NightlifeError.Trap? {
        val code = native.lastTrapCode()
        if (code == 0) return null
        return latch(code, native.lastTrapMessage().decodeToString())
    }

    private fun latch(code: Int, detail: String): NightlifeError.Trap {
        // Nothing calls the core again, so reopening alone would not help: say to restart.
        val error = NightlifeError.Trap(code, statusText(STATUS_TRAP) + " Restart NightWord to do that.")
        error.initCause(IllegalStateException("Blood trap $code: $detail"))
        traps[native] = error
        return error
    }

    /** Reads `nl_ctx_last_error` with raw calls so a second failure cannot recurse. */
    private fun lastError(status: Int): String {
        val fallback = ""
        if (ctx == 0L) return fallback
        val buf = LongArray(1)
        val got = native.ctxLastError(ctx, buf)
        if (latchTrap() != null || got != 0) return fallback
        val length = LongArray(1)
        var text = fallback
        val measured = native.bufLen(ctx, buf[0], length)
        if (latchTrap() != null) return fallback
        if (measured == 0 && length[0] in 1..4096) {
            val bytes = ByteArray(length[0].toInt())
            val copied = native.bufCopy(ctx, buf[0], bytes)
            if (latchTrap() != null) return fallback
            if (copied == 0) text = bytes.decodeToString()
        }
        native.bufFree(ctx, buf[0])
        latchTrap()
        return text
    }

    private companion object {
        /** By library, keyed by identity. Only the owner thread of a context reads or writes it. */
        val traps: MutableMap<NlNative, NightlifeError.Trap> = Collections.synchronizedMap(IdentityHashMap())

        const val CLIENT_MAJOR = 1
        const val STATUS_TRAP = 10
        /** For a failure with no sentence of its own. */
        const val NOT_DONE = "That did not work. Try again."
        /** NL_E_FORMAT, NL_E_UNSUPPORTED, NL_E_INTERNAL. */
        val USER_SENTENCE = setOf(4, 5, 11)
        const val CLIENT_MINOR = 3
        const val DIR_PREV = 0
        const val DIR_NEXT = 1
    }
}
