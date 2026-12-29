package org.nightlife.nightword.view

/** ARGB colours for the document canvas. */
data class PageColors(
    val canvas: Int,
    val page: Int,
    val pageEdge: Int,
    val text: Int,
    val caret: Int,
    val selection: Int,
    val focus: Int,
) {
    companion object {
        val LIGHT = PageColors(0xFFE4E3EC.toInt(), 0xFFFFFFFF.toInt(), 0xFFC6C5D0.toInt(), 0xFF1A1B21.toInt(),
            0xFF3D3A9E.toInt(), 0x4D5552C4, 0xFF3D3A9E.toInt())
        val DARK = PageColors(0xFF0C0C11.toInt(), 0xFF1E1F25.toInt(), 0xFF46464F.toInt(), 0xFFE4E1E9.toInt(),
            0xFFC2C1FF.toInt(), 0x66807DE0, 0xFFC2C1FF.toInt())
        val LIGHT_HIGH_CONTRAST = PageColors(0xFFFFFFFF.toInt(), 0xFFFFFFFF.toInt(), 0xFF000000.toInt(),
            0xFF000000.toInt(), 0xFF000000.toInt(), 0x660000FF, 0xFF1F1A7A.toInt())
        val DARK_HIGH_CONTRAST = PageColors(0xFF000000.toInt(), 0xFF000000.toInt(), 0xFFFFFFFF.toInt(),
            0xFFFFFFFF.toInt(), 0xFFFFFFFF.toInt(), 0x99807DE0.toInt(), 0xFFE2DFFF.toInt())
    }
}
