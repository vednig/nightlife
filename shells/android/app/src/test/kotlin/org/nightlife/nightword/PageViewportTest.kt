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

    private fun viewport(width: Int, density: Float) = PageViewport().apply {
        setWindow(width, 8 * density, 48 * density, 16 * density)
        setPage(PAGE, MARGIN, MARGIN)
    }

    private fun phone() = viewport(1080, 2.625f)
    private fun tablet() = viewport(2560, 2f)

    /** Window x of a column position, [x] milli-points from the column's left edge. */
    private fun PageViewport.screen(x: Int) = originX + (MARGIN + x) * scale

    @Test fun bodyTextIsSixteenSpAtTheDefaultZoom() {
        assertEquals(16 * 2.625f, phone().scale * PageViewport.BODY_SIZE, 0.01f)
        assertEquals(16 * 2f, tablet().scale * PageViewport.BODY_SIZE, 0.01f)
    }

    @Test fun aPhoneStartsAtTheTextColumnWithTheMarginScrolledAway() {
        val v = phone()
        assertEquals(8 * 2.625f, v.screen(0), NEAR)
        assertTrue("The margin is off screen, not squeezed", v.originX < 0)
        assertEquals(PAGE * v.scale, v.screen(COLUMN_END) - v.originX + MARGIN * v.scale, NEAR)
        v.panBy(-100_000f)
        assertEquals("Panning back shows the whole margin", 8 * 2.625f, v.originX, NEAR)
    }

    @Test fun aTabletShowsThePageCentredAndCannotBePanned() {
        val v = tablet()
        assertEquals((2560 - PAGE * v.scale) / 2, v.originX, NEAR)
        v.panBy(500f)
        assertEquals(0, v.panRange)
        assertEquals((2560 - PAGE * v.scale) / 2, v.originX, NEAR)
    }

    @Test fun aColumnThatFitsIsCentredWhenThePageDoesNot() {
        val v = viewport(1500, 2f)
        val column = COLUMN_END * v.scale
        assertEquals((1500 - column) / 2, v.screen(0), NEAR)
    }

    @Test fun aVisibleCaretMovesNothing() {
        val v = phone()
        val before = v.originX
        v.follow(MARGIN)
        v.follow(MARGIN + 150_000)
        assertEquals(before, v.originX, 0f)
    }

    @Test fun typingPastTheEdgePansAndANewLineReturns() {
        val v = phone()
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
        val v = phone()
        v.follow(MARGIN + COLUMN_END)
        v.follow(MARGIN + 250_000)
        assertTrue(v.screen(250_000) in 0f..1080f)
        v.panBy(100_000f)
        v.follow(MARGIN + 250_000)
        assertEquals(1080f / 3, v.screen(250_000), NEAR)
    }

    @Test fun pinchKeepsThePointBetweenTheFingersStill() {
        val v = phone()
        v.panBy(600f)
        val pageX = (500f - v.originX) / v.scale
        assertEquals(1.5f, v.zoomBy(1.5f, 500f), 0.001f)
        assertEquals(500f, v.originX + pageX * v.scale, NEAR)
    }

    @Test fun zoomRunsFromTheWholePageToFourTimesTheReadableSize() {
        val v = phone()
        v.zoomBy(0.001f, 540f)
        assertEquals("The whole page is in the window", 8 * 2.625f, v.originX, NEAR)
        assertEquals(1080 - 8 * 2.625f, v.originX + PAGE * v.scale, NEAR)
        assertEquals(1f, v.zoomBy(0.5f, 540f), 0f)
        v.zoomBy(1000f, 540f)
        assertEquals(PageViewport.MAX_ZOOM, v.zoom, 0.001f)
        assertEquals(1f, v.zoomBy(2f, 540f), 0f)
        v.resetZoom()
        assertEquals(1f, v.zoom, 0f)
        assertEquals(8 * 2.625f, v.screen(0), NEAR)
    }

    @Test fun fitPageShowsBothMargins() {
        val v = phone()
        v.zoomBy(v.fitFactor, 540f)
        assertTrue(v.originX >= 0f)
        assertTrue(v.originX + PAGE * v.scale <= 1080f)
    }

    @Test fun zoomSurvivesANewWindow() {
        val v = phone()
        v.restoreZoom(2f)
        v.setWindow(2400, 21f, 126f, 42f)
        assertEquals(2 * 42f, v.scale * PageViewport.BODY_SIZE, 0.01f)
    }

    @Test fun beforeTheFirstLayoutTheScaleIsUsable() {
        val v = PageViewport()
        v.setWindow(0, 21f, 126f, 42f)
        assertTrue(v.scale > 0f)
        v.follow(100_000)
    }
}
