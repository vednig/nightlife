package org.nightlife.nightword.view

import android.content.ClipData
import android.content.ClipboardManager
import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.TextClipboard
import org.nightlife.nightword.editor.copyTo
import org.nightlife.nightword.editor.cutTo
import org.nightlife.nightword.editor.pasteFrom
import org.nightlife.nightword.editor.readClipText
import java.io.FileNotFoundException

/**
 * Plain-text cut, copy and paste with Android's clipboard. Each throws
 * [org.nightlife.nightword.editor.ClipboardRefused] and leaves the document alone when it cannot be
 * done. Rich and OOXML clipboard flavours are a later phase.
 */
object PlainClipboard {
    fun copy(context: Context, session: EditorSession) {
        session.copyTo(SystemClipboard(context))
    }

    fun cut(context: Context, session: EditorSession) = session.cutTo(SystemClipboard(context))

    fun paste(context: Context, session: EditorSession) = session.pasteFrom(SystemClipboard(context))

    private class SystemClipboard(private val context: Context) : TextClipboard {
        private val manager = context.getSystemService(ClipboardManager::class.java)

        private fun first(): ClipData.Item? = manager.primaryClip?.takeIf { it.itemCount > 0 }?.getItemAt(0)

        override fun put(text: String) = manager.setPrimaryClip(ClipData.newPlainText("NightWord", text))

        override fun holds(text: String) = first()?.text?.toString() == text

        /**
         * As `coerceToText`, which reads whatever is behind a URI into memory, but through
         * [readClipText] and its limit.
         */
        override fun get(): String? {
            val item = first() ?: return null
            item.text?.let { return it.toString() }
            val uri = item.uri ?: return item.intent?.toUri(Intent.URI_INTENT_SCHEME)
            val text = try {
                context.contentResolver.openTypedAssetFileDescriptor(uri, "text/*", null)
                    ?.use { file -> file.createInputStream().use(::readClipText) }
            } catch (e: FileNotFoundException) {
                null // Nothing that can be read as text.
            }
            // A link pastes as itself; a content URI means nothing to a reader.
            return text ?: uri.toString().takeUnless { uri.scheme == ContentResolver.SCHEME_CONTENT }
        }
    }
}
