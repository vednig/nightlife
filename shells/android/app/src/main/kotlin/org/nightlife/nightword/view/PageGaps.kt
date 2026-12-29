package org.nightlife.nightword.view

/**
 * Maps the core's stacked pages to what is on screen. Page view shows them as they are. Reflow view has
 * no pages to show, so the bottom margin of one and the top margin of the next are left out.
 */
class PageGaps(private val pageHeight: Int, private val top: Int, private val bottom: Int) {
    private val content: Int get() = (pageHeight - top - bottom).coerceAtLeast(1)
    private val hides: Boolean get() = top + bottom > 0

    /** Where the core's [y] is shown; a y inside a hidden margin shows at the edge of the text. */
    fun toView(y: Int): Int {
        if (!hides) return y
        val page = y / pageHeight
        return page * content + (y - page * pageHeight - top).coerceIn(0, content)
    }

    /** The core's y shown at [view]. */
    fun fromView(view: Int): Int {
        if (!hides) return view
        val at = view.coerceAtLeast(0)
        val page = at / content
        return page * pageHeight + top + (at - page * content)
    }

    /**
     * How much of the core's canvas a window [height] tall can reach across. It does not depend on where
     * the window is, so scrolling never asks for a differently sized range.
     */
    fun span(height: Int): Int = if (!hides) height else height + (height / content + 2) * (top + bottom)

    companion object {
        val NONE = PageGaps(1, 0, 0)
    }
}
