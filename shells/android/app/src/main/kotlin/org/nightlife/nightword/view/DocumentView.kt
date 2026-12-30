package org.nightlife.nightword.view

import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.DashPathEffect
import android.graphics.Paint
import android.graphics.Rect
import android.graphics.RectF
import android.os.Bundle
import android.text.InputType
import android.text.TextPaint
import android.text.TextUtils
import android.util.Log
import android.util.TypedValue
import android.view.GestureDetector
import android.view.InputDevice
import android.view.KeyCharacterMap
import android.view.KeyEvent
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityManager
import android.view.accessibility.AccessibilityNodeInfo
import android.view.accessibility.AccessibilityNodeProvider
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputConnection
import android.view.inputmethod.InputMethodManager
import android.widget.OverScroller
import java.text.Normalizer
import org.nightlife.nightword.R
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.editor.ClipboardRefused
import org.nightlife.nightword.editor.logSummary
import org.nightlife.nightword.editor.DisplayList
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.Pos
import kotlin.math.abs

/**
 * The page canvas: draws the core's display list with Android text and 2D, and turns touch, mouse,
 * keyboard, IME and accessibility input into [EditorSession] calls. It holds no document state.
 */
class DocumentView(context: Context) : View(context), EditorSession.Listener {
    var onError: (Throwable) -> Unit = {}
    /** Pasting can outlive the view, so whoever owns the document does it. */
    var onPaste: () -> Unit = {}

    var session: EditorSession? = null
        set(value) {
            if (field === value) return
            field?.removeListener(this)
            field = value
            model.session = value
            value?.addListener(this)
            scrollPx = 0f
            viewport.goHome()
            lastText = value?.index?.text ?: ""
            updateMetrics()
            inputManager.restartInput(this)
            announceTextChange("")
            invalidate()
        }

    var colors = PageColors.LIGHT
        set(value) {
            if (field != value) {
                field = value
                invalidate()
            }
        }

    private val fonts = PageFonts(context.assets)
    private val fill = Paint(Paint.ANTI_ALIAS_FLAG)
    private val blockPaint = TextPaint(Paint.ANTI_ALIAS_FLAG)
    private val density = resources.displayMetrics.density
    private val inputManager = context.getSystemService(InputMethodManager::class.java)
    private val accessibility = context.getSystemService(AccessibilityManager::class.java)

    /** The view in use, zoom and horizontal position; vertical scrolling is kept here. */
    private val model = PageModel()
    private val viewport = model.viewport
    private var scrollPx = 0f
    private val topGap = 12f * density

    /** Pixels per milli-point, and the window x of the page's left edge. */
    private val scale: Float get() = viewport.scale
    private val originX: Float get() = viewport.originX

    val pageScale: Float get() = scale
    val pageLeft: Float get() = originX
    var onZoomChanged: () -> Unit = {}
    val reflowZoom: Float get() = viewport.reflowZoom
    val pageZoom: Float? get() = viewport.pageZoom

    fun restoreZoom(reflow: Float, page: Float?) {
        viewport.reflowZoom = reflow
        viewport.pageZoom = page
        updateMetrics()
    }

    /** Reflow view rather than Page view (DR-0006). */
    var reflow: Boolean
        get() = viewport.reflow
        set(value) {
            if (value == viewport.reflow) return
            val place = placeToKeep()
            viewport.reflow = value
            applyLayout(place)
        }

    private var scrollAxis = 0
    private var flingPans = false
    private var pinched = false
    private var pinchX = 0f
    private var pinchY = 0f

    private val scroller = OverScroller(context)
    private var caretVisible = true
    private var deadKey = 0
    private var lastText = ""
    private var dragAnchor: Pos? = null

    private val blink = object : Runnable {
        override fun run() {
            caretVisible = !caretVisible
            invalidate()
            postDelayed(this, 530)
        }
    }

    init {
        setViewportWindow()
        id = R.id.document_view
        isFocusable = true
        isFocusableInTouchMode = true
        importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_YES
        // The focus ring is drawn here (2dp, >= 3:1), so the platform highlight is not wanted.
        defaultFocusHighlightEnabled = false
    }

    fun restartInput() = inputManager.restartInput(this)

    /** Runs a bridge-touching action and reports failures instead of crashing. */
    fun guard(block: () -> Unit): Boolean = try {
        block()
        true
    } catch (e: NightlifeError) {
        Log.w(TAG, "Engine call failed: ${logSummary(e)}")
        onError(e)
        false
    } catch (e: ClipboardRefused) {
        Log.w(TAG, "Clipboard refused: ${logSummary(e)}")
        onError(e)
        false
    }

    // ---- layout and drawing ----

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        updateMetrics()
        // The keyboard opening or a rotation must not leave the caret outside the window.
        if (oldh != 0 && (w != oldw || h < oldh)) post { scrollToCaret() }
    }

    private fun setViewportWindow() {
        // 16 sp as the platform resolves it, so the system's text size setting is followed.
        val body = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 16f, resources.displayMetrics)
        // 100 % is 96 pixels to the inch of 160 dp, as desktop word processors count it.
        viewport.setWindow(width, 8 * density, 48 * density, body, 4f / 3f * density)
    }

    /** The window changed, or a new document arrived. */
    private fun updateMetrics() {
        if (session == null || width == 0) return
        val place = placeToKeep()
        setViewportWindow()
        applyLayout(place)
    }

    /** A position on screen and where it is, so a change of width or size can leave it there. */
    private class Place(val pos: Pos, val screenY: Float)

    /** The caret if it can be seen, else the first line showing; nothing at the top of the document. */
    private fun placeToKeep(): Place? {
        val s = session ?: return null
        if (height == 0 || scrollPx == 0f) return null
        val caret = if (s.geometry.covers(s.caret)) s.geometry.caret(s.caret) else null
        if (caret != null && py(caret.y) >= 0 && py(caret.y + caret.height) <= height) {
            return Place(s.caret, py(caret.y))
        }
        val line = s.geometry.list.lines.firstOrNull { py(it.y + it.height) > 0 } ?: return null
        return Place(Pos(line.para, line.start), py(line.y))
    }

    private fun applyLayout(place: Place?) {
        val s = session ?: return
        guard {
            if (model.applyLayout() && place != null) s.reveal(place.pos)
            if (place != null && s.geometry.covers(place.pos)) scrollPx += py(s.geometry.caret(place.pos).y) - place.screenY
        }
        clampScroll()
        invalidate()
    }

    // ---- zoom ----

    fun zoomIn() = zoomStep(ZOOM_STEP, width / 2f, height / 2f)

    fun zoomOut() = zoomStep(1 / ZOOM_STEP, width / 2f, height / 2f)

    /** Page view: the whole page across the window, margins included. */
    fun fitPage() = zoomStep(viewport.fitFactor, width / 2f, height / 2f)

    fun resetZoom() {
        val before = scale
        val docY = scrollPx + height / 2f - topGap
        viewport.resetZoom()
        scrollPx = docY * (scale / before) + topGap - height / 2f
        commitZoom()
    }

    /** One discrete zoom, from a command or a wheel notch. */
    private fun zoomStep(factor: Float, focusX: Float, focusY: Float) {
        if (zoomAround(factor, focusX, focusY)) commitZoom()
    }

    /** Changes the size things are drawn at. Lines are not re-wrapped until [commitZoom]. */
    private fun zoomAround(factor: Float, focusX: Float, focusY: Float): Boolean {
        val docY = scrollPx + focusY - topGap
        val ratio = viewport.zoomBy(factor, focusX)
        if (ratio == 1f) return false
        scrollPx = docY * ratio + topGap - focusY
        return true
    }

    /** The end of a zoom: Reflow view wraps to the new text size. */
    private fun commitZoom() {
        scroller.forceFinished(true)
        val place = placeToKeep()
        if (viewport.reflow) viewport.goHome()
        applyLayout(place)
        onZoomChanged()
    }

    private val contentHeight: Float
        get() {
            val list = session?.geometry?.list ?: return 0f
            val bottom = if (list.totalHeight > 0) {
                list.totalHeight
            } else {
                list.margin + maxOf(
                    list.lines.lastOrNull()?.let { it.y + it.height } ?: 0,
                    list.blocks.maxOfOrNull { it.y + it.height } ?: 0,
                )
            }
            return model.gaps.toView(maxOf(list.pageHeight * list.pages, bottom)) * scale + 2 * topGap
        }

    private fun clampScroll() {
        scrollPx = scrollPx.coerceIn(0f, maxOf(0f, contentHeight - height))
        syncViewport()
    }

    /** With range layout the session holds only the lines around what is visible. */
    private fun syncViewport() {
        val s = session ?: return
        if (height == 0) return
        val gaps = model.gaps
        val top = gaps.fromView(((scrollPx - topGap) / scale).toInt().coerceAtLeast(0))
        guard { if (s.setViewport(top, gaps.span((height / scale).toInt()))) invalidate() }
    }

    override fun onDraw(canvas: Canvas) {
        // Hosted in Compose, the canvas is not clipped to this view; without this the fill below
        // paints over the ribbon and banners above it.
        canvas.clipRect(0, 0, width, height)
        canvas.drawColor(colors.canvas)
        val s = session ?: return
        val list = s.geometry.list
        if (viewport.reflow) canvas.drawColor(colors.page) else drawPages(canvas, list)
        fill.style = Paint.Style.FILL

        fill.color = colors.selection
        for (box in s.geometry.selectionBoxes(s.start, s.end)) {
            canvas.drawRect(px(box.left), py(box.top), px(box.right), py(box.bottom), fill)
        }

        for (line in list.lines) {
            if (py(line.y + line.height) < 0 || py(line.y) > height) continue
            for (run in line.runs) {
                val paint = fonts.paintFor(run.format, run.size * scale)
                paint.color = colors.text
                // Tabs have no glyph to draw; their width is already in the following run positions.
                drawRunText(canvas, run.text, run.x, run.advances, line.baseline, paint)
                if (run.format and 4 != 0) {
                    fill.color = colors.text
                    val y = py(line.baseline) + run.size * scale * 0.10f
                    canvas.drawRect(px(run.x), y, px(run.x + run.width), y + maxOf(density, run.size * scale / 18f), fill)
                }
            }
        }

        list.blocks.forEach { drawBlock(canvas, list, it) }
        drawComposingUnderline(canvas, s)

        if (!s.hasSelection && caretVisible && hasFocus() && s.geometry.covers(s.caret)) {
            val caret = s.geometry.caret(s.caret)
            fill.color = colors.caret
            val x = px(caret.x)
            canvas.drawRect(x - density, py(caret.y), x + density, py(caret.y + caret.height), fill)
        }

        if (isFocused) {
            fill.style = Paint.Style.STROKE
            fill.strokeWidth = 2 * density
            fill.color = colors.focus
            canvas.drawRect(density, density, width - density, height - density, fill)
            fill.style = Paint.Style.FILL
        }
    }

    /** The sheet of paper and the boundaries between pages (Page view). */
    private fun drawPages(canvas: Canvas, list: DisplayList) {
        val top = topGap - scrollPx
        val right = originX + list.pageWidth * scale
        val bottom = top + contentHeight - 2 * topGap
        fill.style = Paint.Style.FILL
        fill.color = colors.page
        canvas.drawRect(originX, top, right, bottom, fill)
        fill.style = Paint.Style.STROKE
        fill.strokeWidth = density
        fill.color = colors.pageEdge
        canvas.drawRect(originX, top, right, bottom, fill)
        for (page in 1 until list.pages) {
            val y = py(page * list.pageHeight)
            canvas.drawLine(originX, y, right, y, fill)
        }
    }

    /**
     * Precomposed where Unicode has it, because the bundled font may lack a lone combining mark. Only
     * what is drawn changes: advances stay indexed by the characters of the original text.
     */
    private fun composed(text: String) =
        if (Normalizer.isNormalized(text, Normalizer.Form.NFC)) text else Normalizer.normalize(text, Normalizer.Form.NFC)

    private fun drawRunText(canvas: Canvas, text: String, x: Int, advances: IntArray, baseline: Int, paint: Paint) {
        if ('\t' !in text) {
            canvas.drawText(composed(text), px(x), py(baseline), paint)
            return
        }
        var at = x
        var i = 0
        var cp = 0
        while (i < text.length) {
            val tab = text.indexOf('\t', i).let { if (it < 0) text.length else it }
            if (tab > i) canvas.drawText(composed(text.substring(i, tab)), px(at), py(baseline), paint)
            while (i <= tab && i < text.length) {
                at += advances[cp++]
                i += Character.charCount(text.codePointAt(i))
            }
        }
    }

    /** A dashed, labelled box, so that content the core cannot lay out is never invisible. */
    private fun drawBlock(canvas: Canvas, list: DisplayList, block: DisplayList.Block) {
        val box = blockBox(list, block)
        blockPaint.color = colors.text
        blockPaint.style = Paint.Style.STROKE
        blockPaint.strokeWidth = density
        blockPaint.pathEffect = DashPathEffect(floatArrayOf(6 * density, 4 * density), 0f)
        canvas.drawRect(box, blockPaint)
        blockPaint.style = Paint.Style.FILL
        blockPaint.pathEffect = null
        blockPaint.textSize = 12 * resources.configuration.fontScale * density
        val label = TextUtils.ellipsize(block.label, blockPaint, box.width() - 16 * density, TextUtils.TruncateAt.END)
        val baseline = box.centerY() - (blockPaint.ascent() + blockPaint.descent()) / 2
        canvas.drawText(label, 0, label.length, box.left + 8 * density, baseline, blockPaint)
    }

    private fun blockBox(list: DisplayList, block: DisplayList.Block) = RectF(
        px(list.margin), py(block.y), px(list.pageWidth - list.marginRight), py(block.y + block.height),
    )

    private fun drawComposingUnderline(canvas: Canvas, s: EditorSession) {
        val (from, to) = s.composingRange ?: return
        fill.color = colors.caret
        for (box in s.geometry.selectionBoxes(s.index.toPos(from), s.index.toPos(to))) {
            canvas.drawRect(px(box.left), py(box.bottom) - 2 * density, px(box.right), py(box.bottom), fill)
        }
    }

    private fun px(milliPt: Int): Float = originX + milliPt * scale
    private fun py(milliPt: Int): Float = topGap - scrollPx + model.gaps.toView(milliPt) * scale

    private fun positionAt(x: Float, y: Float): Pos? {
        val s = session ?: return null
        val shown = ((y + scrollPx - topGap) / scale).toInt()
        return s.geometry.hitTest(((x - originX) / scale).toInt(), model.gaps.fromView(shown))
    }

    // ---- session changes ----

    override fun onEditorChanged(textChanged: Boolean) {
        val s = session ?: return
        val composing = s.composingRange
        inputManager.updateSelection(
            this, s.selectionStart, s.selectionEnd, composing?.first ?: -1, composing?.second ?: -1,
        )
        if (textChanged) {
            val old = lastText
            lastText = s.index.text
            announceTextChange(old)
        }
        announceSelection()
        scrollToCaret()
        restartBlink()
        invalidate()
    }

    fun scrollToCaret() {
        val s = session ?: return
        if (height == 0) return
        guard { s.reveal() }
        val caret = s.geometry.caret(s.caret)
        val top = topGap + model.gaps.toView(caret.y) * scale
        val bottom = top + caret.height * scale
        if (top - scrollPx < 0) scrollPx = top - topGap
        else if (bottom - scrollPx > height) scrollPx = bottom - height + topGap
        viewport.follow(caret.x)
        clampScroll()
        invalidate()
    }

    private fun restartBlink() {
        removeCallbacks(blink)
        caretVisible = true
        if (hasFocus() && isAttachedToWindow) postDelayed(blink, 530)
    }

    override fun onFocusChanged(gainFocus: Boolean, direction: Int, previouslyFocusedRect: Rect?) {
        super.onFocusChanged(gainFocus, direction, previouslyFocusedRect)
        if (!gainFocus) guard { session?.finishComposing() }
        restartBlink()
        invalidate()
    }

    override fun onDetachedFromWindow() {
        removeCallbacks(blink)
        super.onDetachedFromWindow()
    }

    fun showKeyboard() {
        requestFocus()
        inputManager.showSoftInput(this, 0)
    }

    fun hideKeyboard() {
        inputManager.hideSoftInputFromWindow(windowToken, 0)
    }

    // ---- touch and mouse ----

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent): Boolean {
            scroller.forceFinished(true)
            scrollAxis = 0
            pinched = false
            return true
        }

        override fun onSingleTapUp(e: MotionEvent): Boolean {
            val pos = positionAt(e.x, e.y) ?: return false
            guard { session?.select(pos) }
            showKeyboard()
            performClick()
            return true
        }

        override fun onDoubleTap(e: MotionEvent): Boolean {
            val pos = positionAt(e.x, e.y) ?: return false
            guard { session?.selectWordAt(pos) }
            return true
        }

        override fun onLongPress(e: MotionEvent) {
            val pos = positionAt(e.x, e.y) ?: return
            requestFocus()
            guard { session?.selectWordAt(pos) }
            dragAnchor = session?.start
            performHapticFeedback(android.view.HapticFeedbackConstants.LONG_PRESS)
        }

        override fun onScroll(e1: MotionEvent?, e2: MotionEvent, distanceX: Float, distanceY: Float): Boolean {
            if (pinch.isInProgress || e2.pointerCount > 1) return true
            // A mostly vertical drag must not drift sideways, and the other way round.
            if (scrollAxis == 0) {
                scrollAxis = when {
                    abs(distanceY) > 2 * abs(distanceX) -> AXIS_VERTICAL
                    abs(distanceX) > 2 * abs(distanceY) -> AXIS_HORIZONTAL
                    else -> AXIS_VERTICAL or AXIS_HORIZONTAL
                }
            }
            if (scrollAxis and AXIS_VERTICAL != 0) scrollPx += distanceY
            if (scrollAxis and AXIS_HORIZONTAL != 0) viewport.panBy(distanceX)
            clampScroll()
            invalidate()
            return true
        }

        override fun onFling(e1: MotionEvent?, e2: MotionEvent, velocityX: Float, velocityY: Float): Boolean {
            if (pinched) return true
            flingPans = scrollAxis and AXIS_HORIZONTAL != 0
            scroller.fling(
                viewport.panPosition, scrollPx.toInt(),
                if (flingPans) -velocityX.toInt() else 0,
                if (scrollAxis and AXIS_VERTICAL != 0) -velocityY.toInt() else 0,
                0, viewport.panRange, 0, maxOf(0, (contentHeight - height).toInt()),
            )
            postInvalidateOnAnimation()
            return true
        }
    })

    private val pinch = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScaleBegin(detector: ScaleGestureDetector): Boolean {
            pinched = true
            dragAnchor = null
            scroller.forceFinished(true)
            pinchX = detector.focusX
            pinchY = detector.focusY
            return true
        }

        override fun onScale(detector: ScaleGestureDetector): Boolean {
            // Two fingers that move together drag the page while they zoom it.
            viewport.panBy(pinchX - detector.focusX)
            scrollPx += pinchY - detector.focusY
            pinchX = detector.focusX
            pinchY = detector.focusY
            zoomAround(detector.scaleFactor, detector.focusX, detector.focusY)
            clampScroll()
            invalidate()
            return true
        }

        override fun onScaleEnd(detector: ScaleGestureDetector) = commitZoom()
    }).apply {
        // Double-tap-and-drag would fight double tap to select a word.
        isQuickScaleEnabled = false
    }

    override fun computeScroll() {
        if (scroller.computeScrollOffset()) {
            if (flingPans) viewport.panTo(scroller.currX.toFloat())
            scrollPx = scroller.currY.toFloat()
            syncViewport()
            postInvalidateOnAnimation()
        }
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (event.isFromSource(InputDevice.SOURCE_MOUSE)) return onMouse(event)
        pinch.onTouchEvent(event)
        if (event.actionMasked == MotionEvent.ACTION_POINTER_DOWN) dragAnchor = null
        val anchor = dragAnchor
        if (anchor != null) {
            when (event.actionMasked) {
                MotionEvent.ACTION_MOVE -> positionAt(event.x, event.y)?.let { guard { session?.select(anchor, it) } }
                MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> dragAnchor = null
            }
        }
        val handled = gestures.onTouchEvent(event)
        return handled || anchor != null
    }

    private fun onMouse(event: MotionEvent): Boolean {
        val pos = positionAt(event.x, event.y) ?: return false
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                requestFocus()
                val shift = event.metaState and KeyEvent.META_SHIFT_ON != 0
                val anchor = if (shift) session?.anchor ?: pos else pos
                dragAnchor = anchor
                guard { session?.select(anchor, pos) }
            }
            MotionEvent.ACTION_MOVE -> dragAnchor?.let { guard { session?.select(it, pos) } }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> dragAnchor = null
        }
        return true
    }

    override fun onGenericMotionEvent(event: MotionEvent): Boolean {
        if (event.actionMasked == MotionEvent.ACTION_SCROLL && event.isFromSource(InputDevice.SOURCE_CLASS_POINTER)) {
            val vertical = event.getAxisValue(MotionEvent.AXIS_VSCROLL)
            var horizontal = event.getAxisValue(MotionEvent.AXIS_HSCROLL)
            if (event.metaState and KeyEvent.META_CTRL_ON != 0) {
                if (vertical != 0f) zoomStep(if (vertical > 0) ZOOM_STEP else 1 / ZOOM_STEP, event.x, event.y)
                return true
            }
            if (event.metaState and KeyEvent.META_SHIFT_ON != 0 && horizontal == 0f) {
                horizontal = -vertical
            } else {
                scrollPx -= vertical * 48 * density
            }
            viewport.panBy(horizontal * 48 * density)
            clampScroll()
            invalidate()
            return true
        }
        return super.onGenericMotionEvent(event)
    }

    // ---- hardware keys (command shortcuts are dispatched by the activity from the registry) ----

    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        val s = session ?: return super.onKeyDown(keyCode, event)
        val shift = event.isShiftPressed
        val ctrl = event.isCtrlPressed
        val page = maxOf(1, (height / (17_000 * scale)).toInt() - 1)
        val handled: (() -> Unit)? = when (keyCode) {
            KeyEvent.KEYCODE_DPAD_LEFT -> ({ s.moveHorizontal(false, shift, ctrl) })
            KeyEvent.KEYCODE_DPAD_RIGHT -> ({ s.moveHorizontal(true, shift, ctrl) })
            KeyEvent.KEYCODE_DPAD_UP -> ({ s.moveVertical(-1, shift) })
            KeyEvent.KEYCODE_DPAD_DOWN -> ({ s.moveVertical(1, shift) })
            KeyEvent.KEYCODE_PAGE_UP -> ({ s.moveVertical(-page, shift) })
            KeyEvent.KEYCODE_PAGE_DOWN -> ({ s.moveVertical(page, shift) })
            KeyEvent.KEYCODE_MOVE_HOME -> ({ if (ctrl) s.moveDocumentEdge(false, shift) else s.moveLineEdge(false, shift) })
            KeyEvent.KEYCODE_MOVE_END -> ({ if (ctrl) s.moveDocumentEdge(true, shift) else s.moveLineEdge(true, shift) })
            KeyEvent.KEYCODE_DEL -> ({ s.backspace(word = ctrl) })
            KeyEvent.KEYCODE_FORWARD_DEL -> ({ s.deleteForward(word = ctrl) })
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> if (ctrl) null else ({ s.insert("\n") })
            else -> null
        }
        if (handled != null) {
            guard(handled)
            return true
        }
        // Tab and Escape are left to the system so keyboard users can move out of the page.
        if (keyCode == KeyEvent.KEYCODE_TAB || ctrl || event.isMetaPressed) return super.onKeyDown(keyCode, event)
        var code = event.unicodeChar
        if (code == 0) return super.onKeyDown(keyCode, event)
        if (code and KeyCharacterMap.COMBINING_ACCENT != 0) {
            deadKey = code and KeyCharacterMap.COMBINING_ACCENT_MASK
            return true
        }
        var prefix = ""
        if (deadKey != 0) {
            val combined = KeyCharacterMap.getDeadChar(deadKey, code)
            if (combined != 0) code = combined else prefix = String(Character.toChars(deadKey))
            deadKey = 0
        }
        guard { s.insert(prefix + String(Character.toChars(code))) }
        return true
    }

    // ---- IME ----

    override fun onCheckIsTextEditor(): Boolean = true

    override fun onCreateInputConnection(outAttrs: EditorInfo): InputConnection {
        outAttrs.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE or
            InputType.TYPE_TEXT_FLAG_CAP_SENTENCES or InputType.TYPE_TEXT_FLAG_AUTO_CORRECT
        outAttrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI or EditorInfo.IME_FLAG_NO_FULLSCREEN or
            EditorInfo.IME_ACTION_NONE or EditorInfo.IME_FLAG_NO_ENTER_ACTION
        session?.let {
            outAttrs.initialSelStart = it.selectionStart
            outAttrs.initialSelEnd = it.selectionEnd
            outAttrs.initialCapsMode = TextUtils.getCapsMode(it.index.text, it.selectionStart, outAttrs.inputType)
        }
        return NlInputConnection(this)
    }

    // ---- accessibility: placeholders are children of the text field ----

    private var focusedBlock = -1

    private val blockNodes = object : AccessibilityNodeProvider() {
        @Suppress("DEPRECATION") // obtain(View) has no replacement below API 30.
        override fun createAccessibilityNodeInfo(virtualViewId: Int): AccessibilityNodeInfo? {
            val view = this@DocumentView
            val list = session?.geometry?.list ?: return null
            if (virtualViewId == HOST_VIEW_ID) {
                val host = AccessibilityNodeInfo.obtain(view)
                view.onInitializeAccessibilityNodeInfo(host)
                list.blocks.forEach { host.addChild(view, it.y) }
                return host
            }
            val block = list.blocks.firstOrNull { it.y == virtualViewId } ?: return null
            val bounds = Rect().also { blockBox(list, block).roundOut(it) }
            val visible = bounds.bottom > 0 && bounds.top < height
            val onScreen = IntArray(2).also { getLocationOnScreen(it) }
            bounds.offset(onScreen[0], onScreen[1])
            return AccessibilityNodeInfo.obtain(view, virtualViewId).apply {
                setParent(view)
                packageName = context.packageName
                className = "android.view.View"
                contentDescription = block.label
                isEnabled = true
                isFocusable = true
                isVisibleToUser = visible
                setBoundsInScreen(bounds)
                isAccessibilityFocused = focusedBlock == virtualViewId
                addAction(
                    if (isAccessibilityFocused) AccessibilityNodeInfo.AccessibilityAction.ACTION_CLEAR_ACCESSIBILITY_FOCUS
                    else AccessibilityNodeInfo.AccessibilityAction.ACTION_ACCESSIBILITY_FOCUS,
                )
            }
        }

        override fun performAction(virtualViewId: Int, action: Int, arguments: Bundle?): Boolean {
            if (virtualViewId == HOST_VIEW_ID) return performAccessibilityAction(action, arguments)
            val event = when (action) {
                AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS -> {
                    focusedBlock = virtualViewId
                    AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED
                }
                AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS -> {
                    focusedBlock = -1
                    AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED
                }
                else -> return false
            }
            sendBlockEvent(virtualViewId, event)
            return true
        }
    }

    @Suppress("DEPRECATION") // obtain(int) has no replacement below API 30.
    private fun sendBlockEvent(id: Int, type: Int) {
        if (!accessibility.isEnabled) return
        val event = AccessibilityEvent.obtain(type)
        event.packageName = context.packageName
        event.setSource(this, id)
        parent?.requestSendAccessibilityEvent(this, event)
    }

    override fun getAccessibilityNodeProvider(): AccessibilityNodeProvider? =
        if (session?.geometry?.list?.blocks.isNullOrEmpty()) super.getAccessibilityNodeProvider() else blockNodes

    // ---- accessibility: exposed as a native multi-line text field ----

    override fun getAccessibilityClassName(): CharSequence = "android.widget.EditText"

    override fun onInitializeAccessibilityNodeInfo(info: AccessibilityNodeInfo) {
        super.onInitializeAccessibilityNodeInfo(info)
        val s = session ?: return
        info.text = s.index.text
        info.hintText = context.getString(R.string.document_body)
        info.isEditable = true
        info.isMultiLine = true
        info.inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_MULTI_LINE
        info.setTextSelection(s.selectionStart, s.selectionEnd)
        info.movementGranularities = AccessibilityNodeInfo.MOVEMENT_GRANULARITY_CHARACTER or
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_WORD or
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_LINE or
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_PARAGRAPH
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_SELECTION)
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_TEXT)
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_NEXT_AT_MOVEMENT_GRANULARITY)
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY)
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK)
        info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_PASTE)
        if (s.hasSelection) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_COPY)
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CUT)
        }
        for ((actionId, label) in CUSTOM_ACTIONS) {
            info.addAction(AccessibilityNodeInfo.AccessibilityAction(actionId, context.getString(label)))
        }
    }

    override fun performAccessibilityAction(action: Int, arguments: Bundle?): Boolean {
        val s = session ?: return super.performAccessibilityAction(action, arguments)
        return when (action) {
            AccessibilityNodeInfo.ACTION_SET_SELECTION -> guard {
                val from = arguments?.getInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_START_INT, -1) ?: -1
                val to = arguments?.getInt(AccessibilityNodeInfo.ACTION_ARGUMENT_SELECTION_END_INT, -1) ?: -1
                if (from >= 0 && to >= 0) s.selectFlat(from, to) else s.select(s.caret)
            }
            AccessibilityNodeInfo.ACTION_SET_TEXT -> guard {
                val text = arguments?.getCharSequence(AccessibilityNodeInfo.ACTION_ARGUMENT_SET_TEXT_CHARSEQUENCE)
                replaceChangedSpan(s, text?.toString() ?: "")
            }
            AccessibilityNodeInfo.ACTION_NEXT_AT_MOVEMENT_GRANULARITY -> traverse(s, arguments, forward = true)
            AccessibilityNodeInfo.ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY -> traverse(s, arguments, forward = false)
            AccessibilityNodeInfo.ACTION_CLICK -> {
                showKeyboard()
                true
            }
            AccessibilityNodeInfo.ACTION_COPY -> guard { PlainClipboard.copy(context, s) }
            AccessibilityNodeInfo.ACTION_CUT -> guard { PlainClipboard.cut(context, s) }
            AccessibilityNodeInfo.ACTION_PASTE -> guard { onPaste() }
            R.id.a11y_bold -> guard { s.toggle(1) }
            R.id.a11y_italic -> guard { s.toggle(2) }
            R.id.a11y_underline -> guard { s.toggle(4) }
            R.id.a11y_undo -> guard { s.undo() }
            R.id.a11y_redo -> guard { s.redo() }
            R.id.a11y_select_all -> guard { s.selectAll() }
            else -> super.performAccessibilityAction(action, arguments)
        }
    }

    /** ACTION_SET_TEXT gives the whole new text; only the differing span is edited, keeping other formatting. */
    private fun replaceChangedSpan(s: EditorSession, new: String) {
        val old = s.index.text
        var head = 0
        while (head < old.length && head < new.length && old[head] == new[head]) head++
        var tail = 0
        while (tail < old.length - head && tail < new.length - head &&
            old[old.length - 1 - tail] == new[new.length - 1 - tail]
        ) {
            tail++
        }
        if (head > 0 && head < old.length && Character.isLowSurrogate(old[head])) head--
        if (tail > 0 && Character.isLowSurrogate(old[old.length - tail])) tail--
        s.selectFlat(head, old.length - tail)
        s.insert(new.substring(head, new.length - tail))
    }

    private fun traverse(s: EditorSession, arguments: Bundle?, forward: Boolean): Boolean {
        val granularity = arguments?.getInt(AccessibilityNodeInfo.ACTION_ARGUMENT_MOVEMENT_GRANULARITY_INT) ?: return false
        val extend = arguments.getBoolean(AccessibilityNodeInfo.ACTION_ARGUMENT_EXTEND_SELECTION_BOOLEAN)
        if (granularity !in GRANULARITIES) return false
        val before = s.index.toFlat(s.caret)
        val moved = guard {
            when (granularity) {
                AccessibilityNodeInfo.MOVEMENT_GRANULARITY_CHARACTER -> s.moveHorizontal(forward, extend)
                AccessibilityNodeInfo.MOVEMENT_GRANULARITY_WORD -> s.moveHorizontal(forward, extend, word = true)
                AccessibilityNodeInfo.MOVEMENT_GRANULARITY_LINE -> s.moveVertical(if (forward) 1 else -1, extend)
                else -> {
                    val para = (s.caret.para + if (forward) 1 else -1).coerceIn(0, s.index.paragraphs.lastIndex)
                    val target = Pos(para, 0)
                    s.select(if (extend) s.anchor else target, target)
                }
            }
        }
        val after = s.index.toFlat(s.caret)
        if (!moved || after == before) return false
        sendTraversed(minOf(before, after), maxOf(before, after), granularity, forward)
        return true
    }

    private fun sendTraversed(from: Int, to: Int, granularity: Int, forward: Boolean) = send(
        AccessibilityEvent.TYPE_VIEW_TEXT_TRAVERSED_AT_MOVEMENT_GRANULARITY,
    ) {
        it.fromIndex = from
        it.toIndex = to
        it.movementGranularity = granularity
        it.action = if (forward) AccessibilityNodeInfo.ACTION_NEXT_AT_MOVEMENT_GRANULARITY
        else AccessibilityNodeInfo.ACTION_PREVIOUS_AT_MOVEMENT_GRANULARITY
        it.text.add(session?.index?.text ?: "")
    }

    private fun announceTextChange(old: String) = send(AccessibilityEvent.TYPE_VIEW_TEXT_CHANGED) {
        val new = session?.index?.text ?: ""
        var head = 0
        while (head < old.length && head < new.length && old[head] == new[head]) head++
        var tail = 0
        while (tail < old.length - head && tail < new.length - head &&
            old[old.length - 1 - tail] == new[new.length - 1 - tail]
        ) {
            tail++
        }
        it.fromIndex = head
        it.removedCount = old.length - head - tail
        it.addedCount = new.length - head - tail
        it.beforeText = old
        it.text.add(new)
    }

    private fun announceSelection() = send(AccessibilityEvent.TYPE_VIEW_TEXT_SELECTION_CHANGED) {
        val s = session ?: return@send
        it.fromIndex = s.selectionStart
        it.toIndex = s.selectionEnd
        it.itemCount = s.index.text.length
        it.text.add(s.index.text)
    }

    @Suppress("DEPRECATION")
    private inline fun send(type: Int, fillIn: (AccessibilityEvent) -> Unit) {
        if (accessibility?.isEnabled != true || parent == null) return
        val event = AccessibilityEvent.obtain(type)
        onInitializeAccessibilityEvent(event)
        fillIn(event)
        parent.requestSendAccessibilityEvent(this, event)
    }

    private companion object {
        const val TAG = "NightWord"
        val GRANULARITIES = listOf(
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_CHARACTER,
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_WORD,
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_LINE,
            AccessibilityNodeInfo.MOVEMENT_GRANULARITY_PARAGRAPH,
        )
        /** One typographic point drawn as 4/3 dp, the usual 100% document zoom. */
        const val ZOOM_STEP = 1.25f
        const val AXIS_VERTICAL = 1
        const val AXIS_HORIZONTAL = 2

        val CUSTOM_ACTIONS = listOf(
            R.id.a11y_bold to R.string.action_bold,
            R.id.a11y_italic to R.string.action_italic,
            R.id.a11y_underline to R.string.action_underline,
            R.id.a11y_undo to R.string.action_undo,
            R.id.a11y_redo to R.string.action_redo,
            R.id.a11y_select_all to R.string.action_select_all,
        )
    }
}
