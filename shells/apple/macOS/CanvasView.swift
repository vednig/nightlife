import AppKit
import Combine
import NightlifeKit
import SwiftUI

struct CanvasRepresentable: NSViewRepresentable {
    let editor: EditorController

    func makeNSView(context: Context) -> NSScrollView {
        let scroll = NSScrollView()
        scroll.hasVerticalScroller = true
        scroll.hasHorizontalScroller = true
        scroll.autohidesScrollers = true
        scroll.allowsMagnification = true
        scroll.minMagnification = 0.25
        scroll.maxMagnification = 4
        scroll.documentView = CanvasView(editor: editor)
        return scroll
    }

    func updateNSView(_ view: NSScrollView, context: Context) {}
}

/// The page. Draws the engine's display list, feeds input to the engine as transactions, and
/// speaks NSTextInputClient and NSAccessibility.
final class CanvasView: NSView, NSTextInputClient, NSUserInterfaceValidations {
    private let editor: EditorController
    private let caretView = NSTextInsertionIndicator(frame: .zero)
    private var subscriptions: Set<AnyCancellable> = []
    private var dragAnchor: TextPosition?
    private static let gutter: CGFloat = 24
    /// Tests substitute a private pasteboard so they never touch the user's.
    var pasteboard = NSPasteboard.general
    var highContrastForTesting: Bool? { didSet { needsDisplay = true } }

    init(editor: EditorController) {
        self.editor = editor
        super.init(frame: NSRect(x: 0, y: 0, width: 660, height: 840))
        clipsToBounds = true
        addSubview(caretView)
        setAccessibilityIdentifier("document.canvas")
        editor.onTextDidChange = { [weak self] in self?.textChanged() }
        editor.onSelectionDidChange = { [weak self] in self?.selectionChanged() }
        observeContrast()
    }

    private func observeContrast() {
        NSWorkspace.shared.notificationCenter
            .publisher(for: NSWorkspace.accessibilityDisplayOptionsDidChangeNotification)
            .sink { [weak self] _ in self?.needsDisplay = true }
            .store(in: &subscriptions)
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError("not used") }

    // MARK: Layout

    override var isFlipped: Bool { true }

    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        guard let window, let clip = enclosingScrollView?.contentView else { return }
        clip.postsFrameChangedNotifications = true
        NotificationCenter.default.publisher(for: NSView.frameDidChangeNotification, object: clip)
            .sink { [weak self] _ in self?.relayout() }
            .store(in: &subscriptions)
        NotificationCenter.default.publisher(for: NSScrollView.didEndLiveMagnifyNotification, object: enclosingScrollView)
            .sink { [weak self] _ in self?.isZoomed = true; self?.relayout() }
            .store(in: &subscriptions)
        for name in [NSWindow.didBecomeKeyNotification, NSWindow.didResignKeyNotification] {
            NotificationCenter.default.publisher(for: name, object: window)
                .sink { [weak self] _ in self?.focusChanged() }
                .store(in: &subscriptions)
        }
        relayout()
        DispatchQueue.main.async { [weak self] in
            guard let self, let window = self.window else { return }
            window.makeFirstResponder(self)
        }
    }

    /// The user chose a size, so resizing the window no longer changes it.
    private var isZoomed = false

    /// Lines always break as on the document's own page. In a window narrower than that, the page is
    /// shown smaller.
    private func relayout() {
        guard let scroll = enclosingScrollView else { return }
        let width = scroll.contentView.frame.width
        if !isZoomed, width > 0 {
            let fit = min(1, width / (renderer.sheetSize.width + 2 * Self.gutter)), visible = scroll.contentView.bounds
            // Around the top edge, so the same line stays first.
            if abs(scroll.magnification - fit) > 0.001 { scroll.setMagnification(fit, centeredAt: NSPoint(x: visible.midX, y: visible.minY)) }
        }
        resize()
        placeCaret()
        needsDisplay = true
    }

    private var renderer: PageRenderer { PageRenderer(displayList: editor.displayList, theme: theme) }

    private var theme: PageTheme {
        .current(dark: effectiveAppearance.bestMatch(from: [.aqua, .darkAqua]) == .darkAqua,
                 highContrast: highContrastForTesting ?? NSWorkspace.shared.accessibilityDisplayShouldIncreaseContrast)
    }

    private var sheetOrigin: CGPoint {
        CGPoint(x: max(Self.gutter, ((bounds.width - renderer.sheetSize.width) / 2).rounded(.down)), y: Self.gutter)
    }

    private func resize() {
        let sheet = renderer.sheetSize, clip = enclosingScrollView?.contentView.bounds.size ?? .zero
        setFrameSize(NSSize(width: max(clip.width, sheet.width + 2 * Self.gutter), height: max(clip.height, sheet.height + 2 * Self.gutter)))
    }

    // MARK: Drawing

    /// AppKit draws ahead of scrolling by any amount it likes, which would lay out far more than the screen.
    override func prepareContent(in rect: NSRect) { super.prepareContent(in: visibleRect) }

    /// Heights on the sheet, in milli-points.
    private func heights(_ rect: CGRect) -> Range<Int> {
        let from = max(0, rect.minY - sheetOrigin.y), to = max(from, rect.maxY - sheetOrigin.y)
        return Int(from * 1000)..<Int(to * 1000) + 1
    }

    override func draw(_ dirtyRect: NSRect) {
        guard let context = NSGraphicsContext.current?.cgContext else { return }
        editor.show(heights(visibleRect))
        let part = editor.part(covering: heights(dirtyRect))
        let renderer = PageRenderer(displayList: part.displayList, theme: theme), origin = sheetOrigin
        context.setFillColor(renderer.theme.canvas)
        context.fill(dirtyRect)
        context.saveGState()
        context.translateBy(x: origin.x, y: origin.y)
        renderer.drawSheet(in: context, focused: isFocused)
        renderer.drawSelection(editor.selectionRects(in: part), in: context)
        let dirty = dirtyRect.offsetBy(dx: -origin.x, dy: -origin.y)
        renderer.drawPlaceholders(in: context, dirty: dirty)
        renderer.drawText(in: context, dirty: dirty)
        if let marked = editor.marked {
            renderer.drawMarked(renderer.layoutMarked(marked, at: editor.caretRect(editor.head)), in: context)
        }
        context.restoreGState()
    }

    override func viewDidChangeEffectiveAppearance() {
        super.viewDidChangeEffectiveAppearance()
        placeCaret()
        needsDisplay = true
    }

    /// Caret in view coordinates, inside the composition when there is one.
    private var caretRect: CGRect {
        var rect = editor.caretRect(editor.head)
        if let marked = editor.marked {
            let selection = renderer.layoutMarked(marked, at: rect).selection
            rect = CGRect(x: selection.maxX, y: rect.minY, width: rect.width, height: rect.height)
        }
        return rect.offsetBy(dx: sheetOrigin.x, dy: sheetOrigin.y)
    }

    private func placeCaret() {
        caretView.frame = caretRect
        caretView.color = NSColor(cgColor: renderer.theme.accent) ?? .controlAccentColor
        caretView.displayMode = isFocused && !editor.hasSelection ? .automatic : .hidden
    }

    private func textChanged() {
        resize()
        placeCaret()
        needsDisplay = true
        NSAccessibility.post(element: self, notification: .valueChanged)
    }

    private func selectionChanged() {
        placeCaret()
        needsDisplay = true
        scrollToVisible(caretRect.insetBy(dx: -8, dy: -12))
        inputContext?.invalidateCharacterCoordinates()
        NSAccessibility.post(element: self, notification: .selectedTextChanged)
    }

    // MARK: Focus

    override var acceptsFirstResponder: Bool { true }
    private var isFocused: Bool { window?.firstResponder === self && window?.isKeyWindow == true }

    override func becomeFirstResponder() -> Bool {
        DispatchQueue.main.async { [weak self] in self?.focusChanged() }
        return super.becomeFirstResponder()
    }

    override func resignFirstResponder() -> Bool {
        editor.commitMarked(retry: false)
        inputContext?.discardMarkedText()
        DispatchQueue.main.async { [weak self] in self?.focusChanged() }
        return super.resignFirstResponder()
    }

    private func focusChanged() {
        placeCaret()
        needsDisplay = true
    }

    // MARK: Mouse

    override func resetCursorRects() {
        addCursorRect(CGRect(origin: sheetOrigin, size: renderer.sheetSize), cursor: .iBeam)
    }

    private func sheetPoint(for event: NSEvent) -> CGPoint {
        let point = convert(event.locationInWindow, from: nil)
        return CGPoint(x: point.x - sheetOrigin.x, y: point.y - sheetOrigin.y)
    }

    private func textPosition(for event: NSEvent) -> TextPosition { editor.position(at: sheetPoint(for: event)) }

    override func mouseDown(with event: NSEvent) {
        window?.makeFirstResponder(self)
        if inputContext?.handleEvent(event) == true { return }
        let position = textPosition(for: event)
        inputContext?.discardMarkedText()
        switch event.clickCount {
        case 1: editor.select(anchor: event.modifierFlags.contains(.shift) ? editor.anchor : position, head: position)
        case 2: editor.selectWord(at: sheetPoint(for: event))
        default: editor.selectParagraph(at: position)
        }
        dragAnchor = editor.anchor
    }

    override func mouseDragged(with event: NSEvent) {
        guard let dragAnchor else { return }
        editor.select(anchor: dragAnchor, head: textPosition(for: event))
        autoscroll(with: event)
    }

    override func mouseUp(with event: NSEvent) { dragAnchor = nil }

    // MARK: Keyboard and commands

    override func keyDown(with event: NSEvent) {
        NSCursor.setHiddenUntilMouseMoves(true)
        if inputContext?.handleEvent(event) != true { super.keyDown(with: event) }
    }

    override func doCommand(by selector: Selector) {
        switch selector {
        case #selector(moveLeft(_:)), #selector(moveBackward(_:)): editor.move(.left)
        case #selector(moveRight(_:)), #selector(moveForward(_:)): editor.move(.right)
        case #selector(moveUp(_:)): editor.move(.up)
        case #selector(moveDown(_:)): editor.move(.down)
        case #selector(moveLeftAndModifySelection(_:)), #selector(moveBackwardAndModifySelection(_:)): editor.move(.left, extend: true)
        case #selector(moveRightAndModifySelection(_:)), #selector(moveForwardAndModifySelection(_:)): editor.move(.right, extend: true)
        case #selector(moveUpAndModifySelection(_:)): editor.move(.up, extend: true)
        case #selector(moveDownAndModifySelection(_:)): editor.move(.down, extend: true)
        case #selector(moveWordLeft(_:)), #selector(moveWordBackward(_:)): editor.move(.wordLeft)
        case #selector(moveWordRight(_:)), #selector(moveWordForward(_:)): editor.move(.wordRight)
        case #selector(moveWordLeftAndModifySelection(_:)), #selector(moveWordBackwardAndModifySelection(_:)): editor.move(.wordLeft, extend: true)
        case #selector(moveWordRightAndModifySelection(_:)), #selector(moveWordForwardAndModifySelection(_:)): editor.move(.wordRight, extend: true)
        case #selector(moveToBeginningOfLine(_:)), #selector(moveToLeftEndOfLine(_:)): editor.move(.lineStart)
        case #selector(moveToEndOfLine(_:)), #selector(moveToRightEndOfLine(_:)): editor.move(.lineEnd)
        case #selector(moveToBeginningOfLineAndModifySelection(_:)), #selector(moveToLeftEndOfLineAndModifySelection(_:)): editor.move(.lineStart, extend: true)
        case #selector(moveToEndOfLineAndModifySelection(_:)), #selector(moveToRightEndOfLineAndModifySelection(_:)): editor.move(.lineEnd, extend: true)
        case #selector(moveToBeginningOfDocument(_:)): editor.move(.documentStart)
        case #selector(moveToEndOfDocument(_:)): editor.move(.documentEnd)
        case #selector(moveToBeginningOfDocumentAndModifySelection(_:)): editor.move(.documentStart, extend: true)
        case #selector(moveToEndOfDocumentAndModifySelection(_:)): editor.move(.documentEnd, extend: true)
        case #selector(deleteBackward(_:)): editor.deleteBackward()
        case #selector(deleteForward(_:)): editor.deleteForward()
        case #selector(deleteWordBackward(_:)): editor.delete(.wordLeft)
        case #selector(deleteWordForward(_:)): editor.delete(.wordRight)
        case #selector(deleteToBeginningOfLine(_:)): editor.delete(.lineStart)
        case #selector(deleteToEndOfLine(_:)): editor.delete(.lineEnd)
        case #selector(insertNewline(_:)): editor.insert("\n")
        case #selector(insertLineBreak(_:)): editor.insert("\u{0B}") // the core's soft line break
        case #selector(insertTab(_:)): editor.insert("\t")
        case #selector(insertBacktab(_:)): window?.selectPreviousKeyView(nil)
        case #selector(scrollPageUp(_:)): enclosingScrollView?.pageUp(nil)
        case #selector(scrollPageDown(_:)): enclosingScrollView?.pageDown(nil)
        case #selector(scrollToBeginningOfDocument(_:)): scroll(.zero)
        case #selector(scrollToEndOfDocument(_:)): scroll(NSPoint(x: 0, y: bounds.maxY))
        case #selector(cancelOperation(_:)): break
        default: super.doCommand(by: selector)
        }
    }

    override func selectAll(_ sender: Any?) { editor.selectAll() }

    @objc func copy(_ sender: Any?) {
        guard editor.hasSelection else { return }
        pasteboard.clearContents()
        pasteboard.setString(editor.selectedText, forType: .string)
    }

    @objc func cut(_ sender: Any?) {
        guard editor.hasSelection else { return }
        copy(sender)
        editor.deleteSelection()
    }

    @objc func paste(_ sender: Any?) {
        if let text = pasteboard.string(forType: .string) { editor.insert(text) }
    }

    @objc func delete(_ sender: Any?) { editor.deleteSelection() }

    func validateUserInterfaceItem(_ item: NSValidatedUserInterfaceItem) -> Bool {
        switch item.action {
        case #selector(copy(_:)), #selector(cut(_:)), #selector(delete(_:)): return editor.hasSelection
        case #selector(paste(_:)): return pasteboard.string(forType: .string) != nil
        default: return true
        }
    }

    // MARK: NSTextInputClient

    private static func plain(_ string: Any) -> String { (string as? NSAttributedString)?.string ?? string as? String ?? "" }

    func insertText(_ string: Any, replacementRange: NSRange) {
        let text = Self.plain(string)
        if replacementRange.location != NSNotFound, editor.marked == nil {
            editor.insert(text, replacingInputRange: replacementRange)
        } else { editor.insert(text) }
    }

    func setMarkedText(_ string: Any, selectedRange: NSRange, replacementRange: NSRange) {
        if replacementRange.location != NSNotFound, editor.marked == nil { editor.select(inputRange: replacementRange) }
        editor.setMarked(Self.plain(string), selection: selectedRange)
    }

    func unmarkText() { editor.commitMarked(retry: false) }
    func selectedRange() -> NSRange { editor.inputSelection }
    func markedRange() -> NSRange { editor.markedRange ?? NSRange(location: NSNotFound, length: 0) }
    func hasMarkedText() -> Bool { editor.marked != nil }
    func validAttributesForMarkedText() -> [NSAttributedString.Key] { [] }

    func attributedSubstring(forProposedRange range: NSRange, actualRange: NSRangePointer?) -> NSAttributedString? {
        let clipped = NSIntersectionRange(range, NSRange(location: 0, length: editor.inputLength))
        guard clipped.length > 0 || range.length == 0 else { return nil }
        actualRange?.pointee = clipped
        return NSAttributedString(string: editor.inputText(in: clipped))
    }

    func characterIndex(for point: NSPoint) -> Int {
        guard let window else { return NSNotFound }
        let local = convert(window.convertPoint(fromScreen: point), from: nil)
        return editor.inputOffset(of: editor.position(at: CGPoint(x: local.x - sheetOrigin.x, y: local.y - sheetOrigin.y)))
    }

    func firstRect(forCharacterRange range: NSRange, actualRange: NSRangePointer?) -> NSRect {
        actualRange?.pointee = range
        return screenRect(for: range)
    }

    private func screenRect(for range: NSRange) -> NSRect {
        let start = editor.position(atInputOffset: range.location), end = editor.position(atInputOffset: NSMaxRange(range))
        let local: CGRect
        if editor.marked != nil, let marked = editor.markedRange, NSIntersectionRange(marked, range).length > 0 || range.location == NSMaxRange(marked) {
            local = caretRect
        } else {
            local = (editor.pieces(from: start, to: end).first?.rect ?? editor.caretRect(start)).offsetBy(dx: sheetOrigin.x, dy: sheetOrigin.y)
        }
        return window?.convertToScreen(convert(local, to: nil)) ?? .zero
    }

    // MARK: NSAccessibility

    override func isAccessibilityElement() -> Bool { true }
    override func accessibilityRole() -> NSAccessibility.Role? { .textArea }
    override func accessibilityLabel() -> String? { "Document" }
    override func accessibilityValue() -> Any? { editor.inputText as String }
    override func accessibilityChildren() -> [Any]? {
        editor.displayList.placeholders.map { block in
            let frame = editor.displayList.rect(of: block).offsetBy(dx: sheetOrigin.x, dy: sheetOrigin.y)
            return NSAccessibilityElement.element(withRole: .image, frame: window?.convertToScreen(convert(frame, to: nil)) ?? .zero,
                                                  label: block.label, parent: self)
        }
    }
    override func accessibilityNumberOfCharacters() -> Int { editor.inputLength }
    override func isAccessibilityFocused() -> Bool { isFocused }
    override func setAccessibilityFocused(_ focused: Bool) { if focused { window?.makeFirstResponder(self) } }
    override func accessibilitySelectedText() -> String? { editor.selectedText }
    override func setAccessibilitySelectedText(_ text: String?) { editor.insert(text ?? "") }
    override func accessibilitySelectedTextRange() -> NSRange { editor.inputSelection }
    override func setAccessibilitySelectedTextRange(_ range: NSRange) { editor.select(inputRange: range) }
    override func accessibilityInsertionPointLineNumber() -> Int { editor.lineIndex(of: editor.head) }
    override func accessibilityVisibleCharacterRange() -> NSRange {
        let visible = visibleRect.offsetBy(dx: -sheetOrigin.x, dy: -sheetOrigin.y)
        let start = editor.inputOffset(of: editor.position(at: CGPoint(x: 0, y: max(0, visible.minY))))
        let end = editor.inputOffset(of: editor.position(at: CGPoint(x: .init(1e6), y: visible.maxY)))
        return NSRange(location: start, length: max(0, end - start))
    }
    override func accessibilityLine(for index: Int) -> Int { editor.lineIndex(of: editor.position(atInputOffset: index)) }
    override func accessibilityRange(forLine line: Int) -> NSRange { editor.inputRange(ofLine: line) ?? NSRange(location: NSNotFound, length: 0) }
    override func accessibilityRange(for index: Int) -> NSRange { editor.characterRange(atInputOffset: index) }
    override func accessibilityRange(for point: NSPoint) -> NSRange { NSRange(location: characterIndex(for: point), length: 0) }
    override func accessibilityString(for range: NSRange) -> String? {
        editor.inputText(in: range)
    }
    override func accessibilityAttributedString(for range: NSRange) -> NSAttributedString? {
        accessibilityString(for: range).map(NSAttributedString.init(string:))
    }
    override func accessibilityFrame(for range: NSRange) -> NSRect { screenRect(for: range) }
}
