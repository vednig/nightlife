package org.nightlife.nightword.editor

import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError

/**
 * The bytes to save, proved before any file is touched: the core opens them again and finds the same
 * text. Throws [NightlifeError] if it does not.
 */
fun NightlifeCore.checkedSave(session: EditorSession): ByteArray {
    val bytes = saveDocx(session.doc)
    val again = openDocx(bytes)
    try {
        if (paragraphs(again) != session.index.paragraphs) {
            throw NightlifeError.Internal("The saved form of this document did not read back the same, so it was not written.")
        }
    } finally {
        closeDocument(again)
    }
    return bytes
}
