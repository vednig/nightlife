package org.nightlife.nightword

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.nightlife.nightword.view.PageGaps

/** Reflow view leaves out the margins between the core's pages. */
class PageGapsTest {
    private val gaps = PageGaps(792_000, 72_000, 72_000)

    @Test fun theMarginsBetweenPagesAreNotShown() {
        assertEquals("The text starts at the top", 0, gaps.toView(72_000))
        assertEquals("The end of page 1 meets the start of page 2", gaps.toView(720_000), gaps.toView(792_000 + 72_000))
        assertEquals(792_000 + 72_000, gaps.fromView(648_000))
    }

    @Test fun positionsOnAPageSurviveTheRoundTrip() {
        for (page in 0..3) {
            var y = page * 792_000 + 72_000
            while (y < page * 792_000 + 720_000) {
                assertEquals(y, gaps.fromView(gaps.toView(y)))
                y += 13_000
            }
        }
    }

    @Test fun theRangeAskedForReachesAcrossTheWindowWhereverItIs() {
        for (height in listOf(1_000, 300_000, 648_000, 2_000_000)) {
            var view = 0
            while (view < 3_000_000) {
                val needed = gaps.fromView(view + height) - gaps.fromView(view)
                assertTrue("height $height at $view needs $needed", needed <= gaps.span(height))
                view += 7_000
            }
        }
    }

    @Test fun pageViewShowsThePagesAsTheyAre() {
        assertEquals(800_000, PageGaps.NONE.toView(800_000))
        assertEquals(800_000, PageGaps.NONE.fromView(800_000))
        assertEquals(500_000, PageGaps.NONE.span(500_000))
    }
}
