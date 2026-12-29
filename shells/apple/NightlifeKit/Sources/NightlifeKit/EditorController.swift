import Combine
import Foundation

/// A caret position in the bridge's own coordinates.
public struct TextPosition: Hashable, Comparable, Sendable {
    public var para: Int
    public var byte: Int
    public init(para: Int, byte: Int) { self.para = para; self.byte = byte }
    public static func < (a: Self, b: Self) -> Bool { (a.para, a.byte) < (b.para, b.byte) }
}

/// Interaction state for one open document: selection, IME composition, and read caches of what the
/// core returned (display list, paragraph text). It holds no document model. Every edit is a bridge
/// transaction followed by re-reading the core.
@MainActor
public final class EditorController: ObservableObject {
    public enum Movement { case left, right, up, down, wordLeft, wordRight, lineStart, lineEnd, documentStart, documentEnd }
    public enum ChangeKind { case edit, undo, redo }

    // Published values drive the SwiftUI chrome. The canvas is told about everything else through the
    // callbacks below, so typing does not re-evaluate the ribbon and layout can run during a view update.
    public let document: Document
    public private(set) var displayList: DisplayList
    public private(set) var anchor = TextPosition(para: 0, byte: 0)
    public private(set) var head = TextPosition(para: 0, byte: 0)
    @Published public private(set) var format: TextFormat = []
    @Published public private(set) var canUndo = false
    @Published public private(set) var canRedo = false
    public private(set) var marked: Marked?
    @Published public private(set) var report: FidelityReport

    /// Told about each document change, so the platform document can track its dirty state.
    public var onChange: ((ChangeKind) -> Void)?
    public var onError: ((Error) -> Void)?
    /// Called after a redraw is needed; the views set these.
    public var onTextWillChange: (() -> Void)?
    public var onTextDidChange: (() -> Void)?
    public var onSelectionWillChange: (() -> Void)?
    public var onSelectionDidChange: (() -> Void)?

    public struct Marked: Equatable {
        public var text: String
        /// Selection inside the composition, UTF-16.
        public var selection: NSRange
    }

    private var width: Int
    private var goalX: Int?
    /// Format chosen with a collapsed caret, applied to the next typed text.
    private var pendingFormat: TextFormat?
    private var paragraphs: [String] = []
    private var starts: [Int] = []
    private var plain: NSString = ""

    public init(document: Document, widthMilliPoints: Int = 612_000) throws {
        self.document = document
        width = widthMilliPoints
        displayList = try document.layout(widthMilliPoints: widthMilliPoints)
        report = try document.fidelityReport()
        try reloadText()
        format = formatAtSelection()
    }

    // MARK: Reading the core

    private func reloadText() throws {
        paragraphs = try (0..<document.paragraphCount()).map { try document.paragraphText($0) }
        if paragraphs.isEmpty { paragraphs = [""] }
        starts.removeAll(keepingCapacity: true)
        var offset = 0
        for text in paragraphs {
            starts.append(offset)
            offset += text.utf16.count + 1
        }
        plain = paragraphs.joined(separator: "\n") as NSString
    }

    public func setLayoutWidth(_ milliPoints: Int) {
        guard milliPoints != width, milliPoints > 0 else { return }
        do {
            displayList = try document.layout(widthMilliPoints: milliPoints)
            width = milliPoints
        } catch { onError?(error) }
    }

    private func refresh() throws {
        displayList = try document.layout(widthMilliPoints: width)
        try reloadText()
        let latest = try document.fidelityReport()
        if latest != report { report = latest }
    }

    // MARK: Selection

    public var selectionStart: TextPosition { min(anchor, head) }
    public var selectionEnd: TextPosition { max(anchor, head) }
    public var hasSelection: Bool { anchor != head }
    public var documentEnd: TextPosition { TextPosition(para: paragraphs.count - 1, byte: paragraphs[paragraphs.count - 1].utf8.count) }

    public func select(anchor newAnchor: TextPosition, head newHead: TextPosition) {
        commitMarked()
        place(anchor: clamp(newAnchor), head: clamp(newHead))
        goalX = nil
    }

    public func selectAll() { select(anchor: TextPosition(para: 0, byte: 0), head: documentEnd) }

    private func place(anchor newAnchor: TextPosition, head newHead: TextPosition) {
        guard newAnchor != anchor || newHead != head else { return }
        onSelectionWillChange?()
        anchor = newAnchor
        head = newHead
        pendingFormat = nil
        updateFormat()
        onSelectionDidChange?()
    }

    private func clamp(_ p: TextPosition) -> TextPosition {
        guard p.para < paragraphs.count else { return documentEnd }
        guard p.para >= 0 else { return TextPosition(para: 0, byte: 0) }
        let text = paragraphs[p.para]
        guard p.byte > 0 else { return TextPosition(para: p.para, byte: 0) }
        guard p.byte < text.utf8.count else { return TextPosition(para: p.para, byte: text.utf8.count) }
        // Round down to a scalar boundary: the bridge rejects anything else.
        var index = text.utf8.index(text.utf8.startIndex, offsetBy: p.byte)
        while index.samePosition(in: text.unicodeScalars) == nil { index = text.utf8.index(before: index) }
        return TextPosition(para: p.para, byte: text.utf8.distance(from: text.utf8.startIndex, to: index))
    }

    private func updateFormat() {
        let latest = formatAtSelection()
        if latest != format { format = latest }
    }

    private func formatAtSelection() -> TextFormat {
        let start = selectionStart, end = selectionEnd
        if start == end {
            // Typing continues the run that ends at the caret, or the one that starts the paragraph.
            let runs = lines(of: start.para).flatMap(\.runs)
            return (runs.last { $0.byteStart < start.byte && start.byte <= $0.byteEnd } ?? runs.first)?.format ?? []
        }
        var common: TextFormat = [.bold, .italic, .underline]
        var any = false
        for line in lineRange(from: start.para, through: end.para) {
            for run in line.runs where !run.text.isEmpty {
                let runStart = TextPosition(para: line.para, byte: run.byteStart)
                let runEnd = TextPosition(para: line.para, byte: run.byteEnd)
                guard runStart < end, runEnd > start else { continue }
                common.formIntersection(run.format)
                any = true
            }
        }
        return any ? common : []
    }

    // MARK: Geometry (display list only)

    private func firstLineIndex(of para: Int) -> Int {
        var low = 0, high = displayList.lines.count
        while low < high {
            let mid = (low + high) / 2
            if displayList.lines[mid].para < para { low = mid + 1 } else { high = mid }
        }
        return low
    }

    private func lineRange(from first: Int, through last: Int) -> ArraySlice<DisplayList.Line> {
        displayList.lines[firstLineIndex(of: first)..<firstLineIndex(of: last + 1)]
    }

    private func lines(of para: Int) -> ArraySlice<DisplayList.Line> { lineRange(from: para, through: para) }

    /// Index in the display list of the line that shows `p`. At a soft wrap the later line wins.
    public func lineIndex(of p: TextPosition) -> Int {
        let range = lines(of: p.para)
        return range.lastIndex { $0.byteStart <= p.byte } ?? min(range.startIndex, max(0, displayList.lines.count - 1))
    }

    private func stops(_ line: DisplayList.Line) -> [(byte: Int, x: Int)] {
        line.runs.isEmpty ? [(0, displayList.page.margin)] : line.runs.flatMap(\.caretStops)
    }

    private func x(of p: TextPosition, in line: DisplayList.Line) -> Int {
        let all = stops(line)
        return (all.last { $0.byte <= p.byte } ?? all[0]).x
    }

    /// Caret rectangle in points, sheet coordinates.
    public func caretRect(_ p: TextPosition) -> CGRect {
        guard !displayList.lines.isEmpty else {
            let m = CGFloat(displayList.page.margin) / 1000
            return CGRect(x: m, y: m, width: 2, height: 14)
        }
        let line = displayList.lines[lineIndex(of: p)]
        return CGRect(x: CGFloat(x(of: p, in: line)) / 1000, y: CGFloat(line.y) / 1000, width: 2, height: CGFloat(line.h) / 1000)
    }

    /// One rectangle per line covered by the range, in points. `endsHere` marks the last.
    public func rects(from start: TextPosition, to end: TextPosition) -> [CGRect] {
        guard start < end else { return [] }
        let first = lineIndex(of: start), last = lineIndex(of: end)
        return (first...last).compactMap { index in
            let line = displayList.lines[index]
            let left = index == first ? x(of: start, in: line) : (stops(line).first?.x ?? 0)
            var right = index == last ? x(of: end, in: line) : (stops(line).last?.x ?? 0)
            // Show that a paragraph break is part of the selection.
            if index != last, displayList.lines[index + 1].para != line.para { right += 4000 }
            guard right > left else { return nil }
            return CGRect(x: CGFloat(left) / 1000, y: CGFloat(line.y) / 1000,
                          width: CGFloat(right - left) / 1000, height: CGFloat(line.h) / 1000)
        }
    }

    public var selectionRects: [CGRect] { rects(from: selectionStart, to: selectionEnd) }

    /// Maps a point in sheet coordinates (points) to the nearest caret stop.
    public func position(at point: CGPoint) -> TextPosition {
        let lines = displayList.lines
        guard !lines.isEmpty else { return TextPosition(para: 0, byte: 0) }
        let y = Int(point.y * 1000)
        var low = 0, high = lines.count - 1
        while low < high {
            let mid = (low + high) / 2
            if lines[mid].y + lines[mid].h <= y { low = mid + 1 } else { high = mid }
        }
        return nearestStop(lineIndex: low, x: Int(point.x * 1000))
    }

    private func nearestStop(lineIndex: Int, x: Int) -> TextPosition {
        let line = displayList.lines[lineIndex]
        var candidates = stops(line)
        // The end of a soft-wrapped line is the same position as the start of the next one, where
        // the caret would be drawn. Keep the caret on the line the user pointed at.
        if candidates.count > 1, lineIndex + 1 < displayList.lines.count, displayList.lines[lineIndex + 1].para == line.para {
            candidates.removeLast()
        }
        let best = candidates.min { abs($0.x - x) < abs($1.x - x) }!
        let position = TextPosition(para: line.para, byte: best.byte)
        guard position.byte > 0, position.byte < paragraphs[line.para].utf8.count else { return position }
        // The stop may fall inside a character. If so, take the nearer end of that character on this line.
        let start = boundary(.grapheme, from: position, forward: false)
        let end = boundary(.grapheme, from: start, forward: true)
        guard end != position else { return position }
        let ends = candidates.filter { $0.byte == start.byte || $0.byte == end.byte }
        return TextPosition(para: line.para, byte: ends.min { abs($0.x - x) < abs($1.x - x) }?.byte ?? start.byte)
    }

    // MARK: Navigation

    public func move(_ movement: Movement, extend: Bool = false) {
        commitMarked()
        if !extend, hasSelection, movement == .left || movement == .right {
            let target = movement == .left ? selectionStart : selectionEnd
            goalX = nil
            return place(anchor: target, head: target)
        }
        let target = destination(movement, from: head)
        place(anchor: extend ? anchor : target, head: target)
        if movement != .up, movement != .down { goalX = nil }
    }

    public func destination(_ movement: Movement, from p: TextPosition) -> TextPosition {
        switch movement {
        case .left: return boundary(.grapheme, from: p, forward: false)
        case .right: return boundary(.grapheme, from: p, forward: true)
        case .wordLeft, .wordRight: return wordEdge(from: p, forward: movement == .wordRight)
        case .documentStart: return TextPosition(para: 0, byte: 0)
        case .documentEnd: return documentEnd
        case .lineStart, .lineEnd:
            guard !displayList.lines.isEmpty else { return p }
            return nearestStop(lineIndex: lineIndex(of: p), x: movement == .lineStart ? Int.min / 2 : Int.max / 2)
        case .up, .down:
            guard !displayList.lines.isEmpty else { return p }
            let current = lineIndex(of: p)
            let goal = goalX ?? x(of: p, in: displayList.lines[current])
            goalX = goal
            let target = current + (movement == .up ? -1 : 1)
            if target < 0 { return TextPosition(para: 0, byte: 0) }
            if target >= displayList.lines.count { return documentEnd }
            return nearestStop(lineIndex: target, x: goal)
        }
    }

    /// The core's next or previous boundary. Moving past a paragraph's end is one step of its own.
    private func boundary(_ kind: Document.BoundaryKind, from p: TextPosition, forward: Bool) -> TextPosition {
        if p.byte == (forward ? paragraphs[p.para].utf8.count : 0) {
            let next = p.para + (forward ? 1 : -1)
            guard paragraphs.indices.contains(next) else { return p }
            return TextPosition(para: next, byte: forward ? 0 : paragraphs[next].utf8.count)
        }
        do {
            return TextPosition(para: p.para, byte: try document.boundary(kind, paragraph: p.para, byteOffset: p.byte, forward: forward))
        } catch {
            onError?(error)
            return p
        }
    }

    /// Moves over spaces and punctuation to the far edge of a word, as Option-arrow does elsewhere.
    private func wordEdge(from p: TextPosition, forward: Bool) -> TextPosition {
        var position = p
        while true {
            let next = boundary(.word, from: position, forward: forward)
            if next == position || isWord(from: min(position, next), to: max(position, next)) { return next }
            position = next
        }
    }

    /// Whether the text between two of the core's word boundaries is a word, not spaces or punctuation.
    private func isWord(from start: TextPosition, to end: TextPosition) -> Bool {
        guard start.para == end.para else { return false }
        return plain.substring(with: range(from: start, to: end)).unicodeScalars
            .contains { $0.properties.isAlphabetic || $0.properties.numericType != nil }
    }

    public func selectWord(at p: TextPosition) {
        let atEnd = p.byte == paragraphs[p.para].utf8.count
        let end = atEnd ? p : boundary(.word, from: p, forward: true)
        guard end.byte > 0 else { return select(anchor: p, head: p) }
        let start = boundary(.word, from: end, forward: false)
        // Between a word and a space, take the word.
        if start == p, p.byte > 0, !isWord(from: start, to: end) {
            let before = boundary(.word, from: p, forward: false)
            if isWord(from: before, to: p) { return select(anchor: before, head: p) }
        }
        select(anchor: start, head: end)
    }

    /// UTF-16 range of the character at `offset`; a composition, which the core hasn't seen, is one unit.
    public func characterRange(atInputOffset offset: Int) -> NSRange {
        if let markedRange, NSLocationInRange(offset, markedRange) { return markedRange }
        let p = position(atInputOffset: offset)
        let end = boundary(.grapheme, from: p, forward: true)
        guard end != p else { return NSRange(location: offset, length: 0) }
        let length = range(from: boundary(.grapheme, from: end, forward: false), to: end).length
        return NSRange(location: inputOffset(of: end) - length, length: length)
    }

    public func selectParagraph(at p: TextPosition) {
        select(anchor: TextPosition(para: p.para, byte: 0), head: TextPosition(para: p.para, byte: paragraphs[p.para].utf8.count))
    }

    // MARK: UTF-16 view for the platform text systems

    private func committedOffset(of p: TextPosition) -> Int {
        let text = paragraphs[p.para]
        let index = text.utf8.index(text.utf8.startIndex, offsetBy: min(p.byte, text.utf8.count))
        return starts[p.para] + text.utf16.distance(from: text.utf16.startIndex, to: index)
    }

    private func committedPosition(at offset: Int) -> TextPosition {
        let offset = max(0, min(offset, plain.length))
        var low = 0, high = starts.count - 1
        while low < high {
            let mid = (low + high + 1) / 2
            if starts[mid] <= offset { low = mid } else { high = mid - 1 }
        }
        let text = paragraphs[low]
        let index = text.utf16.index(text.utf16.startIndex, offsetBy: offset - starts[low], limitedBy: text.utf16.endIndex) ?? text.utf16.endIndex
        return clamp(TextPosition(para: low, byte: text.utf8.distance(from: text.utf8.startIndex, to: index)))
    }

    private var markedLength: Int { marked?.text.utf16.count ?? 0 }

    /// Document text as an input method sees it: committed text with the composition spliced in.
    public var inputText: NSString {
        guard let marked else { return plain }
        return plain.replacingCharacters(in: NSRange(location: committedOffset(of: head), length: 0), with: marked.text) as NSString
    }

    public var inputLength: Int { plain.length + markedLength }

    public var markedRange: NSRange? {
        marked.map { NSRange(location: committedOffset(of: head), length: $0.text.utf16.count) }
    }

    public var inputSelection: NSRange {
        if let marked, let range = markedRange {
            return NSRange(location: range.location + marked.selection.location, length: marked.selection.length)
        }
        return range(from: selectionStart, to: selectionEnd)
    }

    public func range(from start: TextPosition, to end: TextPosition) -> NSRange {
        let a = committedOffset(of: start)
        return NSRange(location: a, length: committedOffset(of: end) - a)
    }

    public func inputOffset(of p: TextPosition) -> Int {
        let offset = committedOffset(of: p)
        return p > head ? offset + markedLength : offset
    }

    public func position(atInputOffset offset: Int) -> TextPosition {
        guard let range = markedRange, offset > range.location else { return committedPosition(at: offset) }
        return committedPosition(at: max(range.location, offset - range.length))
    }

    public func select(inputRange: NSRange) {
        select(anchor: position(atInputOffset: inputRange.location), head: position(atInputOffset: NSMaxRange(inputRange)))
    }

    public var lineCount: Int { displayList.lines.count }

    /// UTF-16 range of a display line, for accessibility.
    public func inputRange(ofLine index: Int) -> NSRange? {
        guard displayList.lines.indices.contains(index) else { return nil }
        let line = displayList.lines[index]
        var result = range(from: TextPosition(para: line.para, byte: line.byteStart), to: TextPosition(para: line.para, byte: line.byteEnd))
        let next = index + 1
        if next < displayList.lines.count, displayList.lines[next].para != line.para { result.length += 1 }
        return result
    }

    // MARK: Editing — each entry point is exactly one transaction

    public func insert(_ text: String) {
        let hadMarked = marked != nil
        marked = nil
        let text = Self.acceptable(text)
        guard !text.isEmpty else {
            if hasSelection { deleteSelection() } else if hadMarked { onTextDidChange?() }
            return
        }
        replace(from: selectionStart, to: selectionEnd, with: text)
    }

    /// Pasted text in the form the bridge takes: '\n' between paragraphs, U+000B for soft breaks, and
    /// none of the control characters it rejects.
    private static func acceptable(_ text: String) -> String {
        let text = text.replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n")
            .replacingOccurrences(of: "\u{2029}", with: "\n").replacingOccurrences(of: "\u{2028}", with: "\u{0B}")
        return String(String.UnicodeScalarView(text.unicodeScalars.filter {
            $0.properties.generalCategory != .control || $0 == "\n" || $0 == "\t" || $0 == "\u{0B}"
        }))
    }

    public func insert(_ text: String, replacingInputRange range: NSRange) {
        let start = position(atInputOffset: range.location), end = position(atInputOffset: NSMaxRange(range))
        marked = nil
        place(anchor: start, head: end)
        insert(text)
    }

    public func deleteBackward() { delete(.left) }
    public func deleteForward() { delete(.right) }

    /// Deletes the selection, or from the caret to where `movement` leads.
    public func delete(_ movement: Movement) {
        if marked != nil { return setMarked("", selection: NSRange()) }
        if hasSelection { return deleteSelection() }
        let target = destination(movement, from: head)
        goalX = nil
        guard target != head else { return }
        replace(from: min(target, head), to: max(target, head), with: "")
    }

    public func deleteSelection() { if hasSelection { replace(from: selectionStart, to: selectionEnd, with: "") } }

    private func replace(from start: TextPosition, to end: TextPosition, with text: String) {
        let typing = pendingFormat
        let carried = pendingFormat ?? format
        let caret = Self.end(of: text, insertedAt: start)
        mutate(.edit, caret: { caret }) { [self] in
            try document.transaction { txn in
                if start != end {
                    try txn.delete(paragraph: start.para, byteOffset: start.byte, byteCount: byteCount(from: start, to: end))
                }
                guard !text.isEmpty else { return }
                try txn.insert(text, paragraph: start.para, byteOffset: start.byte)
                if let typing { try Self.apply(typing, mask: [.bold, .italic, .underline], to: Self.spans(of: text, at: start), in: txn) }
            }
            return true
        }
        // A new empty paragraph has no run to continue, so keep typing in the current format.
        if text.hasSuffix("\n"), paragraphs[head.para].isEmpty, carried != format {
            pendingFormat = carried
            format = carried
        }
    }

    private func byteCount(from start: TextPosition, to end: TextPosition) -> Int {
        guard start.para != end.para else { return end.byte - start.byte }
        // Each paragraph break counts as the one byte of its '\n'.
        return paragraphs[start.para...end.para].dropLast().reduce(end.byte - start.byte) { $0 + $1.utf8.count + 1 }
    }

    private static func end(of text: String, insertedAt start: TextPosition) -> TextPosition {
        let pieces = text.split(separator: "\n", omittingEmptySubsequences: false)
        let last = pieces.last?.utf8.count ?? 0
        return pieces.count > 1 ? TextPosition(para: start.para + pieces.count - 1, byte: last)
            : TextPosition(para: start.para, byte: start.byte + last)
    }

    private typealias Span = (para: Int, byte: Int, count: Int)

    private static func spans(of text: String, at start: TextPosition) -> [Span] {
        text.split(separator: "\n", omittingEmptySubsequences: false).enumerated().map { index, piece in
            (start.para + index, index == 0 ? start.byte : 0, piece.utf8.count)
        }
    }

    private static func apply(_ values: TextFormat, mask: TextFormat, to spans: [Span], in txn: Transaction) throws {
        for span in spans where span.count > 0 {
            try txn.setFormat(paragraph: span.para, byteOffset: span.byte, byteCount: span.count, mask: mask, values: values)
        }
    }

    public func toggle(_ attribute: TextFormat) {
        commitMarked()
        let values: TextFormat = format.contains(attribute) ? [] : attribute
        guard hasSelection else {
            let next = format.symmetricDifference(attribute)
            pendingFormat = next
            format = next
            return
        }
        let start = selectionStart, end = selectionEnd
        let spans: [Span] = (start.para...end.para).map { para in
            let from = para == start.para ? start.byte : 0
            let to = para == end.para ? end.byte : paragraphs[para].utf8.count
            return (para, from, to - from)
        }
        guard spans.contains(where: { $0.count > 0 }) else { return }
        mutate(.edit, caret: nil) { [self] in
            try document.transaction { try Self.apply(values, mask: attribute, to: spans, in: $0) }
            return true
        }
    }

    /// Returns false when the core had nothing to undo.
    @discardableResult
    public func undo() -> Bool { history(.undo) { try self.document.undo() } }

    @discardableResult
    public func redo() -> Bool { history(.redo) { try self.document.redo() } }

    private func history(_ kind: ChangeKind, _ body: @escaping () throws -> Bool) -> Bool {
        commitMarked()
        let did = mutate(kind, caret: nil, body)
        switch (kind, did) {
        case (.undo, true): canRedo = true
        case (.redo, true): canUndo = true
        case (.undo, false): canUndo = false
        default: canRedo = false
        }
        return did
    }

    @discardableResult
    private func mutate(_ kind: ChangeKind, caret: (() -> TextPosition)?, _ body: () throws -> Bool) -> Bool {
        do {
            guard try body() else { return false }
            onTextWillChange?()
            onSelectionWillChange?()
            try refresh()
            let target = caret?()
            anchor = clamp(target ?? anchor)
            head = clamp(target ?? head)
            pendingFormat = nil
            goalX = nil
            updateFormat()
            if kind == .edit {
                if !canUndo { canUndo = true }
                if canRedo { canRedo = false }
            }
            onTextDidChange?()
            onSelectionDidChange?()
            onChange?(kind)
            return true
        } catch {
            // The transaction was aborted; show whatever the core now holds.
            try? refresh()
            anchor = clamp(anchor)
            head = clamp(head)
            onTextDidChange?()
            onError?(error)
            return false
        }
    }

    // MARK: IME composition

    /// Shows a composition at the caret. It stays outside the document until it is committed.
    public func setMarked(_ text: String, selection: NSRange) {
        if marked == nil, hasSelection, !text.isEmpty { deleteSelection() }
        onTextWillChange?()
        onSelectionWillChange?()
        let length = text.utf16.count
        let location = min(max(0, selection.location == NSNotFound ? length : selection.location), length)
        marked = text.isEmpty ? nil
            : Marked(text: text, selection: NSRange(location: location, length: min(selection.length, length - location)))
        onTextDidChange?()
        onSelectionDidChange?()
    }

    public func commitMarked() {
        guard let text = marked?.text else { return }
        insert(text)
    }

    // MARK: Pasteboard text

    public var selectedText: String { plain.substring(with: range(from: selectionStart, to: selectionEnd)) }
}
