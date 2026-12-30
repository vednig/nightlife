package org.nightlife.nightword.editor

import org.nightlife.nightword.bridge.Edit
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.files.EditJournal
import java.io.IOException

/** Keeps [journal] in step with the open document: every committed edit, as the core reports it. */
class Autosave(
    private val core: NightlifeCore,
    val journal: EditJournal,
    /** Whether the document as it stands differs from its file. */
    private val dirty: () -> Boolean,
    private val onFailure: (Exception) -> Unit,
) {
    private var doc = NONE
    var name: String? = null

    /** Set while an earlier run's journal awaits a decision: nothing is written over it. */
    var suspended = false

    /**
     * How often the document has been serialised here. The core counts each as the latest save, so a
     * save that sees this move must not mark the document saved.
     */
    var serialisations = 0
        private set

    init {
        core.onEdit = ::edited
    }

    /**
     * Starts over for [doc]. [base] is what it was made from: the bytes it was opened from, or none for
     * a new document. With null it is serialised now, as a snapshot.
     */
    fun follow(doc: Long, name: String?, base: ByteArray?, dirty: Boolean) {
        this.doc = doc
        this.name = name
        if (suspended) return
        write { journal.start(base ?: serialise(), name, dirty, pristine = base != null) }
    }

    /** Carries on the journal [doc] has just been rebuilt from. */
    fun resume(doc: Long, name: String?) {
        this.doc = doc
        this.name = name
        if (suspended) return
        write { if (!journal.resume()) snapshot() }
    }

    /** Takes a new snapshot once replaying the edits would be long. */
    fun compactIfLong(records: Int = COMPACT_RECORDS) {
        if (doc != NONE && !suspended && journal.records >= records) write { snapshot() }
    }

    /** The document as it stands is what its file holds. */
    fun clean() {
        if (!suspended) write { journal.markClean(name) }
    }

    /** The user has discarded the changes and is leaving. */
    fun forget() {
        doc = NONE
        if (!suspended) journal.delete()
    }

    private fun edited(doc: Long, edit: Edit) {
        if (doc != this.doc || suspended) return
        write { if (!journal.append(edit)) snapshot() }
    }

    private fun snapshot() = journal.start(serialise(), name, dirty(), pristine = false)

    private fun serialise(): ByteArray {
        serialisations++
        return core.saveDocx(doc)
    }

    /** A journal that could not be written is closed, so that the next edit tries a new snapshot. */
    private inline fun write(block: () -> Unit) {
        try {
            block()
        } catch (e: IOException) {
            journal.close()
            onFailure(e)
        } catch (e: NightlifeError) {
            journal.close()
            onFailure(e)
        }
    }

    companion object {
        private const val NONE = 0L
        const val COMPACT_RECORDS = 5_000
    }
}

/**
 * The document [draft] describes, and whether all of it could be rebuilt. What the core refuses is left
 * out from there on.
 */
fun NightlifeCore.rebuild(draft: EditJournal.Recovered): Pair<Long, Boolean> {
    val doc = if (draft.base.isEmpty()) newDocument() else openDocx(draft.base)
    return doc to (replay(doc, draft.edits) && !draft.truncated)
}

private fun NightlifeCore.replay(doc: Long, edits: List<Edit>): Boolean = try {
    edits.all { edit ->
        when (edit) {
            Edit.Undo -> undo(doc)
            Edit.Redo -> redo(doc)
            is Edit.Transaction -> {
                transaction(doc) {
                    for (op in edit.ops) {
                        when (op) {
                            is Edit.Insert -> insert(op.para, op.byteOffset, op.text)
                            is Edit.Delete -> delete(op.para, op.byteOffset, op.byteLength)
                            is Edit.Format -> setFormat(op.para, op.byteOffset, op.byteLength, op.mask, op.values)
                        }
                    }
                }
                true
            }
        }
    }
} catch (e: NightlifeError) {
    false
}
