package org.nightlife.nightword.editor

/**
 * Caret placement, hit testing and selection boxes, computed only from the core's run positions and
 * per-code-point advances. No text is measured here.
 */
class Geometry(val list: DisplayList) {
    data class Caret(val x: Int, val y: Int, val height: Int, val line: Int)
    data class Box(val left: Int, val top: Int, val right: Int, val bottom: Int)

    /** Index of the line showing [pos]; at a wrap point the later line wins. */
    fun lineOf(pos: Pos): Int {
        var found = -1
        for ((i, line) in list.lines.withIndex()) {
            if (line.para != pos.para) {
                if (line.para > pos.para) break
                continue
            }
            if (found < 0 || line.start <= pos.byte) found = i
        }
        return if (found >= 0) found else list.lines.lastIndex.coerceAtLeast(0)
    }

    /** Whether a line holding [pos] is among these; a range layout holds only some. */
    fun covers(pos: Pos): Boolean = list.lines.any { it.para == pos.para && pos.byte >= it.start && pos.byte <= it.end }

    fun caret(pos: Pos): Caret {
        if (list.lines.isEmpty()) return Caret(list.margin, list.margin, 17_000, 0)
        val i = lineOf(pos)
        val line = list.lines[i]
        return Caret(xAt(line, pos.byte), line.y, line.height, i)
    }

    fun xAt(line: DisplayList.Line, byte: Int): Int {
        var x = list.margin
        for (run in line.runs) {
            if (byte <= run.byteStart) return run.x
            if (byte < run.byteEnd) {
                var at = run.byteStart
                var cx = run.x
                var i = 0
                var cp = 0
                while (at < byte && i < run.text.length) {
                    val code = run.text.codePointAt(i)
                    cx += run.advances[cp++]
                    at += utf8Width(code)
                    i += Character.charCount(code)
                }
                return cx
            }
            x = run.x + run.width
        }
        return x
    }

    fun hitTest(x: Int, y: Int): Pos {
        if (list.lines.isEmpty()) return Pos.START
        var i = list.lines.indexOfFirst { y < it.y + it.height }
        if (i < 0) i = list.lines.lastIndex
        return Pos(list.lines[i].para, byteAt(i, x))
    }

    /** The position on line [index] whose caret is closest to [x]. */
    fun byteAt(index: Int, x: Int): Int {
        val line = list.lines[index]
        var best = line.start
        var bestDistance = Int.MAX_VALUE
        var lastChar = 0
        for (run in line.runs) {
            var cx = run.x
            var at = run.byteStart
            var i = 0
            var cp = 0
            while (true) {
                val distance = kotlin.math.abs(cx - x)
                if (distance < bestDistance) {
                    bestDistance = distance
                    best = at
                }
                if (i >= run.text.length) break
                val code = run.text.codePointAt(i)
                lastChar = code
                cx += run.advances[cp++]
                at += utf8Width(code)
                i += Character.charCount(code)
            }
        }
        // Past the end of a wrapped line the end offset would draw on the next line; stay on this one.
        val wraps = list.lines.getOrNull(index + 1)?.let { it.para == line.para && it.start == line.end } == true
        if (wraps && best == line.end && line.end > line.start) best -= utf8Width(lastChar)
        return best
    }

    fun lineStart(pos: Pos): Pos {
        if (list.lines.isEmpty()) return pos
        return Pos(pos.para, list.lines[lineOf(pos)].start)
    }

    fun lineEnd(pos: Pos): Pos {
        if (list.lines.isEmpty()) return pos
        val i = lineOf(pos)
        return Pos(pos.para, byteAt(i, Int.MAX_VALUE / 2))
    }

    /** Position [delta] lines away, aiming for horizontal position [goalX]; null beyond either end. */
    fun vertical(pos: Pos, delta: Int, goalX: Int): Pos? {
        if (list.lines.isEmpty()) return null
        val target = lineOf(pos) + delta
        if (target !in list.lines.indices) return null
        return Pos(list.lines[target].para, byteAt(target, goalX))
    }

    fun selectionBoxes(from: Pos, to: Pos): List<Box> {
        if (from >= to) return emptyList()
        return list.lines.mapIndexedNotNull { i, line ->
            val lineFrom = Pos(line.para, line.start)
            val lineTo = Pos(line.para, line.end)
            if (to <= lineFrom || from > lineTo) return@mapIndexedNotNull null
            val left = xAt(line, if (from > lineFrom) from.byte else line.start)
            var right = xAt(line, if (to < lineTo) to.byte else line.end)
            // Show that the paragraph break itself is selected (a wrap is not a character).
            if (to > lineTo && list.lines.getOrNull(i + 1)?.para != line.para) right += 4_000
            if (right <= left) null else Box(left, line.y, right, line.y + line.height)
        }
    }

    /** Format bits shared by every character of [from, to), or of the character before a caret. */
    fun formatOf(from: Pos, to: Pos): Int = sharedFormat(from, to) ?: 0

    /** As [formatOf], but null if none of the lines held has such a character. */
    fun sharedFormat(from: Pos, to: Pos): Int? {
        var shared = 7
        var seen = false
        for (line in list.lines) {
            for (run in line.runs) {
                val runFrom = Pos(line.para, run.byteStart)
                val runTo = Pos(line.para, run.byteEnd)
                val hit = if (from < to) {
                    // An empty paragraph's run holds no character, so it has no say.
                    run.byteEnd > run.byteStart && runTo > from && runFrom < to
                } else {
                    line.para == from.para &&
                        (from.byte > run.byteStart && from.byte <= run.byteEnd || from.byte == 0 && run.byteStart == 0)
                }
                if (hit) {
                    shared = shared and run.format
                    seen = true
                }
            }
        }
        return if (seen) shared else null
    }
}
