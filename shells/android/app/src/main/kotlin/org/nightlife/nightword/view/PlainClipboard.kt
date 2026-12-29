package org.nightlife.nightword.view

import android.content.ClipData
import android.content.ClipboardManager
import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.CancellationSignal
import org.nightlife.nightword.editor.ClipContent
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.TextClipboard
import org.nightlife.nightword.editor.copyTo
import org.nightlife.nightword.editor.cutTo
import org.nightlife.nightword.editor.readClipText
import java.io.FileNotFoundException
import java.io.InputStream

/**
 * Plain-text cut, copy and paste with Android's clipboard. Each throws
 * [org.nightlife.nightword.editor.ClipboardRefused] and leaves the document alone when it cannot be
 * done. Pasting goes through [org.nightlife.nightword.editor.Paster] with [system]. Rich and OOXML
 * clipboard flavours are a later phase.
 */
object PlainClipboard {
    fun copy(context: Context, session: EditorSession) {
        session.copyTo(system(context))
    }

    fun cut(context: Context, session: EditorSession) = session.cutTo(system(context))

    fun system(context: Context): TextClipboard = SystemClipboard(context)

    private class SystemClipboard(private val context: Context) : TextClipboard {
        private val manager = context.getSystemService(ClipboardManager::class.java)

        private fun first(): ClipData.Item? = manager.primaryClip?.takeIf { it.itemCount > 0 }?.getItemAt(0)

        override fun put(text: String) = manager.setPrimaryClip(ClipData.newPlainText("NightWord", text))

        override fun holds(text: String) = first()?.text?.toString() == text

        /** As `coerceToText`, which reads whatever is behind a URI into memory, on the caller's thread. */
        override fun get(): ClipContent? {
            val item = first() ?: return null
            item.text?.let { return ClipContent.Text(it.toString()) }
            val uri = item.uri ?: return item.intent?.let { ClipContent.Text(it.toUri(Intent.URI_INTENT_SCHEME)) }
            val source = UriText(context.contentResolver, uri)
            return ClipContent.Stream(source::read, source::abort)
        }
    }

    /** The text behind a clipboard URI, read through [readClipText] and its limit. */
    private class UriText(private val resolver: ContentResolver, private val uri: Uri) {
        private val signal = CancellationSignal()

        @Volatile private var stream: InputStream? = null

        fun read(): String? {
            val text = try {
                resolver.openTypedAssetFileDescriptor(uri, "text/*", null, signal)?.use { file ->
                    file.createInputStream().use {
                        stream = it
                        signal.throwIfCanceled()
                        readClipText(it)
                    }
                }
            } catch (e: FileNotFoundException) {
                null // Nothing that can be read as text.
            }
            // A link pastes as itself; a content URI means nothing to a reader.
            return text ?: uri.toString().takeUnless { uri.scheme == ContentResolver.SCHEME_CONTENT }
        }

        /** Asks the provider to stop, and closes what is open. A provider may ignore both. */
        fun abort() {
            signal.cancel()
            runCatching { stream?.close() }
        }
    }
}
