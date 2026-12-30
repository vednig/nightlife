package org.nightlife.nightword.editor

import org.nightlife.nightword.bridge.Boundary
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError

/**
 * View state for one open document: selection, pending typing format, IME composition, and a cache
 * of what the core last reported. Every change to the document is a bridge transaction.
 */
class EditorSession(private val core: NightlifeCore, val doc: Long) {
    fun interface Listener {
        fun onEditorChanged(textChanged: Boolean)
    }

    private val listeners = ArrayList<Listener>()

    var index = TextIndex(emptyList())
        private set
    /** Goes up each time the document is read again after a change. */
    var revision = 0L
        private set
    var geometry = Geometry(DisplayList.EMPTY)
        private set
    var anchor = Pos.START
        private set
    var caret = Pos.START
        private set

    // What is on screen, and what was fetched around it, in milli-points.
    /** The page width asked of the core: 0 for the document's own, else what [reflow] worked out. */
    private var layoutWidth = DOCUMENT_WIDTH
    private var reflowColumn = 0
    private var viewHeight = 800_000
    private var windowFrom = 0L
    private var windowTo = 1_600_000L
    private var pendingMask = 0
    private var pendingValues = 0
    private var goalX: Int? = null
    private var composition: Composition? = null
    private var batch = 0
    private var batchedChange = false
    private var batchedText = false

    /** [from]..[to] is the range the composition replaces in the document as it was before it began. */
    private class Composition(val from: Pos, val to: Pos) {
        var end = to
        var applied = false
    }

    init {
        reload()
    }

    val start: Pos get() = minOf(anchor, caret)
    val end: Pos get() = maxOf(anchor, caret)
    val hasSelection: Boolean get() = anchor != caret
    val selectionStart: Int get() = index.toFlat(start)
    val selectionEnd: Int get() = index.toFlat(end)

    /** Flat offsets of the composing region, or null. */
    val composingRange: Pair<Int, Int>?
        get() = composition?.let { index.toFlat(it.from) to index.toFlat(it.end) }

    /** Format bits to show as "on" for the current selection or caret. */
    val format: Int
        get() {
            val f = geometry.formatOf(start, end)
            return (f and pendingMask.inv()) or pendingValues
        }

    fun addListener(listener: Listener) {
        listeners += listener
    }

    fun removeListener(listener: Listener) {
        listeners -= listener
    }

    fun beginBatch() {
        batch++
    }

    fun endBatch() {
        if (batch > 0 && --batch == 0 && batchedChange) {
            val text = batchedText
            batchedChange = false
            batchedText = false
            changed(text)
        }
    }

    // ---- layout width ----

    /**
     * Lays the lines out to a text column [textWidth] wide (Reflow view). The core takes a page width
     * and gives the page side margins of at most an eighth of it, fewer if the document's are
     * smaller, so the width is corrected by the margins that come back. True if the width changed.
     */
    fun reflow(textWidth: Int): Boolean {
        if (textWidth == reflowColumn) return false
        reflowColumn = textWidth
        layoutAt((textWidth * 4L / 3).toInt())
        for (attempt in 1..2) {
            val list = geometry.list
            val margins = list.margin + list.marginRight
            if (kotlin.math.abs(list.pageWidth - margins - textWidth) <= 1_000) break
            layoutAt(textWidth + margins)
        }
        return true
    }

    /** Back to the document's own page (Page view). True if the width changed. */
    fun showPage(): Boolean {
        if (layoutWidth == DOCUMENT_WIDTH) return false
        reflowColumn = 0
        layoutAt(DOCUMENT_WIDTH)
        return true
    }

    private fun layoutAt(width: Int) {
        layoutWidth = width
        goalX = null
        relayout()
    }

    // ---- the layout window ----

    /** Tells the session what is on screen. True if other lines were fetched for it. */
    fun setViewport(top: Int, height: Int): Boolean {
        if (height <= 0) return false
        val resized = height != viewHeight
        viewHeight = height
        if (!resized && top >= windowFrom && top.toLong() + height <= windowTo) return false
        openWindow(top - height / 2L)
        return true
    }

    /** Makes sure the lines at and around [pos] are fetched. */
    fun reveal(pos: Pos = caret) {
        if (shows(pos)) return
        // The core can say which lines are at a height, not where a position is, so bisect. A window of
        // two pages at least cannot fall wholly into a gap before the end of the document.
        var low = 0
        var high = geometry.list.totalHeight
        val span = maxOf(2L * viewHeight, 2L * geometry.list.pageHeight)
        while (!geometry.covers(pos) && low < high) {
            val middle = low + (high - low) / 2
            openWindow(middle.toLong(), span)
            val first = geometry.list.lines.firstOrNull()
            val last = geometry.list.lines.lastOrNull()
            when {
                first == null || last == null -> high = middle
                pos < Pos(first.para, first.start) -> high = minOf(middle, first.y)
                pos > Pos(last.para, last.end) -> low = last.y + last.height
                else -> break
            }
        }
        if (geometry.covers(pos)) openWindow(geometry.caret(pos).y - viewHeight.toLong())
    }

    /** Covered, with a line on either side unless the document ends there. */
    private fun shows(pos: Pos): Boolean {
        if (!geometry.covers(pos)) return false
        val line = geometry.lineOf(pos)
        return (line > 0 || windowFrom == 0L) &&
            (line < geometry.list.lines.lastIndex || windowTo >= geometry.list.totalHeight)
    }

    private fun openWindow(from: Long, span: Long = 2L * viewHeight) {
        windowFrom = from.coerceAtLeast(0)
        windowTo = windowFrom + span
        relayout()
    }

    /** [format] sees only the lines held; a toggle has to judge the whole selection. */
    private fun formatOfSelection(): Int {
        reveal(caret)
        if (!hasSelection) return format
        reveal(start)
        var from = geometry.caret(start).y.toLong()
        reveal(end)
        val bottom = geometry.caret(end).let { it.y + it.height }.toLong()
        // A couple of pages at a time: one range over a long selection would be the whole layout.
        val step = 2L * geometry.list.pageHeight
        var shared: Int? = null
        while (from < bottom && shared != 0) {
            val json = core.layoutRange(doc, layoutWidth, from, minOf(from + step, bottom))
            val here = Geometry(DisplayList.parse(json)).sharedFormat(start, end)
            if (here != null) shared = (shared ?: here) and here
            from += step
        }
        return ((shared ?: 0) and pendingMask.inv()) or pendingValues
    }

    fun select(anchor: Pos, caret: Pos = anchor) {
        finishComposing()
        val newAnchor = index.clamp(anchor)
        val newCaret = index.clamp(caret)
        // Input methods set the selection to where it already is. That must not drop a pending format.
        moveTo(newAnchor, newCaret, keepPending = newAnchor == this.anchor && newCaret == this.caret)
        changed(false)
    }

    fun selectFlat(from: Int, to: Int) = select(index.toPos(from), index.toPos(to))

    fun selectAll() = select(Pos.START, index.end)

    fun selectWordAt(pos: Pos) {
        val at = index.clamp(pos)
        val to = if (at.byte < index.byteLength(at.para)) nextStop(at, Boundary.WORD) else at
        select(if (to.byte > 0) previousStop(to, Boundary.WORD) else to, to)
    }

    // ---- boundaries ----
    // The core says where graphemes and words end (UAX #29); the shell only decides to cross into the
    // neighbouring paragraph.

    /** Moving by word goes to the end of a word going forward and to its start going back. */
    private fun forwardUnit(word: Boolean) = if (word) Boundary.WORD_END else Boundary.GRAPHEME

    private fun backwardUnit(word: Boolean) = if (word) Boundary.WORD_START else Boundary.GRAPHEME

    private fun nextStop(pos: Pos, kind: Boundary): Pos = when {
        pos.byte < index.byteLength(pos.para) ->
            Pos(pos.para, core.boundary(doc, pos.para, pos.byte, kind, forward = true))
        pos.para < index.paragraphs.lastIndex -> Pos(pos.para + 1, 0)
        else -> pos
    }

    private fun previousStop(pos: Pos, kind: Boundary): Pos = when {
        pos.byte > 0 -> Pos(pos.para, core.boundary(doc, pos.para, pos.byte, kind, forward = false))
        pos.para > 0 -> Pos(pos.para - 1, index.byteLength(pos.para - 1))
        else -> pos
    }

    // ---- caret movement ----

    fun moveHorizontal(forward: Boolean, extend: Boolean, word: Boolean = false) {
        val target = when {
            !extend && hasSelection -> if (forward) end else start
            else -> if (forward) nextStop(caret, forwardUnit(word)) else previousStop(caret, backwardUnit(word))
        }
        select(if (extend) anchor else target, target)
    }

    fun moveVertical(lines: Int, extend: Boolean) {
        reveal(caret)
        val x = goalX ?: geometry.caret(caret).x
        val step = if (lines > 0) 1 else -1
        var target = caret
        repeat(kotlin.math.abs(lines)) {
            reveal(target)
            target = geometry.vertical(target, step, x) ?: if (step > 0) index.end else Pos.START
        }
        select(if (extend) anchor else target, target)
        goalX = x
    }

    fun moveLineEdge(toEnd: Boolean, extend: Boolean) {
        reveal(caret)
        val target = if (toEnd) geometry.lineEnd(caret) else geometry.lineStart(caret)
        select(if (extend) anchor else target, target)
    }

    fun moveDocumentEdge(toEnd: Boolean, extend: Boolean) {
        val target = if (toEnd) index.end else Pos.START
        select(if (extend) anchor else target, target)
    }

    // ---- editing ----

    /** Replaces the selection with [text]; '\n' splits paragraphs. */
    fun insert(text: String) {
        finishComposing()
        if (text.isEmpty() && !hasSelection) return
        val from = start
        val to = end
        val after = replace(from, to, text)
        moveTo(after, after, keepPending = true)
        changed(true)
    }

    fun backspace(word: Boolean = false) {
        finishComposing()
        if (hasSelection) return insert("")
        delete(previousStop(caret, backwardUnit(word)), caret)
    }

    fun deleteForward(word: Boolean = false) {
        finishComposing()
        if (hasSelection) return insert("")
        delete(caret, nextStop(caret, forwardUnit(word)))
    }

    /** IME delete: [before]/[after] are UTF-16 units around the selection, which is kept. */
    fun deleteAround(before: Int, after: Int) {
        finishComposing()
        val selFrom = selectionStart
        val selTo = selectionEnd
        val from = index.toPos(selFrom - before.coerceAtLeast(0))
        val to = index.toPos((selTo.toLong() + after.coerceAtLeast(0)).coerceAtMost(index.text.length.toLong()).toInt())
        val head = start
        val tail = end
        if (from == head && to == tail) return
        val beforeBytes = index.byteDistance(from, head)
        val selectionBytes = index.byteDistance(head, tail)
        val afterBytes = index.byteDistance(tail, to)
        core.transaction(doc) {
            if (selectionBytes == 0) {
                // Both sides of the caret are one range, and a range is one call (docs/BRIDGE.md).
                delete(from.para, from.byte, beforeBytes + afterBytes)
            } else {
                if (afterBytes > 0) delete(tail.para, tail.byte, afterBytes)
                if (beforeBytes > 0) delete(from.para, from.byte, beforeBytes)
            }
        }
        mutated()
        val newStart = from
        val newEnd = advance(from, selectionBytes)
        moveTo(newStart, newEnd)
        changed(true)
    }

    fun toggle(bit: Int) {
        finishComposing()
        val value = if (formatOfSelection() and bit != 0) 0 else bit
        if (!hasSelection) {
            pendingMask = pendingMask or bit
            pendingValues = (pendingValues and bit.inv()) or value
            changed(false)
            return
        }
        val from = start
        val to = end
        core.transaction(doc) { formatRange(from, to, bit, value) }
        mutated()
        changed(false)
    }

    fun undo(): Boolean = history { core.undo(doc) }

    fun redo(): Boolean = history { core.redo(doc) }

    // ---- IME composition ----
    // The composing text lives in the document so that it is laid out by the core. Each update
    // undoes the previous step and applies a new one, so a composed word is one undo step.

    fun setComposing(text: String) {
        val previous = composition
        val c = previous ?: Composition(start, end)
        val wasApplied = c.applied
        val previousEnd = c.end
        val previousAnchor = anchor
        val previousCaret = caret
        if (wasApplied) {
            core.undo(doc)
            c.applied = false
            c.end = c.to
            mutated()
        }
        composition = c
        if (text.isEmpty() && c.from == c.to) {
            c.end = c.from
            moveTo(c.from, c.from, keepPending = true)
        } else {
            val after = try {
                replace(c.from, c.to, text)
            } catch (e: NightlifeError.Unsupported) {
                // Refused, and nothing changed: put back the step undone above.
                if (wasApplied) {
                    core.redo(doc)
                    c.applied = true
                    c.end = previousEnd
                    mutated()
                    anchor = previousAnchor
                    caret = previousCaret
                    composition = previous
                } else {
                    // A region over text that could not be replaced: left marked, the next typing would
                    // try to replace it again.
                    composition = null
                    changed(false)
                }
                throw e
            }
            c.applied = true
            c.end = after
            moveTo(after, after, keepPending = true)
        }
        changed(true)
    }

    fun setComposingRegion(from: Int, to: Int) {
        finishComposing()
        val a = index.toPos(minOf(from, to))
        val b = index.toPos(maxOf(from, to))
        if (a != b) composition = Composition(a, b)
        changed(false)
    }

    fun finishComposing() {
        if (composition == null) return
        composition = null
        changed(false)
    }

    /** IME commit: replaces the composing text if there is one, else the selection. */
    fun commit(text: String) {
        if (composition != null) {
            setComposing(text)
            finishComposing()
        } else {
            insert(text)
        }
    }

    // ---- internals ----

    private fun replace(from: Pos, to: Pos, text: String): Pos {
        val clean = text.replace("\r\n", "\n").replace('\r', '\n')
        val removed = index.byteDistance(from, to)
        val after = advanceOver(from, clean)
        core.transaction(doc) {
            if (removed > 0) delete(from.para, from.byte, removed)
            if (clean.isNotEmpty()) {
                insert(from.para, from.byte, clean)
                if (pendingMask != 0) formatInserted(from, clean)
            }
        }
        mutated()
        return after
    }

    private fun advanceOver(from: Pos, text: String): Pos {
        val parts = text.split('\n')
        return if (parts.size == 1) {
            Pos(from.para, from.byte + utf8Length(text))
        } else {
            Pos(from.para + parts.size - 1, utf8Length(parts.last()))
        }
    }

    private fun NightlifeCore.Transaction.formatInserted(from: Pos, text: String) {
        text.split('\n').forEachIndexed { i, part ->
            val length = utf8Length(part)
            if (length > 0) setFormat(from.para + i, if (i == 0) from.byte else 0, length, pendingMask, pendingValues)
        }
    }

    private fun NightlifeCore.Transaction.formatRange(from: Pos, to: Pos, mask: Int, values: Int) {
        for (para in from.para..to.para) {
            val a = if (para == from.para) from.byte else 0
            val b = if (para == to.para) to.byte else index.byteLength(para)
            if (b > a) setFormat(para, a, b - a, mask, values)
        }
    }

    private fun delete(from: Pos, to: Pos) {
        if (from >= to) return
        val length = index.byteDistance(from, to)
        core.transaction(doc) { delete(from.para, from.byte, length) }
        mutated()
        moveTo(from, from)
        changed(true)
    }

    /** Position [bytes] after [from] in the reloaded text, counting paragraph breaks as one. */
    private fun advance(from: Pos, bytes: Int): Pos {
        var para = from.para
        var at = from.byte
        var left = bytes
        while (para < index.paragraphs.lastIndex && at + left > index.byteLength(para)) {
            left -= index.byteLength(para) - at + 1
            para++
            at = 0
        }
        return index.clamp(Pos(para, at + left))
    }

    private fun history(step: () -> Boolean): Boolean {
        finishComposing()
        val old = index.text
        if (!step()) return false
        mutated()
        val new = index.text
        if (old == new) {
            moveTo(index.clamp(anchor), index.clamp(caret))
        } else {
            // The core does not report where it changed; put the caret after the differing span.
            var head = 0
            while (head < old.length && head < new.length && old[head] == new[head]) head++
            var tail = 0
            while (tail < old.length - head && tail < new.length - head &&
                old[old.length - 1 - tail] == new[new.length - 1 - tail]
            ) {
                tail++
            }
            val at = index.toPos(new.length - tail)
            moveTo(at, at)
        }
        changed(old != new)
        return true
    }

    private fun moveTo(newAnchor: Pos, newCaret: Pos, keepPending: Boolean = false) {
        anchor = newAnchor
        caret = newCaret
        goalX = null
        if (!keepPending) {
            pendingMask = 0
            pendingValues = 0
        }
    }

    private fun mutated() = reload()

    private fun reload() {
        index = TextIndex(core.paragraphs(doc))
        revision++
        relayout()
        anchor = index.clamp(anchor)
        caret = index.clamp(caret)
    }

    private fun relayout() {
        geometry = Geometry(DisplayList.parse(core.layoutRange(doc, layoutWidth, windowFrom, windowTo)))
    }

    private fun changed(textChanged: Boolean) {
        if (batch > 0) {
            batchedChange = true
            batchedText = batchedText || textChanged
            return
        }
        reveal(caret)
        listeners.toList().forEach { it.onEditorChanged(textChanged) }
    }

    private companion object {
        /** The document's own page width. */
        const val DOCUMENT_WIDTH = 0
    }
}
