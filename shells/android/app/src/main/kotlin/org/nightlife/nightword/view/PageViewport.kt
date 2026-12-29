package org.nightlife.nightword.view

/**
 * How big the page is drawn and where it sits across the window. Page measures are milli-points,
 * window measures pixels. No Android types, so the rules are tested on the JVM.
 *
 * Two views (DR-0006). Page view shows the document's real page at 25 to 400 %, panning sideways when
 * it is wider than the window. Reflow view asks the core for lines as wide as the window ([textWidth])
 * and shows the text column alone; its zoom changes the size of the text, 16 sp body text at 1.
 */
class PageViewport {
    private var width = 0f
    private var gutter = 0f
    private var lookahead = 0f
    private var bodyPx = 0f
    private var actualPx = 0f
    private var pageWidth = 1
    private var marginLeft = 0
    private var marginRight = 0

    var reflow = false
        set(value) {
            if (field != value) {
                field = value
                pan = null
            }
        }

    /** Text size in Reflow view, relative to 16 sp body text. */
    var reflowZoom = 1f

    /** Page view zoom, 1 being 100 %; null until the user zooms. */
    var pageZoom: Float? = null

    /** How far the content is scrolled sideways; null means "at home", which follows any size change. */
    private var pan: Float? = null

    /** [bodyPx] is 16 sp in pixels; [actualPx] is the pixels of one point at 100 %. */
    fun setWindow(width: Int, gutter: Float, lookahead: Float, bodyPx: Float, actualPx: Float) {
        this.width = width.toFloat()
        this.gutter = gutter
        this.lookahead = lookahead
        this.bodyPx = bodyPx
        this.actualPx = actualPx
    }

    val hasWindow: Boolean get() = width > 0

    fun setPage(width: Int, marginLeft: Int, marginRight: Int) {
        pageWidth = width.coerceAtLeast(1)
        this.marginLeft = marginLeft
        this.marginRight = marginRight
    }

    /** For a newly opened document: back to the start of the text column. */
    fun goHome() {
        pan = null
    }

    private val readable: Float get() = bodyPx / BODY_SIZE
    private val actual: Float get() = actualPx / 1000f

    /** The scale at which the whole page, margins included, is as wide as the window. */
    private val fitPage: Float get() = ((width - 2 * gutter) / pageWidth).coerceAtLeast(0f)

    /** Page view starts readable, or with the whole page across the window if that is smaller. */
    private val defaultPageZoom: Float
        get() = if (width == 0f || actual == 0f) 1f else minOf(readable, fitPage) / actual

    /** The zoom of the view in use. */
    val zoom: Float
        get() = if (reflow) reflowZoom.coerceIn(MIN_REFLOW_ZOOM, MAX_ZOOM)
        else (pageZoom ?: defaultPageZoom).coerceIn(MIN_PAGE_ZOOM, MAX_ZOOM)

    /** Pixels per milli-point. */
    val scale: Float get() = zoom * if (reflow) readable else actual

    /** The text column that fills the window at this zoom, for Reflow view. It does not depend on the text. */
    val textWidth: Int get() = ((width - 2 * gutter) / scale).toInt().coerceAtLeast(MIN_TEXT_WIDTH)

    // What is framed in the window: the whole page, or in Reflow view its text column.
    private val frameStart: Int get() = if (reflow) marginLeft else 0
    private val frameWidth: Int get() = if (reflow) pageWidth - marginLeft - marginRight else pageWidth
    private val framePx: Float get() = frameWidth * scale
    private val maxPan: Float get() = (framePx + 2 * gutter - width).coerceAtLeast(0f)
    private val panning: Boolean get() = maxPan > 0.5f

    /** Page view: the text column centred if it fits the window, else its left edge at the gutter. */
    private val homePan: Float
        get() {
            if (reflow) return 0f
            val column = (pageWidth - marginLeft - marginRight) * scale
            val left = maxOf(gutter, (width - column) / 2f)
            return (gutter + marginLeft * scale - left).coerceIn(0f, maxPan)
        }

    private val currentPan: Float get() = (pan ?: homePan).coerceIn(0f, maxPan)

    /** The window x of the page's left edge. */
    val originX: Float
        get() = (if (panning) gutter - currentPan else (width - framePx) / 2f) - frameStart * scale

    /** The pan that puts page position [inPage] pixels from the page's left edge at window x [at]. */
    private fun panPlacing(inPage: Float, at: Float): Float =
        (gutter - frameStart * scale + inPage - at).coerceIn(0f, maxPan)

    fun panBy(dx: Float) {
        if (dx != 0f) pan = (currentPan + dx).coerceIn(0f, maxPan)
    }

    val panPosition: Int get() = currentPan.toInt()
    val panRange: Int get() = maxPan.toInt()

    fun panTo(position: Float) {
        pan = position.coerceIn(0f, maxPan)
    }

    /**
     * Zooms by [factor] keeping the page point under window x [focusX] where it is. Returns the ratio
     * actually applied, which is 1 at either limit, so the caller can keep the height in step.
     */
    fun zoomBy(factor: Float, focusX: Float): Float {
        if (width == 0f) return 1f
        val before = scale
        val pageX = (focusX - originX) / before
        val least = if (reflow) MIN_REFLOW_ZOOM else MIN_PAGE_ZOOM
        val next = (zoom * factor).coerceIn(least, MAX_ZOOM)
        if (next == zoom) return 1f
        if (reflow) reflowZoom = next else pageZoom = next
        pan = panPlacing(pageX * scale, focusX)
        return scale / before
    }

    /** Back to the view's starting size. */
    fun resetZoom() {
        if (reflow) reflowZoom = 1f else pageZoom = null
        pan = null
    }

    /** What [zoomBy] needs to make the whole page as wide as the window. */
    val fitFactor: Float get() = if (scale == 0f) 1f else fitPage / scale

    /**
     * Pans so a caret at page x [caretX] (milli-points) is in view. A visible caret moves nothing, so
     * a tap never shifts the page under the finger. Home is preferred whenever it shows the caret, so
     * a new line starts where the previous one did.
     */
    fun follow(caretX: Int) {
        if (width == 0f) return
        val inPage = caretX * scale
        val x = originX + inPage
        if (x >= gutter - 0.5f && x <= width - gutter + 0.5f) return
        val atHome = gutter - homePan - frameStart * scale + inPage
        pan = when {
            atHome >= gutter - 0.5f && atHome <= width - lookahead -> null
            x > width - gutter -> panPlacing(inPage, width - lookahead)
            else -> panPlacing(inPage, width / 3f)
        }
    }

    companion object {
        /** The size 16 sp is measured against, in milli-points. */
        const val BODY_SIZE = 11_000f
        const val MIN_PAGE_ZOOM = 0.25f
        const val MIN_REFLOW_ZOOM = 0.5f
        const val MAX_ZOOM = 4f
        /** The narrowest page the core lays out, in milli-points. */
        const val MIN_TEXT_WIDTH = 36_000
    }
}
