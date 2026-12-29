package org.nightlife.nightword.editor

import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream

/** The system clipboard as cut, copy and paste use it. Any call may throw: it crosses processes. */
interface TextClipboard {
    fun put(text: String)

    /** Whether the clipboard now holds [text]. The system can ignore a [put] without saying so. */
    fun holds(text: String): Boolean

    fun get(): String?
}

/** A cut, copy or paste that did not happen. The document is as it was. */
class ClipboardRefused(val reason: Reason, cause: Throwable? = null) : RuntimeException(reason.name, cause) {
    enum class Reason { TOO_LARGE, NOT_COPIED, NOT_PASTED, PASTE_TOO_LARGE }
}

/**
 * The longest selection cut or copy takes, in UTF-16 units. Android carries a clip between processes
 * at two bytes a unit, through a 1 MB buffer that each process shares among all its calls in flight.
 */
const val MAX_CLIP_CHARS = 200_000

/** The most text paste takes in, in UTF-8 bytes. */
const val MAX_PASTE_BYTES = 8 shl 20

/**
 * Reads clipboard text that lives behind a stream, which may be any size or never end. More than
 * [MAX_PASTE_BYTES] is refused, and reading stops there.
 */
fun readClipText(stream: InputStream): String {
    val bytes = ByteArrayOutputStream()
    val chunk = ByteArray(64 * 1024)
    while (true) {
        val count = stream.read(chunk)
        if (count < 0) return bytes.toByteArray().decodeToString()
        if (count > MAX_PASTE_BYTES - bytes.size()) throw ClipboardRefused(ClipboardRefused.Reason.PASTE_TOO_LARGE)
        bytes.write(chunk, 0, count)
    }
}

/** The core's soft line break inside a paragraph; other apps expect a newline. */
private const val SOFT_BREAK = '\u000B'

/** Puts the selection on [clipboard] and returns what was put; null if nothing is selected. */
fun EditorSession.copyTo(clipboard: TextClipboard): String? {
    if (!hasSelection) return null
    if (selectionEnd - selectionStart > MAX_CLIP_CHARS) throw ClipboardRefused(ClipboardRefused.Reason.TOO_LARGE)
    val text = index.text.substring(selectionStart, selectionEnd).replace(SOFT_BREAK, '\n')
    reaching(ClipboardRefused.Reason.NOT_COPIED) { clipboard.put(text) }
    return text
}

/** Deletes the selection only once [clipboard] is seen to hold it. */
fun EditorSession.cutTo(clipboard: TextClipboard) {
    val text = copyTo(clipboard) ?: return
    if (!reaching(ClipboardRefused.Reason.NOT_COPIED) { clipboard.holds(text) }) {
        throw ClipboardRefused(ClipboardRefused.Reason.NOT_COPIED)
    }
    insert("")
}

fun EditorSession.pasteFrom(clipboard: TextClipboard) {
    val text = reaching(ClipboardRefused.Reason.NOT_PASTED) { clipboard.get() } ?: return
    // Also for text the clipboard handed over whole.
    if (utf8Length(text) > MAX_PASTE_BYTES) throw ClipboardRefused(ClipboardRefused.Reason.PASTE_TOO_LARGE)
    // The core refuses control characters that XML cannot store.
    val clean = text.filter { it >= ' ' || it == '\n' || it == '\r' || it == '\t' }
    if (clean.isNotEmpty()) insert(clean)
}

private inline fun <T> reaching(reason: ClipboardRefused.Reason, call: () -> T): T = try {
    call()
} catch (e: ClipboardRefused) {
    throw e
} catch (e: IOException) {
    throw ClipboardRefused(reason, e)
} catch (e: RuntimeException) {
    // A clip too large for binder arrives as a RuntimeException around TransactionTooLargeException.
    throw ClipboardRefused(reason, e)
}
