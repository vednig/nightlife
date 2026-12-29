package org.nightlife.nightword.view

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import org.nightlife.nightword.editor.EditorSession

/** Plain-text cut, copy and paste. Rich and OOXML clipboard flavours are a later phase. */
object PlainClipboard {
    /** The core's soft line break inside a paragraph; other apps expect a newline. */
    private const val SOFT_BREAK = '\u000B'

    fun copy(context: Context, session: EditorSession): Boolean {
        if (!session.hasSelection) return false
        val text = session.index.text.substring(session.selectionStart, session.selectionEnd).replace(SOFT_BREAK, '\n')
        context.getSystemService(ClipboardManager::class.java).setPrimaryClip(ClipData.newPlainText("NightWord", text))
        return true
    }

    fun cut(context: Context, session: EditorSession) {
        if (copy(context, session)) session.insert("")
    }

    fun paste(context: Context, session: EditorSession) {
        val clip = context.getSystemService(ClipboardManager::class.java).primaryClip ?: return
        if (clip.itemCount == 0) return
        val text = clip.getItemAt(0).coerceToText(context)?.toString() ?: return
        // The core refuses control characters that XML cannot store.
        val clean = text.filter { it >= ' ' || it == '\n' || it == '\r' || it == '\t' }
        if (clean.isNotEmpty()) session.insert(clean)
    }
}
