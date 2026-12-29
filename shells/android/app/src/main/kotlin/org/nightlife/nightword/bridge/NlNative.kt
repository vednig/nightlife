package org.nightlife.nightword.bridge

/** The raw bridge: one method per C function. Only [NightlifeCore] may call these. */
interface NlNative {
    fun abiVersion(): Int
    fun threadEnter(): Int
    fun lastTrapCode(): Int
    fun lastTrapMessage(): ByteArray
    fun ctxNew(major: Int, minor: Int, out: LongArray): Int
    fun ctxFree(ctx: Long): Int
    fun ctxLastError(ctx: Long, out: LongArray): Int
    fun bufLen(ctx: Long, buf: Long, out: LongArray): Int
    fun bufCopy(ctx: Long, buf: Long, dst: ByteArray): Int
    fun bufFree(ctx: Long, buf: Long): Int
    fun docNew(ctx: Long, out: LongArray): Int
    fun docOpenDocx(ctx: Long, data: ByteArray, out: LongArray): Int
    fun docSaveDocx(ctx: Long, doc: Long, out: LongArray): Int
    fun docClose(ctx: Long, doc: Long): Int
    fun docParagraphCount(ctx: Long, doc: Long, out: LongArray): Int
    fun docParagraphText(ctx: Long, doc: Long, para: Long, out: LongArray): Int
    fun docFidelityReport(ctx: Long, doc: Long, out: LongArray): Int
    fun docIsDirty(ctx: Long, doc: Long, out: IntArray): Int
    fun txnBegin(ctx: Long, doc: Long, out: LongArray): Int
    fun txnInsertText(ctx: Long, txn: Long, para: Long, offset: Long, text: ByteArray): Int
    fun txnDeleteText(ctx: Long, txn: Long, para: Long, offset: Long, length: Long): Int
    fun txnSetFormat(ctx: Long, txn: Long, para: Long, offset: Long, length: Long, mask: Int, values: Int): Int
    fun txnCommit(ctx: Long, txn: Long): Int
    fun txnAbort(ctx: Long, txn: Long): Int
    fun docUndo(ctx: Long, doc: Long, out: IntArray): Int
    fun docRedo(ctx: Long, doc: Long, out: IntArray): Int
    fun docLayout(ctx: Long, doc: Long, width: Int, out: LongArray): Int
    fun commandList(ctx: Long, out: LongArray): Int
    fun docMarkSaved(ctx: Long, doc: Long): Int
    fun docBoundary(ctx: Long, doc: Long, para: Long, offset: Long, kind: Int, dir: Int, out: LongArray): Int
    /** `NL_ABI_MINOR` of the header the glue was compiled against. */
    fun headerAbiMinor(): Int
    /** `nl_status_text`, as UTF-8. */
    fun statusText(status: Int): ByteArray
    fun docLayoutRange(ctx: Long, doc: Long, width: Int, yFrom: Long, yTo: Long, out: LongArray): Int
}

/** JNI implementation, backed by `app/src/main/cpp/nightlife_jni.c`. */
object JniNative : NlNative {
    init {
        System.loadLibrary("nightlife_jni")
    }

    external override fun abiVersion(): Int
    external override fun threadEnter(): Int
    external override fun lastTrapCode(): Int
    external override fun lastTrapMessage(): ByteArray
    external override fun ctxNew(major: Int, minor: Int, out: LongArray): Int
    external override fun ctxFree(ctx: Long): Int
    external override fun ctxLastError(ctx: Long, out: LongArray): Int
    external override fun bufLen(ctx: Long, buf: Long, out: LongArray): Int
    external override fun bufCopy(ctx: Long, buf: Long, dst: ByteArray): Int
    external override fun bufFree(ctx: Long, buf: Long): Int
    external override fun docNew(ctx: Long, out: LongArray): Int
    external override fun docOpenDocx(ctx: Long, data: ByteArray, out: LongArray): Int
    external override fun docSaveDocx(ctx: Long, doc: Long, out: LongArray): Int
    external override fun docClose(ctx: Long, doc: Long): Int
    external override fun docParagraphCount(ctx: Long, doc: Long, out: LongArray): Int
    external override fun docParagraphText(ctx: Long, doc: Long, para: Long, out: LongArray): Int
    external override fun docFidelityReport(ctx: Long, doc: Long, out: LongArray): Int
    external override fun docIsDirty(ctx: Long, doc: Long, out: IntArray): Int
    external override fun txnBegin(ctx: Long, doc: Long, out: LongArray): Int
    external override fun txnInsertText(ctx: Long, txn: Long, para: Long, offset: Long, text: ByteArray): Int
    external override fun txnDeleteText(ctx: Long, txn: Long, para: Long, offset: Long, length: Long): Int
    external override fun txnSetFormat(ctx: Long, txn: Long, para: Long, offset: Long, length: Long, mask: Int, values: Int): Int
    external override fun txnCommit(ctx: Long, txn: Long): Int
    external override fun txnAbort(ctx: Long, txn: Long): Int
    external override fun docUndo(ctx: Long, doc: Long, out: IntArray): Int
    external override fun docRedo(ctx: Long, doc: Long, out: IntArray): Int
    external override fun docLayout(ctx: Long, doc: Long, width: Int, out: LongArray): Int
    external override fun commandList(ctx: Long, out: LongArray): Int
    external override fun docMarkSaved(ctx: Long, doc: Long): Int
    external override fun docBoundary(ctx: Long, doc: Long, para: Long, offset: Long, kind: Int, dir: Int, out: LongArray): Int
    external override fun headerAbiMinor(): Int
    external override fun statusText(status: Int): ByteArray
    external override fun docLayoutRange(ctx: Long, doc: Long, width: Int, yFrom: Long, yTo: Long, out: LongArray): Int
}
