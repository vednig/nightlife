package org.nightlife.nightword.editor

import org.nightlife.nightword.R
import org.nightlife.nightword.bridge.NightlifeError

/** As far as an exception shows it, why a file could not be read or written. */
enum class FileFailure { NO_SPACE, NOT_ALLOWED, MISSING, OTHER }

/** The system's error names, which Android puts in the messages of its file exceptions. */
private val ERRNO = Regex("\\bE(NOSPC|DQUOT|ACCES|PERM|ROFS|NOENT|IO|PIPE|BADF|FBIG|BUSY|AGAIN|TIMEDOUT)\\b")

private fun causes(e: Throwable): Sequence<Throwable> = generateSequence(e) { it.cause }.take(8)

fun fileFailure(e: Throwable): FileFailure {
    for (cause in causes(e)) {
        if (cause is SecurityException) return FileFailure.NOT_ALLOWED
        when (ERRNO.find(cause.message.orEmpty())?.value) {
            "ENOSPC", "EDQUOT" -> return FileFailure.NO_SPACE
            "EACCES", "EPERM", "EROFS" -> return FileFailure.NOT_ALLOWED
            "ENOENT" -> return FileFailure.MISSING
        }
    }
    return FileFailure.OTHER
}

/**
 * What the user is told about a failure, in whole sentences. What an exception says for itself comes
 * from a provider or the platform: it may be a fragment or name a file or an account, and is never
 * shown. [NightlifeError] is the exception to that, its message being written for the user.
 *
 * [string] resolves a string resource with its format arguments.
 */
class ErrorText(private val string: (Int, Array<out Any>) -> String) {
    private fun text(id: Int, vararg args: Any) = string(id, args)

    /** For a save after which the file is as it was. */
    fun saveFailed(e: Throwable): String = text(
        R.string.save_failed,
        text(
            when (fileFailure(e)) {
                FileFailure.NO_SPACE -> R.string.save_reason_no_space
                FileFailure.NOT_ALLOWED -> R.string.save_reason_not_allowed
                FileFailure.MISSING -> R.string.save_reason_missing
                FileFailure.OTHER -> R.string.save_reason_other
            },
        ),
    )

    fun openFailed(e: Throwable): String = text(
        R.string.open_failed,
        if (e is NightlifeError) {
            of(e)
        } else {
            text(
                when (fileFailure(e)) {
                    FileFailure.NO_SPACE -> R.string.open_reason_no_space
                    FileFailure.NOT_ALLOWED -> R.string.open_reason_not_allowed
                    FileFailure.MISSING -> R.string.open_reason_missing
                    FileFailure.OTHER -> R.string.open_reason_other
                },
            )
        },
    )

    /** For a refused edit or clipboard action, and anything else that reached the top. */
    fun of(e: Throwable): String = when (e) {
        is NightlifeError -> e.message.orEmpty().ifEmpty { text(R.string.error_generic) }
        is ClipboardRefused -> clipboard(e.reason)
        else -> text(R.string.error_generic)
    }

    private fun clipboard(reason: ClipboardRefused.Reason): String = when (reason) {
        ClipboardRefused.Reason.TOO_LARGE -> text(R.string.clipboard_too_large, MAX_CLIP_CHARS)
        ClipboardRefused.Reason.NOT_COPIED -> text(R.string.clipboard_not_copied)
        ClipboardRefused.Reason.NOT_PASTED -> text(R.string.clipboard_not_pasted)
        ClipboardRefused.Reason.PASTE_TOO_LARGE -> text(R.string.clipboard_paste_too_large, MAX_PASTE_BYTES shr 20)
        ClipboardRefused.Reason.PASTE_TIMED_OUT -> text(R.string.clipboard_paste_timed_out)
        ClipboardRefused.Reason.PASTE_OUTDATED -> text(R.string.clipboard_paste_outdated)
    }
}

private val URI = Regex("\\b[a-zA-Z][a-zA-Z0-9+.-]*://\\S+")
private val ABSOLUTE_PATH = Regex("(?<![\\w<])/[^\\s:\"')]+")

private fun withoutPaths(message: String) = message.replace(URI, "<uri>").replace(ABSOLUTE_PATH, "<path>")

/**
 * [e] for the log: what kind of failure, the system's error name, and where it arose. Messages are left
 * out, since a provider's or the platform's may name files and accounts. The engine's own messages and
 * notes are kept, with any path taken out.
 */
fun logSummary(e: Throwable): String = buildString {
    var previous: Throwable? = null
    for (cause in causes(e)) {
        if (previous != null) append("\ncaused by ")
        append(cause.javaClass.name)
        ERRNO.find(cause.message.orEmpty())?.let { append(' ').append(it.value) }
        if (cause is NightlifeError || previous is NightlifeError) append(": ").append(withoutPaths(cause.message.orEmpty()))
        cause.stackTrace.take(12).forEach { append("\n    at ").append(it) }
        cause.suppressed.forEach { append("\n  suppressed ").append(it.javaClass.name) }
        previous = cause
    }
}
