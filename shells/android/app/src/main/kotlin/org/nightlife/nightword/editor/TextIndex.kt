package org.nightlife.nightword.editor

import java.text.BreakIterator

/** A position as the bridge names it: paragraph and UTF-8 byte offset. */
data class Pos(val para: Int, val byte: Int) : Comparable<Pos> {
    override fun compareTo(other: Pos): Int = compareValuesBy(this, other, Pos::para, Pos::byte)

    companion object {
        val START = Pos(0, 0)
    }
}

/**
 * A read-only cache of the core's paragraph texts, used to translate between bridge positions and
 * the flat UTF-16 offsets that Android IME and accessibility APIs speak (paragraphs joined by '\n').
 */
class TextIndex(paragraphs: List<String>) {
    val paragraphs: List<String> = paragraphs.ifEmpty { listOf("") }
    val text: String = this.paragraphs.joinToString("\n")
    private val starts = IntArray(this.paragraphs.size)
    private val bytes = IntArray(this.paragraphs.size) { utf8Length(this.paragraphs[it]) }

    init {
        var at = 0
        this.paragraphs.forEachIndexed { i, p ->
            starts[i] = at
            at += p.length + 1
        }
    }

    val end: Pos get() = Pos(paragraphs.lastIndex, bytes.last())

    fun byteLength(para: Int): Int = bytes[para]

    fun clamp(pos: Pos): Pos {
        if (pos.para < 0) return Pos.START
        if (pos.para > paragraphs.lastIndex) return end
        val p = paragraphs[pos.para]
        return Pos(pos.para, utf8Length(p.substring(0, utf16Index(p, pos.byte.coerceAtLeast(0)))))
    }

    fun toFlat(pos: Pos): Int {
        val p = clamp(pos)
        return starts[p.para] + utf16Index(paragraphs[p.para], p.byte)
    }

    fun toPos(flat: Int): Pos {
        val at = flat.coerceIn(0, text.length)
        var para = starts.binarySearch(at)
        if (para < 0) para = -para - 2
        val p = paragraphs[para]
        var i = at - starts[para]
        if (i in 1 until p.length && p[i].isLowSurrogate() && p[i - 1].isHighSurrogate()) i--
        return Pos(para, utf8Length(p.substring(0, i)))
    }

    /** Bytes between two positions, counting each paragraph break as one, as `nl_txn_delete_text` does. */
    fun byteDistance(from: Pos, to: Pos): Int {
        var n = to.byte - from.byte
        for (i in from.para until to.para) n += bytes[i] + 1
        return n
    }

    fun next(pos: Pos): Pos = toPos(boundary(toFlat(pos), BreakIterator.getCharacterInstance(), forward = true))

    fun previous(pos: Pos): Pos = toPos(boundary(toFlat(pos), BreakIterator.getCharacterInstance(), forward = false))

    fun nextWord(pos: Pos): Pos {
        val words = BreakIterator.getWordInstance().also { it.setText(text) }
        var at = toFlat(pos)
        do {
            val b = words.following(at)
            if (b == BreakIterator.DONE) return end
            at = b
        } while (at < text.length && !text[at - 1].isLetterOrDigit())
        return toPos(at)
    }

    fun previousWord(pos: Pos): Pos {
        val words = BreakIterator.getWordInstance().also { it.setText(text) }
        var at = toFlat(pos)
        while (at > 0) {
            val b = words.preceding(at)
            if (b == BreakIterator.DONE) return Pos.START
            at = b
            if (text[at].isLetterOrDigit()) break
        }
        return toPos(at)
    }

    /** The word (or single separator) under [pos]. */
    fun wordAt(pos: Pos): Pair<Pos, Pos> {
        if (text.isEmpty()) return Pos.START to Pos.START
        val at = toFlat(pos).coerceAtMost(text.length - 1)
        val words = BreakIterator.getWordInstance().also { it.setText(text) }
        val end = words.following(at).let { if (it == BreakIterator.DONE) text.length else it }
        val start = words.previous().let { if (it == BreakIterator.DONE) 0 else it }
        return toPos(start) to toPos(end)
    }

    private fun boundary(at: Int, iterator: BreakIterator, forward: Boolean): Int {
        iterator.setText(text)
        val b = if (forward) {
            if (at >= text.length) return text.length
            iterator.following(at)
        } else {
            if (at <= 0) return 0
            iterator.preceding(at)
        }
        return if (b == BreakIterator.DONE) at else b
    }
}
