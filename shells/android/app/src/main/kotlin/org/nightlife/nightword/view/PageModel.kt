package org.nightlife.nightword.view

import org.nightlife.nightword.editor.EditorSession

/**
 * The view in use and the width the core lays the document out at. The view calls [applyLayout] when
 * its window, its zoom or the view changes and when a document is opened. Editing never goes through
 * here, and the width depends on nothing that editing changes, so the core's cached layout survives
 * typing.
 */
class PageModel {
    val viewport = PageViewport()
    var session: EditorSession? = null

    /** Lays out for the current window, zoom and view. True if the lines may have moved. */
    fun applyLayout(): Boolean {
        val s = session ?: return false
        if (!viewport.hasWindow) return false
        val changed = if (viewport.reflow) s.reflow(viewport.textWidth) else s.showPage()
        val list = s.geometry.list
        viewport.setPage(list.pageWidth, list.margin, list.marginRight)
        return changed
    }

    val gaps: PageGaps
        get() {
            val list = session?.geometry?.list
            return if (list == null || !viewport.reflow) PageGaps.NONE
            else PageGaps(list.pageHeight, list.marginTop, list.marginBottom)
        }
}
