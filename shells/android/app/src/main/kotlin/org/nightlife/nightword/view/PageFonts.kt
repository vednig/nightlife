package org.nightlife.nightword.view

import android.content.res.AssetManager
import android.graphics.Paint
import android.graphics.Typeface

/** The four Carlito faces the core measures with, configured so that drawn advances match its layout. */
class PageFonts(assets: AssetManager) {
    private val faces = listOf("Regular", "Bold", "Italic", "BoldItalic")
        .map { Typeface.createFromAsset(assets, "fonts/Carlito-$it.ttf") }

    val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.SUBPIXEL_TEXT_FLAG or Paint.LINEAR_TEXT_FLAG).apply {
        hinting = Paint.HINTING_OFF
        // Core layout v1 has no shaping: kerning and ligatures would drift from its caret positions.
        fontFeatureSettings = "'kern' off, 'liga' off, 'clig' off, 'calt' off"
    }

    /** [format] uses the contract bits (1 bold, 2 italic); [sizePx] is the em size in pixels. */
    fun paintFor(format: Int, sizePx: Float): Paint {
        paint.typeface = faces[format and 3]
        paint.textSize = sizePx
        return paint
    }
}
