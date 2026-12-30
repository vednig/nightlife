import NightlifeKit
import SwiftUI
import UIKit

struct MobileCanvasRepresentable: UIViewRepresentable {
    let editor: EditorController
    let mode: PageMode

    func makeUIView(context: Context) -> MobileCanvasScrollView { MobileCanvasScrollView(editor: editor, mode: mode) }
    func updateUIView(_ view: MobileCanvasScrollView, context: Context) { view.mode = mode }
}

/// DR-0006. Neither changes what is saved.
enum PageMode: String {
    /// Lines break to fit the screen. Says nothing about how the document's own pages look.
    case reflow = "Reflow"
    /// Lines break as on the document's own page.
    case page = "Page"
}

final class MobileCanvasScrollView: UIScrollView {
    let canvas: MobileCanvas

    var mode: PageMode {
        didSet {
            guard mode != oldValue else { return }
            isZoomed = false
            updateColors()
            settle()
        }
    }

    init(editor: EditorController, mode: PageMode) {
        canvas = MobileCanvas(editor: editor)
        self.mode = mode
        super.init(frame: .zero)
        alwaysBounceVertical = true
        keyboardDismissMode = .interactive
        addSubview(canvas)
        registerForTraitChanges([UITraitUserInterfaceStyle.self, UITraitAccessibilityContrast.self]) { (view: Self, _: UITraitCollection) in
            view.updateColors()
        }
        // The user's text size (Dynamic Type) sets the size of the document's text too. A new choice replaces a pinch.
        registerForTraitChanges([UITraitPreferredContentSizeCategory.self]) { (view: Self, _: UITraitCollection) in
            view.isZoomed = false
            view.settle()
        }
        updateColors()
        canvas.changed = { [weak self] in self?.setNeedsLayout() }
        addGestureRecognizer(UIPinchGestureRecognizer(target: self, action: #selector(pinch)))
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError("not used") }

    private func updateColors() {
        let theme = canvas.renderer.theme
        backgroundColor = UIColor(cgColor: mode == .reflow ? theme.sheet : theme.canvas)
        canvas.setNeedsDisplay()
    }

    private var laidOutSize = CGSize.zero
    /// The user chose a size, so rotation no longer changes it.
    private var isZoomed = false

    @objc private func pinch(_ gesture: UIPinchGestureRecognizer) {
        switch gesture.state {
        case .changed:
            zoom(by: gesture.scale, around: gesture.location(in: self))
            gesture.scale = 1
        case .ended, .cancelled: zoomEnded()
        default: break
        }
    }

    /// Resizes the text and keeps what is under the fingers there. Lines stay as they are until the zoom ends.
    func zoom(by factor: CGFloat, around fingers: CGPoint) {
        isZoomed = true
        let point = canvas.sheetPoint(fingers), spot = CGPoint(x: fingers.x - bounds.minX, y: fingers.y - bounds.minY)
        canvas.scale = min(max(canvas.scale * factor, canvas.smallestScale(width: bounds.width)), 5)
        resize()
        let target = canvas.onPage(CGRect(origin: point, size: .zero)).origin
        scroll(to: CGPoint(x: target.x - spot.x, y: target.y - spot.y))
    }

    func zoomEnded() { if mode == .reflow { settle() } }

    private func scroll(to origin: CGPoint) {
        let inset = adjustedContentInset
        contentOffset = CGPoint(x: min(max(origin.x, 0), contentSize.width - bounds.width),
                                y: max(min(origin.y, contentSize.height + inset.bottom - bounds.height), -inset.top))
        setNeedsLayout()
    }

    /// 1 at the system's usual text size, up to 2.8 at the largest accessibility size. Read here and not in the canvas,
    /// which may not have a new setting yet when this view lays the document out for it.
    private var userTextScale: CGFloat {
        UIFontMetrics(forTextStyle: .body).scaledValue(for: 17, compatibleWith: traitCollection) / 17
    }

    /// Lays the document out for this view, screen width and zoom. Only this changes the width the core lays
    /// out for, and it runs for a new view, rotation or resizing, another text size in the system's settings, and a
    /// finished zoom; typing never gets here.
    private func settle() {
        guard bounds.width > 0 else { return }
        let first = contentOffset.y > 0 ? canvas.text(at: bounds.origin) : nil
        canvas.arrange(mode, width: bounds.width, textScale: isZoomed ? nil : userTextScale)
        resize()
        // The same text stays at the top. In Page view, whole lines fit from the left edge of the text.
        let left = mode == .page && !isZoomed ? canvas.onPage(CGRect(x: canvas.columnStart, y: 0, width: 0, height: 0)).minX - canvas.gutter : contentOffset.x
        scroll(to: CGPoint(x: left, y: first.map { canvas.frame(of: $0.position).minY + $0.offset } ?? contentOffset.y))
    }

    private func resize() {
        let size = canvas.fit(width: bounds.width)
        if canvas.frame.size != size { canvas.frame = CGRect(origin: .zero, size: size) }
        if contentSize != size { contentSize = size }
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        resize()
        if laidOutSize.width != bounds.width { settle() }
        canvas.showSurface(bounds)
        // The page is one accessibility element, so its placeholders have to be listed beside it.
        let placeholders = canvas.placeholders
        accessibilityElements = placeholders.isEmpty ? nil : [canvas] + placeholders.map { label, frame in
            let element = UIAccessibilityElement(accessibilityContainer: self)
            element.accessibilityLabel = label
            element.accessibilityTraits = .image
            element.accessibilityFrameInContainerSpace = frame
            return element
        }
        if laidOutSize != bounds.size { // rotation, or the keyboard arriving
            laidOutSize = bounds.size
            canvas.revealCaret()
        }
    }
}

private final class Position: UITextPosition {
    let offset: Int
    init(_ offset: Int) { self.offset = offset }
    override func isEqual(_ other: Any?) -> Bool { (other as? Position)?.offset == offset }
    override var hash: Int { offset }
}

private final class Range: UITextRange {
    let range: NSRange
    init(_ range: NSRange) { self.range = range }
    override var start: UITextPosition { Position(range.location) }
    override var end: UITextPosition { Position(NSMaxRange(range)) }
    override var isEmpty: Bool { range.length == 0 }
    /// UIKit compares ranges with this, and without it sets the selection again to what it was.
    override func isEqual(_ other: Any?) -> Bool { (other as? Range)?.range == range }
    override var hash: Int { range.hashValue }
}

private final class SelectionRect: UITextSelectionRect {
    private let box: CGRect, first: Bool, last: Bool
    init(_ box: CGRect, first: Bool, last: Bool) { self.box = box; self.first = first; self.last = last }
    override var rect: CGRect { box }
    override var writingDirection: NSWritingDirection { .leftToRight }
    override var containsStart: Bool { first }
    override var containsEnd: Bool { last }
    override var isVertical: Bool { false }
}

/// Characters and words as the core divides them, for double-tap, Option-arrow, Option-delete and the
/// keyboard. Larger units, and anything during a composition, stay with the system.
private final class Tokenizer: UITextInputStringTokenizer {
    private let editor: EditorController

    init(canvas: MobileCanvas, editor: EditorController) {
        self.editor = editor
        super.init(textInput: canvas)
    }

    private func isOurs(_ granularity: UITextGranularity) -> Bool {
        (granularity == .word || granularity == .character) && editor.marked == nil
    }

    private func isForward(_ direction: UITextDirection) -> Bool {
        direction == .storage(.forward) || direction == .layout(.right) || direction == .layout(.down)
    }

    override func rangeEnclosingPosition(_ position: UITextPosition, with granularity: UITextGranularity, inDirection direction: UITextDirection) -> UITextRange? {
        guard isOurs(granularity) else { return super.rangeEnclosingPosition(position, with: granularity, inDirection: direction) }
        let p = editor.position(atInputOffset: (position as! Position).offset)
        if granularity == .word { return editor.word(at: p, forward: isForward(direction)).map { Range(editor.range(from: $0.start, to: $0.end)) } }
        let other = editor.destination(isForward(direction) ? .right : .left, from: p)
        return other == p ? nil : Range(editor.range(from: min(p, other), to: max(p, other)))
    }

    override func isPosition(_ position: UITextPosition, atBoundary granularity: UITextGranularity, inDirection direction: UITextDirection) -> Bool {
        guard isOurs(granularity) else { return super.isPosition(position, atBoundary: granularity, inDirection: direction) }
        let p = editor.position(atInputOffset: (position as! Position).offset)
        guard granularity == .word, let word = editor.word(at: p, forward: true) else { return true }
        return word.start == p
    }

    override func isPosition(_ position: UITextPosition, withinTextUnit granularity: UITextGranularity, inDirection direction: UITextDirection) -> Bool {
        guard isOurs(granularity) else { return super.isPosition(position, withinTextUnit: granularity, inDirection: direction) }
        return rangeEnclosingPosition(position, with: granularity, inDirection: direction) != nil
    }

    override func position(from position: UITextPosition, toBoundary granularity: UITextGranularity, inDirection direction: UITextDirection) -> UITextPosition? {
        guard isOurs(granularity) else { return super.position(from: position, toBoundary: granularity, inDirection: direction) }
        let p = editor.position(atInputOffset: (position as! Position).offset), forward = isForward(direction)
        let movement: EditorController.Movement = granularity == .word ? (forward ? .wordRight : .wordLeft) : (forward ? .right : .left)
        return Position(editor.inputOffset(of: editor.destination(movement, from: p)))
    }
}

/// Lets the system undo and redo in the core, which keeps the history: ⌘Z and ⇧⌘Z, which the system's Edit menu takes
/// before any button's shortcut, the three-finger gestures, and the buttons above the iPad's keyboard.
private final class CoreHistory: UndoManager {
    weak var editor: EditorController?
    override var canUndo: Bool { editor?.canUndo ?? false }
    override var canRedo: Bool { editor?.canRedo ?? false }
    override func undo() { editor?.undo() }
    override func redo() { editor?.redo() }
}

/// The page on iOS. Full UITextInput: the system supplies caret, handles, loupe, edit menu and
/// input methods through UITextInteraction. Offsets are UTF-16 in the text the input method sees.
final class MobileCanvas: UIView, UITextInput, UIGestureRecognizerDelegate, UIEditMenuInteractionDelegate {
    private let editor: EditorController
    private let surface = PageSurface()
    var changed: (() -> Void)?
    /// True while the keyboard itself is making the change, so it isn't told about it.
    private var fromKeyboard = false
    private var noticePending = false
    weak var inputDelegate: UITextInputDelegate?
    private let history = CoreHistory()
    override var undoManager: UndoManager? { history }
    lazy var tokenizer: UITextInputTokenizer = Tokenizer(canvas: self, editor: editor)
    var markedTextStyle: [NSAttributedString.Key: Any]?

    var autocorrectionType: UITextAutocorrectionType = .default
    var autocapitalizationType: UITextAutocapitalizationType = .sentences
    var keyboardType: UIKeyboardType = .default
    var smartQuotesType: UITextSmartQuotesType = .default

    init(editor: EditorController) {
        self.editor = editor
        super.init(frame: .zero)
        history.editor = editor
        surface.canvas = self
        let interaction = UITextInteraction(for: .editable)
        interaction.textInput = self
        addInteraction(interaction)
        let doubleTap = UITapGestureRecognizer(target: self, action: #selector(selectWord))
        doubleTap.numberOfTapsRequired = 2
        doubleTap.cancelsTouchesInView = false
        doubleTap.delegate = self
        addGestureRecognizer(doubleTap)
        let tap = UITapGestureRecognizer(target: self, action: #selector(tapped))
        tap.cancelsTouchesInView = false
        tap.delegate = self
        addGestureRecognizer(tap)
        caretTap = tap
        addInteraction(caretMenu)
        accessibilityLabel = "Document"
        accessibilityIdentifier = "document.canvas"
        editor.onTextWillChange = { [weak self] in self?.tellKeyboard { $0.textWillChange($1) } }
        editor.onSelectionWillChange = { [weak self] in self?.tellKeyboard { $0.selectionWillChange($1) } }
        editor.onTextDidChange = { [weak self] in
            self?.tellKeyboard { $0.textDidChange($1) }
            self?.changed?()
            self?.setNeedsDisplay()
        }
        // The system keeps the selection rectangles it was given, and those only reach a little off screen.
        editor.onWindowChange = { [weak self] in
            if editor.hasSelection { self?.updateSelectionDisplay() }
        }
        editor.onSelectionDidChange = { [weak self] in
            self?.tellKeyboard { $0.selectionDidChange($1) }
            self?.setNeedsDisplay()
            DispatchQueue.main.async { self?.revealCaret() }
        }
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError("not used") }

    /// The system selects a word on the second tap too, but the first tap has put the caret under the
    /// finger, so its caret-dragging gesture takes the same touch and collapses the selection when the
    /// finger lifts. It also takes a tap on a word's last half-letter to mean the space after it. This
    /// runs after the system's gestures and selects the word at the point.
    @objc private func selectWord(_ gesture: UITapGestureRecognizer) {
        let point = sheetPoint(gesture.location(in: self))
        DispatchQueue.main.async { [weak self] in self?.editor.selectWord(at: point) }
    }

    func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith other: UIGestureRecognizer) -> Bool { true }

    // MARK: The edit menu for a tap on the caret

    private weak var caretTap: UITapGestureRecognizer?
    private lazy var caretMenu = UIEditMenuInteraction(delegate: self)
    /// The caret when the finger came down, if a tap there should open the menu.
    private var touchedCaret: NSRange?
    private var menuIsOpen = false
    private var touches = 0

    func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldReceive touch: UITouch) -> Bool {
        if gestureRecognizer === caretTap {
            touches += 1
            let caret = editor.inputSelection
            touchedCaret = isFirstResponder && !menuIsOpen && editor.marked == nil && caret.length == 0 ? caret : nil
        }
        return true
    }

    /// A tap that leaves the caret where it was opens the edit menu. The system does that itself only for
    /// touches under about 0.07 s. A longer one near the caret goes to its caret-dragging gesture, which
    /// opens the menu in a UITextView but not in a custom text view. The system's menu, when it comes, is
    /// there 0.2 s after the finger lifts.
    @objc private func tapped(_ gesture: UITapGestureRecognizer) {
        guard let caret = touchedCaret else { return }
        let touch = touches
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) { [weak self] in
            guard let self, touch == self.touches, !self.menuIsOpen, self.isFirstResponder,
                  self.editor.marked == nil, self.editor.inputSelection == caret else { return }
            let box = self.caretRect(for: Position(caret.location))
            self.caretMenu.presentEditMenu(with: UIEditMenuConfiguration(identifier: nil, sourcePoint: CGPoint(x: box.midX, y: box.minY)))
        }
    }

    // The system's own menu.
    func willPresentEditMenu(animator: any UIEditMenuInteractionAnimating) { menuIsOpen = true }
    func willDismissEditMenu(animator: any UIEditMenuInteractionAnimating) { menuIsOpen = false }

    func editMenuInteraction(_ interaction: UIEditMenuInteraction, targetRectFor configuration: UIEditMenuConfiguration) -> CGRect {
        caretRect(for: Position(NSMaxRange(editor.inputSelection)))
    }
    func editMenuInteraction(_ interaction: UIEditMenuInteraction, willPresentMenuFor configuration: UIEditMenuConfiguration, animator: any UIEditMenuInteractionAnimating) { menuIsOpen = true }
    func editMenuInteraction(_ interaction: UIEditMenuInteraction, willDismissMenuFor configuration: UIEditMenuConfiguration, animator: any UIEditMenuInteractionAnimating) { menuIsOpen = false }

    private func updateSelectionDisplay() {
        for case let display as UITextSelectionDisplayInteraction in interactions { display.setNeedsSelectionUpdate() }
    }

    private func tellKeyboard(_ call: (UITextInputDelegate, UITextInput) -> Void) {
        if !fromKeyboard, let inputDelegate { call(inputDelegate, self) }
    }

    private func byKeyboard(_ change: () -> Void) {
        fromKeyboard = true
        change()
        fromKeyboard = false
        // The keyboard isn't told during its own edit, but its suggestions go stale unless it hears of
        // the new caret afterwards. Not during a composition, which such a notice would end.
        guard !noticePending else { return }
        noticePending = true
        DispatchQueue.main.async { [weak self] in
            guard let self else { return }
            self.noticePending = false
            guard self.editor.marked == nil else { return }
            self.tellKeyboard { $0.selectionWillChange($1) }
            self.tellKeyboard { $0.selectionDidChange($1) }
        }
    }

    // MARK: Layout and drawing

    var renderer: PageRenderer { PageRenderer(displayList: editor.displayList, theme: theme) }

    private var theme: PageTheme {
        .current(dark: traitCollection.userInterfaceStyle == .dark, highContrast: traitCollection.accessibilityContrast == .high)
    }

    /// Heights on the sheet, in milli-points.
    private func heights(_ rect: CGRect) -> Swift.Range<Int> {
        let from = max(0, sheetPoint(rect.origin).y), to = max(from, sheetPoint(CGPoint(x: 0, y: rect.maxY)).y)
        return Int(from * 1000)..<Int(to * 1000) + 1
    }

    /// Screen points per point of the page.
    var scale: CGFloat = 1 {
        didSet {
            guard scale != oldValue else { return }
            setNeedsDisplay()
            updateSelectionDisplay()
        }
    }
    private var mode = PageMode.page
    private(set) var gutter: CGFloat = 8

    /// Chooses the scale from the user's text size, unless a pinch has chosen it (`textScale` is nil), and tells the core where lines break.
    func arrange(_ mode: PageMode, width: CGFloat, textScale: CGFloat?) {
        self.mode = mode
        gutter = width < 500 ? 8 : 24
        let room = max(width - 2 * gutter, 1)
        switch mode {
        case .reflow:
            // As large as text is elsewhere on a phone, 12-point text taking 16 points, times the user's text size.
            if let textScale { scale = 4 / 3 * textScale }
            editor.setTextWidth(Int(room / scale * 1000))
        case .page:
            editor.setTextWidth(nil)
            // Full size, or larger for a user who wants larger text, but only as large as whole lines allow.
            if let textScale { scale = min(max(1, textScale), room * 1000 / CGFloat(max(editor.displayList.page.textWidth, 1))) }
        }
        updateSelectionDisplay()
        setNeedsDisplay()
    }

    /// In Page view the whole page fits.
    func smallestScale(width: CGFloat) -> CGFloat {
        mode == .reflow ? 0.75 : min(1, max(width - 2 * gutter, 1) / renderer.sheetSize.width)
    }

    func fit(width: CGFloat) -> CGSize {
        let sheet = renderer.sheetSize
        return CGSize(width: mode == .reflow ? width : max(width, sheet.width * scale + 2 * gutter), height: flow.height * scale + 2 * gutter)
    }

    /// Reflow shows the text without the pages' margins.
    private var flow: SheetFlow { SheetFlow(editor.displayList, continuous: mode == .reflow) }

    /// The left edge of the text on the sheet.
    var columnStart: CGFloat { CGFloat(editor.displayList.page.margin) / 1000 }

    /// The text at a point, and how far below the top of its line the point is.
    func text(at point: CGPoint) -> (position: TextPosition, offset: CGFloat) {
        let position = editor.position(at: sheetPoint(point))
        return (position, point.y - frame(of: position).minY)
    }

    func frame(of position: TextPosition) -> CGRect { onPage(editor.caretRect(position)) }

    /// From this view's coordinates to the sheet's, and back.
    func sheetPoint(_ point: CGPoint) -> CGPoint { CGPoint(x: (point.x - sheetOrigin.x) / scale, y: flow.sheet((point.y - sheetOrigin.y) / scale)) }
    func onPage(_ rect: CGRect) -> CGRect {
        CGRect(x: rect.minX * scale + sheetOrigin.x, y: flow.shown(rect.minY) * scale + sheetOrigin.y, width: rect.width * scale, height: rect.height * scale)
    }

    var placeholders: [(label: String, frame: CGRect)] {
        editor.displayList.placeholders.map { ($0.label, onPage(editor.displayList.rect(of: $0))) }
    }

    private var sheetOrigin: CGPoint {
        // In Reflow the page's side margins are off the screen.
        CGPoint(x: mode == .reflow ? gutter - columnStart * scale : ((bounds.width - renderer.sheetSize.width * scale) / 2).rounded(.down), y: gutter)
    }

    fileprivate func drawPage(_ rect: CGRect, in context: CGContext) {
        let part = editor.part(covering: heights(rect))
        let renderer = PageRenderer(displayList: part.displayList, theme: theme), origin = sheetOrigin
        let flow = SheetFlow(part.displayList, continuous: mode == .reflow)
        context.setFillColor(flow.continuous ? renderer.theme.sheet : renderer.theme.canvas)
        context.fill(rect)
        context.translateBy(x: origin.x, y: origin.y)
        context.scaleBy(x: scale, y: scale)
        if !flow.continuous { renderer.drawSheet(in: context, focused: isFirstResponder) }
        let left = (rect.minX - origin.x) / scale, top = (rect.minY - origin.y) / scale
        for piece in flow.pieces(top...top + rect.height / scale) {
            let shown = CGRect(x: left, y: piece.shown.lowerBound, width: rect.width / scale, height: piece.shown.upperBound - piece.shown.lowerBound)
            context.saveGState()
            context.clip(to: shown)
            context.translateBy(x: 0, y: -piece.offset)
            let dirty = shown.offsetBy(dx: 0, dy: piece.offset)
            renderer.drawPlaceholders(in: context, dirty: dirty)
            renderer.drawText(in: context, dirty: dirty)
            if let marked = editor.marked {
                renderer.drawMarked(renderer.layoutMarked(marked, at: editor.caretRect(editor.head)), in: context)
            }
            context.restoreGState()
        }
    }

    override func setNeedsDisplay() { surface.setNeedsDisplay() }

    /// `visible` is in this view's coordinates.
    func showSurface(_ visible: CGRect) {
        if surface.superview == nil { insertSubview(surface, at: 0) }
        editor.show(heights(visible))
        guard surface.frame != visible else { return }
        surface.frame = visible
        surface.setNeedsDisplay()
    }

    func revealCaret() {
        guard isFirstResponder, let scroll = superview as? UIScrollView else { return }
        scroll.scrollRectToVisible(caretRect(for: Position(NSMaxRange(editor.inputSelection))).insetBy(dx: -4, dy: -16), animated: false)
    }

    // MARK: Focus and editing actions

    override var canBecomeFirstResponder: Bool { true }

    override func becomeFirstResponder() -> Bool {
        defer { setNeedsDisplay() }
        return super.becomeFirstResponder()
    }

    override func resignFirstResponder() -> Bool {
        editor.commitMarked(retry: false)
        defer { setNeedsDisplay() }
        return super.resignFirstResponder()
    }

    override func canPerformAction(_ action: Selector, withSender sender: Any?) -> Bool {
        switch action {
        case #selector(cut(_:)), #selector(copy(_:)), #selector(toggleBoldface(_:)), #selector(toggleItalics(_:)), #selector(toggleUnderline(_:)):
            return editor.hasSelection
        case #selector(paste(_:)): return UIPasteboard.general.hasStrings
        case #selector(select(_:)), #selector(selectAll(_:)): return !editor.hasSelection && hasText
        default: return super.canPerformAction(action, withSender: sender)
        }
    }

    override func copy(_ sender: Any?) { UIPasteboard.general.string = editor.selectedText }
    override func cut(_ sender: Any?) { copy(sender); editor.deleteSelection() }
    override func paste(_ sender: Any?) { if let text = UIPasteboard.general.string { editor.insert(text) } }
    override func select(_ sender: Any?) { editor.selectWord(at: editor.head) }
    override func selectAll(_ sender: Any?) { editor.selectAll() }
    override func toggleBoldface(_ sender: Any?) { editor.toggle(.bold) }
    override func toggleItalics(_ sender: Any?) { editor.toggle(.italic) }
    override func toggleUnderline(_ sender: Any?) { editor.toggle(.underline) }

    // MARK: UIKeyInput

    var hasText: Bool { editor.inputLength > 0 }
    func insertText(_ text: String) { byKeyboard { editor.insert(text) } }
    func deleteBackward() {
        byKeyboard {
            if let caret = caretBeforeSelection, editor.marked == nil { editor.deleteSelection(madeFrom: caret) } else { editor.deleteBackward() }
        }
        caretBeforeSelection = nil
    }

    /// For Backspace the system selects what is before the caret and then deletes the selection, in one go. This is the
    /// caret until it is done, so that a refused deletion doesn't leave a selection the user never made.
    private var caretBeforeSelection: EditorController.Caret?

    // MARK: UITextInput

    func text(in range: UITextRange) -> String? {
        editor.inputText(in: (range as! Range).range)
    }

    func replace(_ range: UITextRange, withText text: String) {
        byKeyboard { editor.insert(text, replacingInputRange: (range as! Range).range) }
    }

    var selectedTextRange: UITextRange? {
        get { Range(editor.inputSelection) }
        set {
            guard let range = (newValue as? Range)?.range, range != editor.inputSelection else { return }
            caretBeforeSelection = editor.caret
            RunLoop.main.perform { [weak self] in MainActor.assumeIsolated { self?.caretBeforeSelection = nil } }
            byKeyboard { editor.select(inputRange: range) }
        }
    }

    var markedTextRange: UITextRange? { editor.markedRange.map(Range.init) }

    func setMarkedText(_ text: String?, selectedRange: NSRange) {
        byKeyboard { editor.setMarked(text ?? "", selection: selectedRange) }
    }

    func unmarkText() { byKeyboard { editor.commitMarked(retry: false) } }

    var beginningOfDocument: UITextPosition { Position(0) }
    var endOfDocument: UITextPosition { Position(editor.inputLength) }

    func textRange(from: UITextPosition, to: UITextPosition) -> UITextRange? {
        let a = (from as! Position).offset, b = (to as! Position).offset
        return Range(NSRange(location: min(a, b), length: abs(a - b)))
    }

    func position(from position: UITextPosition, offset: Int) -> UITextPosition? {
        let target = (position as! Position).offset + offset
        return (0...editor.inputLength).contains(target) ? Position(target) : nil
    }

    func position(from position: UITextPosition, in direction: UITextLayoutDirection, offset: Int) -> UITextPosition? {
        let movement: EditorController.Movement
        switch direction {
        case .left: movement = .left
        case .right: movement = .right
        case .up: movement = .up
        default: movement = .down
        }
        var target = editor.position(atInputOffset: (position as! Position).offset)
        for _ in 0..<max(0, offset) { target = editor.destination(movement, from: target) }
        return Position(editor.inputOffset(of: target))
    }

    func compare(_ a: UITextPosition, to b: UITextPosition) -> ComparisonResult {
        let a = (a as! Position).offset, b = (b as! Position).offset
        return a < b ? .orderedAscending : a > b ? .orderedDescending : .orderedSame
    }

    func offset(from: UITextPosition, to: UITextPosition) -> Int { (to as! Position).offset - (from as! Position).offset }

    func position(within range: UITextRange, farthestIn direction: UITextLayoutDirection) -> UITextPosition? {
        direction == .left || direction == .up ? range.start : range.end
    }

    func characterRange(byExtending position: UITextPosition, in direction: UITextLayoutDirection) -> UITextRange? {
        self.position(from: position, in: direction, offset: 1).flatMap { textRange(from: position, to: $0) }
    }

    func baseWritingDirection(for position: UITextPosition, in direction: UITextStorageDirection) -> NSWritingDirection { .leftToRight }
    func setBaseWritingDirection(_ direction: NSWritingDirection, for range: UITextRange) {}

    func caretRect(for position: UITextPosition) -> CGRect {
        var caret = scaledCaretRect(for: position)
        caret.size.width = 2 // at any text size
        return caret
    }

    private func scaledCaretRect(for position: UITextPosition) -> CGRect {
        let offset = (position as! Position).offset
        if let marked = editor.marked, let range = editor.markedRange, offset > range.location, offset <= NSMaxRange(range) {
            var at = marked
            at.selection = NSRange(location: offset - range.location, length: 0)
            let caret = editor.caretRect(editor.head)
            let x = renderer.layoutMarked(at, at: caret).selection.minX
            return onPage(CGRect(x: x, y: caret.minY, width: 2, height: caret.height))
        }
        return onPage(editor.caretRect(editor.position(atInputOffset: offset)))
    }

    private func pieces(_ range: UITextRange) -> [EditorController.SelectionPiece] {
        let range = (range as! Range).range
        return editor.pieces(from: editor.position(atInputOffset: range.location), to: editor.position(atInputOffset: NSMaxRange(range)))
    }

    func firstRect(for range: UITextRange) -> CGRect { pieces(range).first.map { onPage($0.rect) } ?? caretRect(for: range.start) }

    func selectionRects(for range: UITextRange) -> [UITextSelectionRect] {
        pieces(range).map { SelectionRect(onPage($0.rect), first: $0.hasStart, last: $0.hasEnd) }
    }

    func closestPosition(to point: CGPoint) -> UITextPosition? {
        Position(editor.inputOffset(of: editor.position(at: sheetPoint(point))))
    }

    func closestPosition(to point: CGPoint, within range: UITextRange) -> UITextPosition? {
        guard let p = closestPosition(to: point) as? Position else { return nil }
        let limits = (range as! Range).range
        return Position(min(max(p.offset, limits.location), NSMaxRange(limits)))
    }

    func characterRange(at point: CGPoint) -> UITextRange? {
        guard let p = closestPosition(to: point) as? Position, p.offset < editor.inputLength else { return nil }
        return Range(editor.characterRange(atInputOffset: p.offset))
    }

    // MARK: Accessibility

    override var isAccessibilityElement: Bool { get { true } set {} }
    override var accessibilityValue: String? { get { editor.inputText as String } set {} }
    override func accessibilityActivate() -> Bool { becomeFirstResponder() }
}

/// The visible part of the page. The canvas is as tall as the document, far beyond what one backing
/// store can hold, so only this screen-sized view draws, and it follows the scroll position.
private final class PageSurface: UIView {
    weak var canvas: MobileCanvas?

    override init(frame: CGRect) {
        super.init(frame: frame)
        isOpaque = true
        contentMode = .redraw
        isUserInteractionEnabled = false
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) { fatalError("not used") }

    override func draw(_ rect: CGRect) {
        guard let context = UIGraphicsGetCurrentContext(), let canvas else { return }
        context.translateBy(x: -frame.minX, y: -frame.minY)
        canvas.drawPage(rect.offsetBy(dx: frame.minX, dy: frame.minY), in: context)
    }
}
