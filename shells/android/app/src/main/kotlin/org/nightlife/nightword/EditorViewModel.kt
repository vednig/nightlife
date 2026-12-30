package org.nightlife.nightword

import android.app.Application
import android.content.Intent
import android.net.Uri
import android.system.Os
import android.system.OsConstants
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
import org.nightlife.nightword.editor.Autosave
import org.nightlife.nightword.editor.ClipboardRefused
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.MAX_CLIP_CHARS
import org.nightlife.nightword.editor.MAX_PASTE_BYTES
import org.nightlife.nightword.editor.Paster
import org.nightlife.nightword.editor.checkedSave
import org.nightlife.nightword.editor.rebuild
import org.nightlife.nightword.files.DocumentIo
import org.nightlife.nightword.files.EditJournal
import org.nightlife.nightword.files.SaveFailed
import org.nightlife.nightword.files.SaveJournal
import org.nightlife.nightword.files.SaveTarget
import org.nightlife.nightword.view.PlainClipboard
import java.io.File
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
        /** A save failed and the file could not be put back; [save] keeps what it held. */
        class Damaged(val save: SaveJournal.Pending) : Dialog
    }

    sealed interface Picker {
        data object Open : Picker
        class Create(val suggestedName: String, val then: () -> Unit) : Picker
        class Export(val save: SaveJournal.Pending, val version: Version, val suggestedName: String) : Picker
    }

    /** Of an unfinished save: what the file held, and what it was to hold. */
    enum class Version { PREVIOUS, NEW }

    /** A save an earlier run did not finish. [unwritable]: the version chosen, which the file would not take. */
    class Interrupted(val save: SaveJournal.Pending, val unwritable: Version? = null)

    /** A paste is waiting on another app and has been for a moment. */
    var pasting by mutableStateOf(false)
        private set
    private val paster = Paster(viewModelScope, Dispatchers.IO, { session }, { pasting = it }, ::showError)

    private val io = DocumentIo(application.contentResolver)
    /** Where a save writes. Tests replace it with one that fails. */
    var targetFor: (Uri) -> SaveTarget = io::target
    private val saves = SaveJournal(File(application.filesDir, "save"), ::syncDirectory)
    private val journal = EditJournal(File(application.filesDir, "draft/journal"), ::syncDirectory)
    private var autosave: Autosave? = null
    /** Unsaved changes left by a process that ended, until the user decides about them. */
    var recovery by mutableStateOf<EditJournal.Recovered?>(null)
        private set
    /** A save left unfinished by a process that ended. It is asked about before [recovery]. */
    var interrupted by mutableStateOf<Interrupted?>(null)
        private set
    /** The version the user chose is being written. */
    var resolving by mutableStateOf(false)
        private set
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
        if (!dirty) autosave?.clean()
        // Not while composing, whose next update undoes the last, nor during a save.
        if (!writeLock.isLocked && session?.composingRange == null) autosave?.compactIfLong()
    }

    init {
        interrupted = saves.pending().firstOrNull()?.let { Interrupted(it) }
        recovery = journal.read()?.takeIf { it.worthRecovering }
        guard {
            val engine = NightlifeCore(JniNative)
            core = engine
            commands = CommandRegistry.parse(engine.commandList())
            commands.conflicts.forEach { Log.w(TAG, "Shortcut conflict: $it") }
            autosave = Autosave(
                engine,
                journal,
                dirty = { unwritten || session?.let { engine.isDirty(it.doc) } == true },
                onFailure = {
                    Log.w(TAG, "Unsaved changes not backed up", it)
                    notice = R.string.draft_failed
                },
            ).also { it.suspended = recovery != null }
            install(engine, engine.newDocument(), null, null, base = NEW_DOCUMENT)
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

    /** The user is leaving a document they have saved or chosen to discard. */
    fun discardDraft() {
        autosave?.forget()
    }

    fun recover() {
        val engine = core ?: return
        val draft = recovery ?: return
        recovery = null
        try {
            val (doc, complete) = engine.rebuild(draft)
            if (!complete) journal.setAside()
            autosave?.suspended = false
            // A complete rebuild is the journal's own document, so the journal goes on from here.
            install(engine, doc, null, draft.name, unsaved = true, resume = complete)
            if (!complete) dialog = Dialog.Error(string(R.string.recover_partial))
        } catch (e: NightlifeError) {
            journal.setAside()
            followCurrent()
            showError(e)
        }
    }

    fun discardRecovery() {
        recovery = null
        journal.delete()
        followCurrent()
    }

    private fun followCurrent() {
        autosave?.suspended = false
        session?.let {
            val untouched = it.revision == 1L && fileUri == null && !unwritten
            autosave?.follow(it.doc, fileName, if (untouched) NEW_DOCUMENT else null, unwritten)
        }
    }

    /** Writes the chosen version of an unfinished save back to its file. */
    fun resolve(version: Version) {
        val save = interrupted?.save ?: return
        if (resolving) return
        resolving = true
        viewModelScope.launch {
            writeLock.withLock {
                try {
                    val next = withContext(Dispatchers.IO) { save.next.readBytes() }
                    // Putting the old version back must not be the end of the new one.
                    if (version == Version.PREVIOUS && recovery == null) {
                        journal.start(next, save.name, dirty = true, pristine = false)
                        journal.close()
                        recovery = journal.read()
                        autosave?.suspended = recovery != null
                    }
                    withContext(Dispatchers.IO) {
                        val bytes = if (version == Version.NEW) next else save.previous.readBytes()
                        saves.save(save.uri, save.name, targetFor(Uri.parse(save.uri)), bytes)
                    }
                    if (version == Version.NEW) showNewVersion(save, next)
                    notice = if (version == Version.NEW) R.string.saved_notice else R.string.restored_notice
                    interrupted = saves.pending().firstOrNull()?.let { Interrupted(it) }
                } catch (e: IOException) {
                    Log.w(TAG, "Unfinished save not resolved", e)
                    // What this attempt copied is the damaged file. The first copy is the good one.
                    (e as? SaveFailed)?.pending?.let(saves::discard)
                    interrupted = Interrupted(save, unwritable = version)
                } finally {
                    resolving = false
                }
            }
        }
    }

    /** Asks for another file to hold the version the original would not take. */
    fun saveInterruptedAs() {
        val state = interrupted ?: return
        val version = state.unwritable ?: return
        picker = Picker.Export(state.save, version, exportName(state.save, version))
    }

    fun exportName(save: SaveJournal.Pending, version: Version): String =
        (if (version == Version.PREVIOUS) "earlier-" else "recovered-") + (save.name ?: "document.docx")

    /** Leaves the question, and both versions, for the next start. */
    fun postpone() {
        interrupted = null
    }

    /** Writes one version of an unfinished save to a file of the user's choosing. */
    fun export(uri: Uri, save: SaveJournal.Pending, version: Version) {
        keepAccess(uri)
        viewModelScope.launch {
            writeLock.withLock {
                try {
                    val bytes = withContext(Dispatchers.IO) {
                        val bytes = (if (version == Version.NEW) save.next else save.previous).readBytes()
                        saves.save(uri.toString(), io.displayName(uri), targetFor(uri), bytes)
                        bytes
                    }
                    saves.resolve(save.uri)
                    if (version == Version.NEW) dropRecoveryOf(bytes)
                    notice = R.string.saved_notice
                    interrupted = saves.pending().firstOrNull()?.let { Interrupted(it) }
                } catch (e: IOException) {
                    Log.w(TAG, "Copy not saved", e)
                    (e as? SaveFailed)?.pending?.let(saves::discard)
                    interrupted = Interrupted(save, unwritable = version)
                }
            }
        }
    }

    /** Forgets the draft if it holds nothing beyond [saved], which is now in a file. */
    private fun dropRecoveryOf(saved: ByteArray): Boolean {
        val draft = recovery ?: return true
        val engine = core ?: return false
        var same = draft.edits.isEmpty() && draft.base.contentEquals(saved)
        if (!same) {
            guard {
                val (doc, complete) = engine.rebuild(draft)
                same = complete && engine.saveDocx(doc).contentEquals(saved)
                engine.closeDocument(doc)
            }
        }
        if (same) discardRecovery()
        return same
    }

    /** Opens what was just written, unless there are later edits to offer instead. */
    private fun showNewVersion(save: SaveJournal.Pending, bytes: ByteArray) {
        val engine = core ?: return
        if (!dropRecoveryOf(bytes)) return
        guard { install(engine, engine.openDocx(bytes), Uri.parse(save.uri), save.name, base = bytes) }
    }

    /** So that an unfinished save can still be put right after a restart, where the provider allows. */
    private fun keepAccess(uri: Uri) {
        val resolver = getApplication<Application>().contentResolver
        for (flag in listOf(Intent.FLAG_GRANT_READ_URI_PERMISSION, Intent.FLAG_GRANT_WRITE_URI_PERMISSION)) {
            runCatching { resolver.takePersistableUriPermission(uri, flag) }
        }
    }

    private fun syncDirectory(dir: File) {
        runCatching {
            val descriptor = Os.open(dir.path, OsConstants.O_RDONLY, 0)
            try {
                Os.fsync(descriptor)
            } finally {
                Os.close(descriptor)
            }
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
        guard { install(engine, engine.newDocument(), null, null, base = NEW_DOCUMENT) }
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
                keepAccess(uri)
                // The bridge is single-threaded: parse on the main thread (ABI v1.0 has no async open).
                install(engine, engine.openDocx(bytes), uri, name, base = bytes)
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
        keepAccess(uri)
        viewModelScope.launch {
            // One save at a time: marking saved refers to the bytes serialised last.
            writeLock.withLock {
                if (session !== s) return@withLock
                val bytes: ByteArray
                try {
                    s.finishComposing()
                    bytes = engine.checkedSave(s)
                } catch (e: NightlifeError) {
                    showError(e)
                    return@withLock
                }
                // Until the file is verified the document counts as unsaved.
                unwritten = true
                refreshDirty()
                val serialisations = autosave?.serialisations
                try {
                    val name = withContext(Dispatchers.IO) {
                        val name = io.displayName(uri)
                        saves.save(uri.toString(), name ?: fileName, targetFor(uri), bytes)
                        name
                    }
                    if (session !== s) return@withLock
                    // If the journal had to serialise meanwhile, the core would mark that as saved.
                    val markable = autosave?.serialisations == serialisations
                    if (markable) {
                        unwritten = false
                        // The saved state becomes the clean one; edits made while writing stay dirty.
                        guard { engine.markSaved(s.doc) }
                    }
                    refreshDirty()
                    fileUri = uri
                    fileName = name
                    notice = R.string.saved_notice
                    tick++
                    autosave?.name = name
                    if (!dirty) autosave?.clean()
                    // Ask again if something changed meanwhile, rather than discard it.
                    unlessDirty(then)
                } catch (e: SaveFailed) {
                    Log.w(TAG, "Save failed", e)
                    val pending = e.pending
                    dialog = if (pending == null) Dialog.Error(string(R.string.save_failed, e.message ?: ""))
                    else Dialog.Damaged(pending)
                }
            }
        }
    }

    /** Swaps in a newly opened document; the old handle is closed only once the new one is usable. */
    private fun install(
        engine: NightlifeCore,
        doc: Long,
        uri: Uri?,
        name: String?,
        unsaved: Boolean = false,
        /** What [doc] was made from, for the journal: see [Autosave.follow]. */
        base: ByteArray? = null,
        /** [doc] was rebuilt from the journal. */
        resume: Boolean = false,
    ) {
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
        unwritten = unsaved
        lossAccepted = null
        refreshDirty()
        tick++
        if (old != null) guard { engine.closeDocument(old.doc) }
        if (resume) autosave?.resume(doc, name) else autosave?.follow(doc, name, base, unsaved)
    }

    private fun string(id: Int, vararg args: Any) = getApplication<Application>().getString(id, *args)

    override fun onCleared() {
        journal.close()
        runCatching { core?.close() }
    }

    private companion object {
        const val TAG = "NightWord"
        val NEW_DOCUMENT = ByteArray(0)
    }
}
