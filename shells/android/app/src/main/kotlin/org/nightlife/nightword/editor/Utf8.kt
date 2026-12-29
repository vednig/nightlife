package org.nightlife.nightword.editor

/** UTF-8 byte length of one code point. The bridge addresses text in bytes, Android in UTF-16. */
fun utf8Width(codePoint: Int): Int = when {
    codePoint < 0x80 -> 1
    codePoint < 0x800 -> 2
    codePoint < 0x10000 -> 3
    else -> 4
}

fun utf8Length(text: CharSequence): Int {
    var i = 0
    var n = 0
    while (i < text.length) {
        val cp = Character.codePointAt(text, i)
        n += utf8Width(cp)
        i += Character.charCount(cp)
    }
    return n
}

/** UTF-16 index of the last code point boundary at or before [byteOffset]. */
fun utf16Index(text: String, byteOffset: Int): Int {
    var i = 0
    var bytes = 0
    while (i < text.length) {
        val cp = text.codePointAt(i)
        val next = bytes + utf8Width(cp)
        if (next > byteOffset) break
        bytes = next
        i += Character.charCount(cp)
    }
    return i
}
