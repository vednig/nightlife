package org.nightlife.nightword

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.nightlife.nightword.view.PageViewport

/** Zoom and pan rules for a US Letter page with 1 inch margins. Pure arithmetic, no device. */
class PageViewportTest {
    private companion object {
        const val PAGE = 612_000
        const val MARGIN = 72_000
        const val COLUMN_END = PAGE - 2 * MARGIN
        const val NEAR = 0.6f
    }

    private fun PageViewport.window(width: Int, density: Float) =
        setWindow(width, 8 * density, 48 * density, 16 * density, 4f / 3f * density)

    private fun viewport(width: Int, density: Float) = PageViewport().apply {
        window(width, density)
        setPage(PAGE, MARGIN, MARGIN)
    }

    private fun phone() = viewport(1080, 2.625f)
    private fun tablet() = viewport(2560, 2f)

    /** A phone's Page view zoomed until the column is wider than the window. */
    private fun zoomedPhone() = phone().apply {
        pageZoom = 1.2f
        goHome()
    }

    /** Window x of a column position, [x] milli-points from the column's left edge. */
    private fun PageViewport.screen(x: Int) = originX + (MARGIN + x) * scale

    // ---- Page view ----

    @Test fun aPhoneStartsPageViewWithTheWholePageAcrossTheWindow() {
        val v = phone()
        assertEquals(8 * 2.625f, v.originX, NEAR)
        assertEquals(1080 - 8 * 2.625f, v.originX + PAGE * v.scale, NEAR)
        assertEquals(0, v.panRange)
    }

    @Test fun aTabletStartsPageViewAtTheReadableSizeAndCentred() {
        val v = tablet()
        assertEquals(16 * 2f, v.scale * PageViewport.BODY_SIZE, 0.01f)
        assertEquals((2560 - PAGE * v.scale) / 2, v.originX, NEAR)
        v.panBy(500f)
        assertEquals((2560 - PAGE * v.scale) / 2, v.originX, NEAR)
    }

    @Test fun pageZoomRunsFromAQuarterToFourTimesActualSize() {
        val v = phone()
        v.zoomBy(0.001f, 540f)
        assertEquals(0.25f, v.zoom, 0.001f)
        assertEquals(1f, v.zoomBy(0.5f, 540f), 0f)
        v.zoomBy(1000f, 540f)
        assertEquals(4f, v.zoom, 0.001f)
        assertEquals(1f, v.zoomBy(2f, 540f), 0f)
        assertEquals("100 % is 4/3 dp to the point", 4 * 4f / 3f * 2.625f, v.scale * 1000, 0.01f)
    }

    @Test fun aZoomedPageStartsAtTheTextColumnWithTheMarginScrolledAway() {
        val v = zoomedPhone()
        assertEquals(8 * 2.625f, v.screen(0), NEAR)
        assertTrue("The margin is off screen, not squeezed", v.originX < 0)
        v.panBy(-100_000f)
        assertEquals("Panning back shows the whole margin", 8 * 2.625f, v.originX, NEAR)
    }

    @Test fun aColumnThatFitsIsCentredWhenThePageDoesNot() {
        val v = viewport(1500, 2f)
        v.pageZoom = 1.1f
        val column = COLUMN_END * v.scale
        assertTrue(PAGE * v.scale > 1500 && column < 1500)
        assertEquals((1500 - column) / 2, v.screen(0), NEAR)
    }

    @Test fun aVisibleCaretMovesNothing() {
        val v = zoomedPhone()
        val before = v.originX
        v.follow(MARGIN)
        v.follow(MARGIN + 150_000)
        assertEquals(before, v.originX, 0f)
    }

    @Test fun typingPastTheEdgePansAndANewLineReturns() {
        val v = zoomedPhone()
        val home = v.originX
        var x = 0
        while (x <= COLUMN_END) {
            v.follow(MARGIN + x)
            assertTrue("caret at $x is at ${v.screen(x)}", v.screen(x) in 0f..1080f)
            x += 5_000
        }
        assertTrue(v.originX < home)
        v.follow(MARGIN)
        assertEquals("A new line starts where the last one did", home, v.originX, NEAR)
    }

    @Test fun movingBackIntoALongLineKeepsTextBeforeTheCaretInView() {
        val v = zoomedPhone()
        v.follow(MARGIN + COLUMN_END)
        v.follow(MARGIN + 200_000)
        assertTrue(v.screen(200_000) in 0f..1080f)
        // Further along than home can show.
        v.panBy(100_000f)
        v.follow(MARGIN + 260_000)
        assertEquals(1080f / 3, v.screen(260_000), NEAR)
    }

    @Test fun pinchKeepsThePointBetweenTheFingersStill() {
        val v = zoomedPhone()
        v.panBy(600f)
        val pageX = (500f - v.originX) / v.scale
        assertEquals(1.5f, v.zoomBy(1.5f, 500f), 0.001f)
        assertEquals(500f, v.originX + pageX * v.scale, NEAR)
    }

    @Test fun fitPageShowsBothMarginsAndResetReturnsToTheStart() {
        val v = tablet()
        val start = v.zoom
        v.zoomBy(2f, 100f)
        v.zoomBy(v.fitFactor, 1280f)
        assertEquals(16f, v.originX, NEAR)
        assertEquals(2560 - 16f, v.originX + PAGE * v.scale, NEAR)
        v.resetZoom()
        assertEquals(start, v.zoom, 0.001f)
    }

    // ---- Reflow view ----

    /** What the core returns for a text column of [PageViewport.textWidth]: that column and its margins. */
    private fun PageViewport.reflowed(margin: Int = 45_000) = setPage(textWidth + 2 * margin, margin, margin)

    private fun reflowPhone() = phone().apply {
        reflow = true
        reflowed()
    }

    @Test fun reflowDrawsSixteenSpTextInAColumnAsWideAsTheWindow() {
        val v = reflowPhone()
        assertEquals(16 * 2.625f, v.scale * PageViewport.BODY_SIZE, 0.01f)
        assertEquals((1080 - 2 * 21f), v.textWidth * v.scale, 1f)
        assertEquals("The column starts at the gutter", 21f, v.originX + 45_000 * v.scale, 1f)
        assertEquals(0, v.panRange)
    }

    @Test fun theReflowWidthFollowsTheWindowAndTheZoomOnly() {
        val v = reflowPhone()
        val portrait = v.textWidth
        v.panBy(500f)
        v.follow(200_000)
        v.setPage(999_000, 72_000, 72_000)
        assertEquals("Nothing about the page changes it", portrait, v.textWidth)
        v.window(2280, 2.625f)
        assertTrue("Turning the phone widens it", v.textWidth > 2 * portrait)
        v.window(1080, 2.625f)
        assertEquals(portrait, v.textWidth)
        v.zoomBy(2f, 540f)
        assertEquals("Bigger text, narrower column", portrait / 2f, v.textWidth.toFloat(), 2f)
    }

    @Test fun aPinchInReflowPansUntilTheLinesAreReWrapped() {
        val v = reflowPhone()
        v.zoomBy(2f, 540f)
        assertTrue(v.panRange > 0)
        v.goHome()
        v.reflowed()
        assertEquals(0, v.panRange)
    }

    @Test fun eachViewKeepsItsOwnZoom() {
        val v = reflowPhone()
        v.zoomBy(10f, 540f)
        assertEquals(PageViewport.MAX_ZOOM, v.zoom, 0f)
        v.zoomBy(0.001f, 540f)
        assertEquals(PageViewport.MIN_REFLOW_ZOOM, v.zoom, 0f)
        v.reflow = false
        v.setPage(PAGE, MARGIN, MARGIN)
        assertEquals(8 * 2.625f, v.originX, NEAR)
        v.reflow = true
        assertEquals(PageViewport.MIN_REFLOW_ZOOM, v.zoom, 0f)
    }

    @Test fun beforeTheFirstLayoutNothingDividesByZero() {
        val v = PageViewport()
        v.setWindow(0, 21f, 126f, 42f, 3.5f)
        assertTrue(v.scale > 0f)
        v.follow(100_000)
        v.reflow = true
        assertTrue(v.scale > 0f)
    }
}
