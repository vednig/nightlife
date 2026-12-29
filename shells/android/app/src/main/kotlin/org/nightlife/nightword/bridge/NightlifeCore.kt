package org.nightlife.nightword.bridge

import java.util.Collections
import java.util.IdentityHashMap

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
    /** Contract 1.2, when both the library and the header the glue was built with have it. */
    val hasLayoutRange: Boolean

    init {
        trapped()?.let { throw it }
        // JVM threads are foreign to the Blood runtime and must register before calling in.
        native.threadEnter()
        val version = native.abiVersion()
        check(0)
        abiMajor = version ushr 16
        abiMinor = version and 0xffff
        val built = minOf(abiMinor, native.headerAbiMinor(), CLIENT_MINOR)
        hasLayoutRange = abiMajor == CLIENT_MAJOR && built >= 2
        val out = LongArray(1)
        // 1.1 is the least this shell works with; an older core refuses the request.
        call { native.ctxNew(CLIENT_MAJOR, maxOf(built, 1), out) }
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
            throw NightlifeError.Internal("The fidelity report could not be read: ${e.message}")
        }
    }

    fun isDirty(doc: Long): Boolean {
        val out = IntArray(1)
        call { native.docIsDirty(ctx, doc, out) }
        return out[0] != 0
    }

    /** Runs [block] inside one transaction (one undo step). Any failure aborts it. */
    fun <T> transaction(doc: Long, block: Transaction.() -> T): T {
        val txn = handle { native.txnBegin(ctx, doc, it) }
        var committed = false
        try {
            val result = Transaction(txn).block()
            call { native.txnCommit(ctx, txn) }
            committed = true
            return result
        } finally {
            if (!committed) runCatching { call { native.txnAbort(ctx, txn) } }
        }
    }

    inner class Transaction internal constructor(private val txn: Long) {
        fun insert(para: Int, byteOffset: Int, text: String) {
            val bytes = text.encodeToByteArray()
            call { native.txnInsertText(ctx, txn, para.toLong(), byteOffset.toLong(), bytes) }
        }

        fun delete(para: Int, byteOffset: Int, byteLength: Int) =
            call { native.txnDeleteText(ctx, txn, para.toLong(), byteOffset.toLong(), byteLength.toLong()) }

        fun setFormat(para: Int, byteOffset: Int, byteLength: Int, mask: Int, values: Int) =
            call {
                native.txnSetFormat(ctx, txn, para.toLong(), byteOffset.toLong(), byteLength.toLong(), mask, values)
            }
    }

    fun undo(doc: Long): Boolean {
        val out = IntArray(1)
        call { native.docUndo(ctx, doc, out) }
        return out[0] != 0
    }

    fun redo(doc: Long): Boolean {
        val out = IntArray(1)
        call { native.docRedo(ctx, doc, out) }
        return out[0] != 0
    }

    fun layout(doc: Long, widthMilliPt: Int): String =
        buffer { native.docLayout(ctx, doc, widthMilliPt, it) }.decodeToString()

    /** The lines and blocks that intersect [yFrom, yTo), in the coordinates of [layout]. Needs [hasLayoutRange]. */
    fun layoutRange(doc: Long, widthMilliPt: Int, yFrom: Long, yTo: Long): String =
        buffer { native.docLayoutRange(ctx, doc, widthMilliPt, yFrom, yTo, it) }.decodeToString()

    fun commandList(): String = buffer { native.commandList(ctx, it) }.decodeToString()

    /** Call once the bytes of the latest [saveDocx] are durably written; only this clears dirty. */
    fun markSaved(doc: Long) = call { native.docMarkSaved(ctx, doc) }

    /** The next or previous grapheme or word boundary inside [para]. */
    fun boundary(doc: Long, para: Int, byteOffset: Int, word: Boolean, forward: Boolean): Int {
        val kind = if (word) BOUNDARY_WORD else BOUNDARY_GRAPHEME
        val dir = if (forward) DIR_NEXT else DIR_PREV
        return Math.toIntExact(handle { native.docBoundary(ctx, doc, para.toLong(), byteOffset.toLong(), kind, dir, it) })
    }

    private fun trapped(): NightlifeError.Trap? = traps[native]

    private fun requireOwner() {
        if (Thread.currentThread() !== owner) {
            throw NightlifeError.WrongThread("Bridge called from a thread that does not own the context")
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
        native.statusText(status).decodeToString().ifEmpty { "Engine error $status" }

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
        /** NL_E_FORMAT, NL_E_UNSUPPORTED, NL_E_INTERNAL. */
        val USER_SENTENCE = setOf(4, 5, 11)
        const val CLIENT_MINOR = 2
        const val BOUNDARY_GRAPHEME = 1
        const val BOUNDARY_WORD = 2
        const val DIR_PREV = 0
        const val DIR_NEXT = 1
    }
}
