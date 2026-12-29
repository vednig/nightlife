package org.nightlife.nightword.editor

import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.async
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import org.nightlife.nightword.bridge.NightlifeError

/** How long text behind a stream may take to arrive. */
const val PASTE_TIMEOUT_MS = 5_000L

/** How long a paste may take before the user is told it is waiting. */
const val PASTE_INDICATOR_DELAY_MS = 300L

/**
 * Pastes, one at a time. Text the clipboard hands over whole goes in at once. Text behind a stream is
 * read on [io] while the user carries on, and goes in only if nothing they could see has changed.
 *
 * [scope] runs on the thread that owns the document, and every call is made on it.
 */
class Paster(
    private val scope: CoroutineScope,
    private val io: CoroutineDispatcher,
    private val current: () -> EditorSession?,
    private val onWaiting: (Boolean) -> Unit,
    /** For a paste that fails after [paste] has returned. */
    private val onRefused: (RuntimeException) -> Unit,
    private val timeoutMillis: Long = PASTE_TIMEOUT_MS,
) {
    private var pending: Job? = null

    /**
     * Replaces any paste still waiting. Throws [ClipboardRefused] or [NightlifeError] if text in hand
     * cannot go in.
     */
    fun paste(clipboard: TextClipboard) {
        cancel()
        val session = current() ?: return
        when (val content = reaching(ClipboardRefused.Reason.NOT_PASTED) { clipboard.get() }) {
            null -> Unit
            is ClipContent.Text -> session.pasteText(content.text)
            is ClipContent.Stream -> pasteLater(session, content)
        }
    }

    /** Drops a waiting paste, saying nothing. */
    fun cancel() {
        pending?.cancel()
        pending = null
    }

    private fun pasteLater(session: EditorSession, content: ClipContent.Stream) {
        // Taken now, not when the coroutine first runs.
        val revision = session.revision
        val anchor = session.anchor
        val caret = session.caret
        pending = scope.launch {
            val indicator = launch {
                delay(PASTE_INDICATOR_DELAY_MS)
                onWaiting(true)
            }
            try {
                val text = read(content) ?: return@launch
                val unchanged = current() === session && session.revision == revision &&
                    session.anchor == anchor && session.caret == caret
                if (!unchanged) throw ClipboardRefused(ClipboardRefused.Reason.PASTE_OUTDATED)
                session.pasteText(text)
            } catch (e: ClipboardRefused) {
                onRefused(e)
            } catch (e: NightlifeError) {
                onRefused(e)
            } finally {
                indicator.cancel()
                onWaiting(false)
            }
        }
    }

    /**
     * A read that is blocked cannot be cancelled, so it runs in a job of its own that nothing waits
     * for: at the time limit, or on [cancel], it is abandoned and told to give up.
     */
    private suspend fun read(content: ClipContent.Stream): String? {
        val work = CoroutineScope(io).async { runCatching { reaching(ClipboardRefused.Reason.NOT_PASTED, content.read) } }
        try {
            val result = withTimeoutOrNull(timeoutMillis) { work.await() }
                ?: throw ClipboardRefused(ClipboardRefused.Reason.PASTE_TIMED_OUT)
            return result.getOrThrow()
        } finally {
            if (!work.isCompleted) {
                work.cancel()
                content.abort()
            }
        }
    }
}
