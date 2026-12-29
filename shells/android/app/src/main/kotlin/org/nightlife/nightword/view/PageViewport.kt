package org.nightlife.nightword.view

/**
 * Where the page sits across the window: zoom and horizontal position. The core lays a page out at the
 * document's own width, so zooming never re-wraps a line. Page measures are milli-points, window
 * measures pixels. No Android types, so the rules are tested on the JVM.
 *
 * At zoom 1 body text (11 pt) is drawn at the platform's 16 sp, which is wider than a phone: the page
 * pans sideways and starts with the text column at the window's edge. The margins are part of the page
 * and are never cut off or squeezed, only scrolled out of view.
 */
class PageViewport {
    private var width = 0f
    private var gutter = 0f
    private var lookahead = 0f
    private var bodyPx = 0f
    private var pageWidth = 1
    private var marginLeft = 0
    private var marginRight = 0

    /** Relative to the readable size; kept between windows and documents. */
    var zoom = 1f
        private set

    /** How far the page is scrolled sideways; null means "at home", which follows any size change. */
    private var pan: Float? = null

    fun setWindow(width: Int, gutter: Float, lookahead: Float, bodyPx: Float) {
        this.width = width.toFloat()
        this.gutter = gutter
        this.lookahead = lookahead
        this.bodyPx = bodyPx
    }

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

    /** The scale at which the whole page, margins included, is as wide as the window. */
    private val fitPage: Float get() = ((width - 2 * gutter) / pageWidth).coerceAtLeast(0f)

    val minZoom: Float get() = if (width == 0f || readable == 0f) 1f else minOf(fitPage / readable, 1f)

    val maxZoom: Float get() = if (width == 0f || readable == 0f) MAX_ZOOM else maxOf(MAX_ZOOM, fitPage / readable)

    /** Pixels per milli-point. */
    val scale: Float get() = readable * zoom.coerceIn(minZoom, maxZoom)

    private val pagePx: Float get() = pageWidth * scale
    private val maxPan: Float get() = (pagePx + 2 * gutter - width).coerceAtLeast(0f)

    /** The text column centred if it fits the window, else its left edge at the gutter. */
    private val homePan: Float
        get() {
            val column = (pageWidth - marginLeft - marginRight) * scale
            val left = maxOf(gutter, (width - column) / 2f)
            return (gutter + marginLeft * scale - left).coerceIn(0f, maxPan)
        }

    private val currentPan: Float get() = (pan ?: homePan).coerceIn(0f, maxPan)

    /** The window x of the page's left edge. */
    val originX: Float get() = if (maxPan <= 0.5f) (width - pagePx) / 2f else gutter - currentPan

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
        zoom = (zoom.coerceIn(minZoom, maxZoom) * factor).coerceIn(minZoom, maxZoom)
        val after = scale
        pan = (gutter - (focusX - pageX * after)).coerceIn(0f, maxPan)
        return after / before
    }

    /** Back to readable size at the start of the column. */
    fun resetZoom() {
        zoom = 1f
        pan = null
    }

    fun restoreZoom(value: Float) {
        zoom = value
    }

    /** What [zoomBy] needs to make the whole page as wide as the window. */
    val fitFactor: Float
        get() = if (readable == 0f) 1f else fitPage / readable / zoom.coerceIn(minZoom, maxZoom)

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
        val atHome = gutter - homePan + inPage
        pan = when {
            atHome >= gutter - 0.5f && atHome <= width - lookahead -> null
            x > width - gutter -> (gutter + inPage - (width - lookahead)).coerceIn(0f, maxPan)
            else -> (gutter + inPage - width / 3f).coerceIn(0f, maxPan)
        }
    }

    companion object {
        /** The size the readable zoom is measured against, in milli-points. */
        const val BODY_SIZE = 11_000f
        /** 400 % of the readable size. */
        const val MAX_ZOOM = 4f
    }
}
