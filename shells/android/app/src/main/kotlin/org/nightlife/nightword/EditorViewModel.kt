package org.nightlife.nightword

import android.app.Application
import android.net.Uri
import android.util.Log
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import org.nightlife.nightword.bridge.FidelityReport
import org.nightlife.nightword.bridge.JniNative
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.editor.ClipboardRefused
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.MAX_CLIP_CHARS
import org.nightlife.nightword.editor.MAX_PASTE_BYTES
import org.nightlife.nightword.editor.Paster
import org.nightlife.nightword.files.DocumentIo
import org.nightlife.nightword.view.PlainClipboard
import java.io.IOException

/**
 * Owns the bridge context (bound to the main thread), the open document and the file state.
 * It survives configuration changes, so unsaved edits do too.
 */
class EditorViewModel(application: Application) : AndroidViewModel(application) {
    sealed interface Dialog {
        class Dirty(val then: () -> Unit) : Dialog
        class Loss(val then: () -> Unit) : Dialog
        class Error(val message: String) : Dialog
    }

    sealed interface Picker {
        data object Open : Picker
        class Create(val suggestedName: String, val then: () -> Unit) : Picker
    }

    /** A paste is waiting on another app and has been for a moment. */
    var pasting by mutableStateOf(false)
        private set
    private val paster = Paster(viewModelScope, Dispatchers.IO, { session }, { pasting = it }, ::showError)

    private val io = DocumentIo(application.contentResolver, application.filesDir)
    private val writeLock = Mutex()

    var core: NightlifeCore? = null
        private set
    var session by mutableStateOf<EditorSession?>(null)
        private set
    var commands = CommandRegistry.EMPTY
        private set
    // View preferences, which outlive the view. Null reflow means the screen's default (DR-0006).
    var reflow by mutableStateOf<Boolean?>(null)
    var reflowZoom = 1f
    var pageZoom: Float? = null
    /**
     * Hands a newly opened document to the page at once. Waiting for recomposition would leave the
     * view on a closed document for a frame, and input arriving then would be lost.
     */
    var onSessionInstalled: ((EditorSession) -> Unit)? = null

    /** Bumped on every editor change so Compose re-reads selection and dirty state. */
    var tick by mutableLongStateOf(0L)
        private set

    var fileUri by mutableStateOf<Uri?>(null)
        private set
    var fileName by mutableStateOf<String?>(null)
        private set
    var report by mutableStateOf(FidelityReport.EMPTY)
        private set
    var bannerDismissed by mutableStateOf(false)
    var dialog by mutableStateOf<Dialog?>(null)
    var picker by mutableStateOf<Picker?>(null)
    var notice by mutableStateOf<Int?>(null)

    /** Set when the core has serialised (and so marked itself clean) but the file was not written. */
    private var unwritten = false
    /** The file and report the user last agreed to save over; a new loss asks again. */
    private var lossAccepted: Pair<Uri, FidelityReport>? = null

    var dirty by mutableStateOf(false)
        private set

    private val listener = EditorSession.Listener {
        tick++
        refreshDirty()
    }

    init {
        guard {
            val engine = NightlifeCore(JniNative)
            core = engine
            commands = CommandRegistry.parse(engine.commandList())
            commands.conflicts.forEach { Log.w(TAG, "Shortcut conflict: $it") }
            install(engine, engine.newDocument(), null, null)
        }
    }

    private fun refreshDirty() {
        val s = session
        val engine = core
        dirty = when {
            s == null || engine == null -> false
            unwritten -> true
            // If the engine cannot say, assume there is something to lose.
            else -> runCatching { engine.isDirty(s.doc) }.getOrDefault(true)
        }
    }

    /** Reports an engine failure in a dialog instead of crashing. */
    fun guard(block: () -> Unit): Boolean = try {
        block()
        true
    } catch (e: NightlifeError) {
        showError(e)
        false
    } catch (e: ClipboardRefused) {
        showError(e)
        false
    }

    fun showError(e: Throwable) {
        Log.w(TAG, "Operation failed", e)
        dialog = Dialog.Error(if (e is ClipboardRefused) explain(e) else e.message ?: e.javaClass.simpleName)
    }

    private fun explain(refused: ClipboardRefused): String = when (refused.reason) {
        ClipboardRefused.Reason.TOO_LARGE -> getApplication<Application>().getString(R.string.clipboard_too_large, MAX_CLIP_CHARS)
        ClipboardRefused.Reason.NOT_COPIED -> string(R.string.clipboard_not_copied)
        ClipboardRefused.Reason.NOT_PASTED -> string(R.string.clipboard_not_pasted)
        ClipboardRefused.Reason.PASTE_TOO_LARGE ->
            getApplication<Application>().getString(R.string.clipboard_paste_too_large, MAX_PASTE_BYTES shr 20)
        ClipboardRefused.Reason.PASTE_TIMED_OUT -> string(R.string.clipboard_paste_timed_out)
        ClipboardRefused.Reason.PASTE_OUTDATED -> string(R.string.clipboard_paste_outdated)
    }

    fun requestNew() = unlessDirty {
        val engine = core ?: return@unlessDirty
        guard { install(engine, engine.newDocument(), null, null) }
    }

    fun requestOpen() = unlessDirty { picker = Picker.Open }

    fun paste() {
        guard { paster.paste(PlainClipboard.system(getApplication())) }
    }

    fun cancelPaste() = paster.cancel()

    /** Runs [action] now, or after the user has saved or discarded unsaved changes. */
    fun unlessDirty(action: () -> Unit) {
        // Leaving the document: a paste arriving later would have no place, or be lost unasked.
        cancelPaste()
        if (dirty) dialog = Dialog.Dirty(action) else action()
    }

    fun requestSave(then: () -> Unit = {}) {
        val uri = fileUri
        when {
            session == null -> Unit
            uri == null -> requestSaveAs(then)
            !refreshReport() -> Unit
            report.contentLoss && lossAccepted != uri to report -> dialog = Dialog.Loss(then)
            else -> write(uri, then)
        }
    }

    /** Editing can itself cost content (a signature, a section break), so the core is asked again. */
    fun refreshReport(): Boolean {
        val engine = core ?: return false
        val s = session ?: return false
        return guard {
            s.finishComposing()
            report = engine.fidelityReport(s.doc)
        }
    }

    /** Saving a copy leaves the original intact, so it needs no loss confirmation. */
    fun requestSaveAs(then: () -> Unit = {}) {
        if (session == null) return
        val name = fileName ?: (getApplication<Application>().getString(R.string.untitled) + ".docx")
        picker = Picker.Create(name, then)
    }

    fun acceptLossAndSave(then: () -> Unit) {
        lossAccepted = fileUri?.let { it to report }
        requestSave(then)
    }

    fun open(uri: Uri) {
        val engine = core ?: return
        viewModelScope.launch {
            try {
                val (bytes, name) = withContext(Dispatchers.IO) { io.read(uri) to io.displayName(uri) }
                // The bridge is single-threaded: parse on the main thread (ABI v1.0 has no async open).
                install(engine, engine.openDocx(bytes), uri, name)
            } catch (e: DocumentIo.TooLarge) {
                dialog = Dialog.Error(string(R.string.file_too_large))
            } catch (e: IOException) {
                dialog = Dialog.Error(string(R.string.open_failed, e.message ?: ""))
            } catch (e: SecurityException) {
                dialog = Dialog.Error(string(R.string.open_failed, e.message ?: ""))
            } catch (e: NightlifeError) {
                dialog = Dialog.Error(string(R.string.open_failed, e.message ?: ""))
            }
        }
    }

    /** Writes the current document to [uri] and adopts it as the document's file. */
    fun write(uri: Uri, then: () -> Unit) {
        val engine = core ?: return
        val s = session ?: return
        viewModelScope.launch {
            // One save at a time: marking saved refers to the bytes serialised last.
            writeLock.withLock {
                if (session !== s) return@withLock
                val bytes: ByteArray
                try {
                    s.finishComposing()
                    bytes = engine.saveDocx(s.doc)
                } catch (e: NightlifeError) {
                    showError(e)
                    return@withLock
                }
                // Until the provider accepts the bytes the document counts as unsaved.
                unwritten = true
                refreshDirty()
                try {
                    val name = withContext(Dispatchers.IO) {
                        io.write(uri, bytes)
                        io.displayName(uri)
                    }
                    if (session !== s) return@withLock
                    unwritten = false
                    // The saved state becomes the clean one; edits made while writing stay dirty.
                    guard { engine.markSaved(s.doc) }
                    refreshDirty()
                    fileUri = uri
                    fileName = name
                    notice = R.string.saved_notice
                    tick++
                    // Ask again if something changed meanwhile, rather than discard it.
                    unlessDirty(then)
                } catch (e: IOException) {
                    dialog = Dialog.Error(string(R.string.save_failed, e.message ?: ""))
                } catch (e: SecurityException) {
                    dialog = Dialog.Error(string(R.string.save_failed, e.message ?: ""))
                } catch (e: UnsupportedOperationException) {
                    dialog = Dialog.Error(string(R.string.save_failed, e.message ?: ""))
                } catch (e: IllegalArgumentException) {
                    dialog = Dialog.Error(string(R.string.save_failed, e.message ?: ""))
                }
            }
        }
    }

    /** Swaps in a newly opened document; the old handle is closed only once the new one is usable. */
    private fun install(engine: NightlifeCore, doc: Long, uri: Uri?, name: String?) {
        val next: EditorSession
        val fidelity: FidelityReport
        try {
            next = EditorSession(engine, doc)
            fidelity = engine.fidelityReport(doc)
        } catch (e: NightlifeError) {
            runCatching { engine.closeDocument(doc) }
            throw e
        }
        val old = session
        old?.removeListener(listener)
        next.addListener(listener)
        session = next
        onSessionInstalled?.invoke(next)
        report = fidelity
        bannerDismissed = false
        fileUri = uri
        fileName = name
        unwritten = false
        lossAccepted = null
        refreshDirty()
        tick++
        if (old != null) guard { engine.closeDocument(old.doc) }
    }

    private fun string(id: Int, vararg args: Any) = getApplication<Application>().getString(id, *args)

    override fun onCleared() {
        runCatching { core?.close() }
    }

    private companion object {
        const val TAG = "NightWord"
    }
}
