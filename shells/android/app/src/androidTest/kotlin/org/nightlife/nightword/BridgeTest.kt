package org.nightlife.nightword

import android.graphics.Paint
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.nightlife.nightword.editor.DisplayList
import org.nightlife.nightword.view.PageFonts

/** [CoreContractChecks] on the device, plus the one check that needs Android's text stack. */
@RunWith(AndroidJUnit4::class)
class BridgeTest : CoreContractChecks() {
    override val fakeCore = BuildConfig.USING_FAKE_CORE

    /** The shell draws runs with Android's Carlito; its widths must agree with the core's layout. */
    @Test fun androidTextAdvancesMatchTheDisplayList() {
        val doc = core.openDocx(Fixtures.docx(Fixtures.paragraph("AVATAR Wavy fi fl To. 0123456789 minimum")))
        val fonts = PageFonts(InstrumentationRegistry.getInstrumentation().targetContext.assets)
        val list = DisplayList.parse(core.layoutRange(doc, 612_000, 0, 1_000_000))
        val run = list.lines.first().runs.first()
        // With the em size set to the font size in milli-points, pixels are milli-points.
        val paint: Paint = fonts.paintFor(run.format, run.size.toFloat())
        val drawn = paint.measureText(run.text)
        assertEquals(run.width.toFloat(), drawn, run.width * 0.005f)
    }
}
