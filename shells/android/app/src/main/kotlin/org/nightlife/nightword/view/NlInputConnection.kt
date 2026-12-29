package org.nightlife.nightword.view

import android.os.Build
import android.os.Bundle
import android.text.TextUtils
import android.view.inputmethod.BaseInputConnection
import android.view.inputmethod.ExtractedText
import android.view.inputmethod.ExtractedTextRequest
import android.view.inputmethod.SurroundingText
import androidx.annotation.RequiresApi
import org.nightlife.nightword.editor.EditorSession

/**
 * IME bridge. The "editable" the input method sees is the core's text (paragraphs joined by '\n');
 * BaseInputConnection's own buffer is never used.
 */
class NlInputConnection(private val view: DocumentView) : BaseInputConnection(view, true) {
    private val session: EditorSession? get() = view.session

    private fun edit(block: (EditorSession) -> Unit): Boolean {
        val s = session ?: return false
        val done = view.guard { block(s) }
        // After a refused edit the input method's idea of the text is wrong: have it read it again.
        if (!done) view.restartInput()
        return done
    }

    override fun beginBatchEdit(): Boolean = edit { it.beginBatch() }

    override fun endBatchEdit(): Boolean {
        edit { it.endBatch() }
        return false
    }

    override fun commitText(text: CharSequence, newCursorPosition: Int): Boolean = edit {
        it.beginBatch()
        try {
            val start = it.composingRange?.first ?: it.selectionStart
            it.commit(text.toString())
            placeCursor(it, start, newCursorPosition)
        } finally {
            it.endBatch()
        }
    }

    /** The caret always lands after the composing text; other requested positions are not honoured. */
    override fun setComposingText(text: CharSequence, newCursorPosition: Int): Boolean =
        edit { it.setComposing(text.toString()) }

    /** `newCursorPosition` follows the InputConnection rule; 1 (just after the text) is the common case. */
    private fun placeCursor(s: EditorSession, insertStart: Int, newCursorPosition: Int) {
        if (newCursorPosition == 1) return
        val insertEnd = s.selectionEnd
        val target = if (newCursorPosition > 0) insertEnd + newCursorPosition - 1 else insertStart + newCursorPosition
        s.selectFlat(target, target)
    }

    override fun setComposingRegion(start: Int, end: Int): Boolean = edit { it.setComposingRegion(start, end) }

    override fun finishComposingText(): Boolean = edit { it.finishComposing() }

    override fun deleteSurroundingText(beforeLength: Int, afterLength: Int): Boolean =
        edit { it.deleteAround(beforeLength, afterLength) }

    override fun deleteSurroundingTextInCodePoints(beforeLength: Int, afterLength: Int): Boolean = edit {
        val text = it.index.text
        var from = it.selectionStart
        repeat(beforeLength) { if (from > 0) from -= Character.charCount(Character.codePointBefore(text, from)) }
        var to = it.selectionEnd
        repeat(afterLength) { if (to < text.length) to += Character.charCount(Character.codePointAt(text, to)) }
        it.deleteAround(it.selectionStart - from, to - it.selectionEnd)
    }

    override fun setSelection(start: Int, end: Int): Boolean = edit {
        // Moving the caret inside the composing region keeps the composition alive per the IME contract.
        val composing = it.composingRange
        it.selectFlat(start, end)
        if (composing != null && minOf(start, end) >= composing.first && maxOf(start, end) <= composing.second) {
            it.setComposingRegion(composing.first, composing.second)
        }
    }

    override fun getTextBeforeCursor(n: Int, flags: Int): CharSequence {
        val s = session ?: return ""
        return s.index.text.substring((s.selectionStart - n.coerceAtLeast(0)).coerceAtLeast(0), s.selectionStart)
    }

    override fun getTextAfterCursor(n: Int, flags: Int): CharSequence {
        val s = session ?: return ""
        val end = (s.selectionEnd.toLong() + n.coerceAtLeast(0)).coerceAtMost(s.index.text.length.toLong()).toInt()
        return s.index.text.substring(s.selectionEnd, end)
    }

    override fun getSelectedText(flags: Int): CharSequence? {
        val s = session ?: return null
        return if (s.hasSelection) s.index.text.substring(s.selectionStart, s.selectionEnd) else null
    }

    @RequiresApi(Build.VERSION_CODES.S)
    override fun getSurroundingText(beforeLength: Int, afterLength: Int, flags: Int): SurroundingText? {
        val s = session ?: return null
        val from = (s.selectionStart - beforeLength).coerceAtLeast(0)
        val to = (s.selectionEnd.toLong() + afterLength).coerceAtMost(s.index.text.length.toLong()).toInt()
        return SurroundingText(s.index.text.substring(from, to), s.selectionStart - from, s.selectionEnd - from, from)
    }

    override fun getCursorCapsMode(reqModes: Int): Int {
        val s = session ?: return 0
        return TextUtils.getCapsMode(s.index.text, s.selectionStart, reqModes)
    }

    override fun getExtractedText(request: ExtractedTextRequest?, flags: Int): ExtractedText? {
        val s = session ?: return null
        return ExtractedText().also {
            it.text = s.index.text
            it.startOffset = 0
            it.selectionStart = s.selectionStart
            it.selectionEnd = s.selectionEnd
        }
    }

    override fun performContextMenuAction(id: Int): Boolean = when (id) {
        android.R.id.selectAll -> edit { it.selectAll() }
        android.R.id.copy -> edit { PlainClipboard.copy(view.context, it) }
        android.R.id.cut -> edit { PlainClipboard.cut(view.context, it) }
        android.R.id.paste, android.R.id.pasteAsPlainText -> edit { PlainClipboard.paste(view.context, it) }
        else -> false
    }

    override fun performEditorAction(actionCode: Int): Boolean = edit { it.insert("\n") }

    override fun performPrivateCommand(action: String?, data: Bundle?): Boolean = false

    override fun requestCursorUpdates(cursorUpdateMode: Int): Boolean = false

    override fun closeConnection() {
        edit { it.finishComposing() }
        super.closeConnection()
    }
}
