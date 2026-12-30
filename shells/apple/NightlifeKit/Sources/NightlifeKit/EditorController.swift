import Combine
import Foundation

/// A caret position in the bridge's own coordinates.
public struct TextPosition: Hashable, Comparable, Sendable {
    public var para: Int
    public var byte: Int
    public init(para: Int, byte: Int) { self.para = para; self.byte = byte }
    public static func < (a: Self, b: Self) -> Bool { (a.para, a.byte) < (b.para, b.byte) }
}

/// The part of a document's layout that touches the range `y` of the sheet, in milli-points.
public struct LayoutPart {
    /// From 0 when the part has the first line, up to `Int.max` when it has the last.
    let y: Range<Int>
    public let displayList: DisplayList
    var lines: [DisplayList.Line] { displayList.lines }
    var hasStart: Bool { y.lowerBound == 0 }
    var hasEnd: Bool { y.upperBound == .max }
}

/// Interaction state for one open document: selection, IME composition, and read caches of what the
/// core returned (paragraph text, and the layout around the viewport). It holds no document model. Every edit is a bridge
/// transaction followed by re-reading the core.
@MainActor
public final class EditorController: ObservableObject {
    public enum Movement { case left, right, up, down, wordLeft, wordRight, lineStart, lineEnd, documentStart, documentEnd }
    public enum ChangeKind { case edit, undo, redo }

    // Published values drive the SwiftUI chrome. The canvas is told about everything else through the
    // callbacks below, so typing does not re-evaluate the ribbon and layout can run during a view update.
    public let document: Document
    /// The layout around the viewport. The rest is asked for only when something needs it.
    private var window: LayoutPart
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
    /// Scrolling brought in another part of the layout.
    public var onWindowChange: (() -> Void)?

    public struct Marked: Equatable {
        public var text: String
        /// Selection inside the composition, UTF-16.
        public var selection: NSRange
        /// The core would not take it. It stays on screen until it is changed, deleted or accepted.
        public var refused = false
    }

    private var visible: Range<Int>
    /// The width asked of the core, and the room for text that it gives; 0 and nil are the document's own page.
    private var width = 0
    private var textWidth: Int?
    /// The last part read outside the window, until the next edit.
    private var aside: LayoutPart?
    private var lineTable: [LineStart]?
    private var goalX: Int?
    /// Format chosen with a collapsed caret, applied to the next typed text.
    private var pendingFormat: TextFormat?
    private var paragraphs: [String] = []
    private var lengths: [Int] = [] // UTF-16
    private var starts: [Int] = []
    private var length = 0

    public init(document: Document) throws {
        self.document = document
        // Until a view says otherwise, one screenful at the top.
        visible = 0..<1_000_000
        window = try Self.read(document, width: 0, 0..<2_000_000)
        report = try document.fidelityReport()
        try updateText(.unknown)
        format = formatAtSelection()
    }

    // MARK: Reading the core

    /// What an edit did to the paragraphs: `old` of them, from `first`, became `new`.
    private enum TextChange { case none, unknown, paragraphs(first: Int, old: Int, new: Int) }

    private func updateText(_ change: TextChange) throws {
        switch change {
        case .none: return
        case .unknown:
            paragraphs = try (0..<document.paragraphCount()).map { try document.paragraphText($0) }
            if paragraphs.isEmpty { paragraphs = [""] }
            lengths = paragraphs.map(\.utf16.count)
        case .paragraphs(let first, let old, let new):
            let count = try document.paragraphCount()
            guard count == paragraphs.count - old + new else { return try updateText(.unknown) }
            let fresh = try (first..<first + new).map { try document.paragraphText($0) }
            paragraphs.replaceSubrange(first..<first + old, with: fresh)
            lengths.replaceSubrange(first..<first + old, with: fresh.map(\.utf16.count))
        }
        starts.removeAll(keepingCapacity: true)
        var offset = 0
        for length in lengths {
            starts.append(offset)
            offset += length + 1
        }
        length = offset - 1
    }

    private func refresh(_ change: TextChange) throws {
        aside = nil
        lineTable = nil
        window = try read(windowRange)
        try updateText(change)
        let latest = try document.fidelityReport()
        if latest != report { report = latest }
    }

    private var toldOfTrap = false

    /// After a trap every read fails, and drawing would report it again for each frame.
    private func readFailed(_ error: Error) {
        guard document.core.trap != nil else { onError?(error); return }
        if !toldOfTrap { toldOfTrap = true; onError?(error) }
    }

    // MARK: The layout window

    public var displayList: DisplayList { window.displayList }

    private static func read(_ document: Document, width: Int, _ y: Range<Int>) throws -> LayoutPart {
        let from = max(0, y.lowerBound), list = try document.layout(width: width, y: from..<max(from, y.upperBound))
        return LayoutPart(y: from..<(y.upperBound >= list.sheetHeight ? Int.max : max(from, y.upperBound)), displayList: list)
    }

    private func read(_ y: Range<Int>) throws -> LayoutPart { try Self.read(document, width: width, y) }

    /// The viewport plus half of one above and below.
    private var windowRange: Range<Int> { max(0, visible.lowerBound - visible.count / 2)..<visible.upperBound + visible.count / 2 }

    /// The views call this with the part of the sheet on screen, before they draw it.
    public func show(_ y: Range<Int>) {
        let end = window.displayList.sheetHeight
        let from = min(max(0, y.lowerBound), end - 1)
        visible = from..<max(from + 1, min(y.upperBound, end))
        guard !Self.holds(window, visible) else { return }
        do {
            window = try read(windowRange)
            onWindowChange?()
        } catch { readFailed(error) }
    }

    private static func holds(_ part: LayoutPart, _ y: Range<Int>) -> Bool {
        part.y.lowerBound <= y.lowerBound && y.upperBound <= part.y.upperBound
    }

    /// Layout for drawing `y`, which is usually but not always in the window.
    public func part(covering y: Range<Int>) -> LayoutPart {
        if Self.holds(window, y) { return window }
        if let aside, Self.holds(aside, y) { return aside }
        return keep(y) ?? window
    }

    /// Reads a part outside the window and remembers it.
    private func keep(_ y: Range<Int>) -> LayoutPart? {
        do {
            let part = try read(y)
            aside = part
            return part
        } catch {
            readFailed(error)
            return nil
        }
    }

    /// Pages break where text would reach the margin, so lines are at most about this far apart.
    private var reach: Int { max(visible.count, displayList.page.h / 2) }

    /// Breaks lines to fit `room` milli-points of text or, for nil, as on the document's own page. Each change
    /// is a full layout in the core, so this is for a new view, rotation or a finished zoom, never for typing.
    public func setTextWidth(_ room: Int?) {
        let room = room.map { max($0, 40_000) }
        guard room != textWidth else { return }
        do {
            var next = 0
            var part = window
            if let room {
                // The core takes the page's width and decides the margins, so correct the first guess by what it says.
                next = room * 4 / 3
                for _ in 0..<4 {
                    part = try Self.read(document, width: next, windowRange)
                    let missing = room - part.displayList.page.textWidth
                    if abs(missing) < 500 { break }
                    next += missing
                }
            } else {
                part = try Self.read(document, width: 0, windowRange)
            }
            (window, width, textWidth) = (part, next, room)
            aside = nil
            lineTable = nil
        } catch { readFailed(error) }
    }

    // MARK: Selection

    public var selectionStart: TextPosition { min(anchor, head) }
    public var selectionEnd: TextPosition { max(anchor, head) }
    public var hasSelection: Bool { anchor != head }
    public var documentEnd: TextPosition { TextPosition(para: paragraphs.count - 1, byte: paragraphs[paragraphs.count - 1].utf8.count) }

    public func select(anchor newAnchor: TextPosition, head newHead: TextPosition) {
        guard commitMarked() else { return }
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
            guard let place = place(of: start) else { return [] }
            let runs = place.line.runs
            if let run = runs.last(where: { $0.byteStart < start.byte && start.byte <= $0.byteEnd }) { return run.format }
            if start.byte > 0, let last = neighbour(of: place, forward: false)?.line.runs.last { return last.format }
            return runs.first?.format ?? []
        }
        var common: TextFormat = [.bold, .italic, .underline]
        var any = false
        var next = place(of: start)
        // Stops as soon as no attribute is common to all, so a long selection is rarely read to its end.
        while let place = next, place.line.start < end, !(any && common.isEmpty) {
            let line = place.line
            for run in line.runs where !run.text.isEmpty {
                let runStart = TextPosition(para: line.para, byte: run.byteStart)
                let runEnd = TextPosition(para: line.para, byte: run.byteEnd)
                guard runStart < end, runEnd > start else { continue }
                common.formIntersection(run.format)
                any = true
            }
            next = neighbour(of: place, forward: true)
        }
        return any ? common : []
    }

    // MARK: Geometry (display list only)

    /// One line of the layout, wherever in the document it is.
    private struct Place {
        let part: LayoutPart
        let index: Int
        var line: DisplayList.Line { part.lines[index] }
    }

    private enum Hit { case before, at(Int), after }

    /// The line in `part` that shows `p`. At a soft wrap the later line wins, so the last line of a part
    /// only counts for positions before its end.
    private static func find(_ p: TextPosition, in part: LayoutPart) -> Hit {
        let lines = part.lines
        var low = 0, high = lines.count
        while low < high {
            let mid = (low + high) / 2
            if lines[mid].start <= p { low = mid + 1 } else { high = mid }
        }
        if low == 0 { return part.hasStart && !lines.isEmpty ? .at(0) : .before }
        if low == lines.count, !part.hasEnd, p >= TextPosition(para: lines[low - 1].para, byte: lines[low - 1].byteEnd) { return .after }
        return .at(low - 1)
    }

    private func place(of p: TextPosition) -> Place? {
        for part in [window, aside].compactMap({ $0 }) {
            if case .at(let index) = Self.find(p, in: part) { return Place(part: part, index: index) }
        }
        // The core maps heights to text but not text to heights, so start from how far into the text
        // `p` is and close in on it.
        let total = displayList.sheetHeight
        var low = 0, high = total, reach = reach, step = reach / 2, nearest: LayoutPart?
        var y = Int(Double(total) * Double(starts[p.para]) / Double(max(1, length)))
        for _ in 0..<64 {
            guard let part = keep(y - reach / 2..<y + reach / 2) else { return nil }
            guard let first = part.lines.first, let last = part.lines.last else {
                if part.hasStart, part.hasEnd { return nil }
                reach *= 2
                continue
            }
            nearest = part
            switch Self.find(p, in: part) {
            case .at(let index): return Place(part: part, index: index)
            case .before:
                high = first.y
                y = high - step > low ? high - step : (low + high) / 2
            case .after:
                low = last.y
                y = low + step < high ? low + step : (low + high) / 2
            }
            step *= 2
        }
        return nearest.map { Place(part: $0, index: $0.lines[0].start > p ? 0 : $0.lines.count - 1) }
    }

    private func neighbour(of place: Place, forward: Bool) -> Place? {
        let index = place.index + (forward ? 1 : -1)
        if place.part.lines.indices.contains(index) { return Place(part: place.part, index: index) }
        if forward ? place.part.hasEnd : place.part.hasStart { return nil }
        let line = place.line
        var reach = reach
        while let part = keep(forward ? line.y..<line.y + line.h + reach : max(0, line.y - reach)..<line.y + line.h) {
            if let found = forward ? part.lines.firstIndex(where: { $0.start > line.start }) : part.lines.lastIndex(where: { $0.start < line.start }) {
                return Place(part: part, index: found)
            }
            if forward ? part.hasEnd : part.hasStart { return nil }
            reach *= 2
        }
        return nil
    }

    /// The line at a height, or the nearest one below it.
    private func place(atHeight height: Int) -> Place? {
        let y = min(max(0, height), displayList.sheetHeight - 1)
        var part = [window, aside].compactMap { $0 }.first { $0.y.contains(y) && !$0.lines.isEmpty }
        var reach = reach
        while part == nil {
            guard let next = keep(y - reach / 2..<y + reach / 2) else { return nil }
            if !next.lines.isEmpty { part = next } else if next.hasStart, next.hasEnd { return nil }
            reach *= 2
        }
        guard let part else { return nil }
        var low = 0, high = part.lines.count - 1
        while low < high {
            let mid = (low + high) / 2
            if part.lines[mid].y + part.lines[mid].h <= y { low = mid + 1 } else { high = mid }
        }
        return Place(part: part, index: low)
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
        guard let line = place(of: p)?.line else {
            let m = CGFloat(displayList.page.margin) / 1000
            return CGRect(x: m, y: m, width: 2, height: 14)
        }
        return CGRect(x: CGFloat(x(of: p, in: line)) / 1000, y: CGFloat(line.y) / 1000, width: 2, height: CGFloat(line.h) / 1000)
    }

    public struct SelectionPiece { public let rect: CGRect, hasStart: Bool, hasEnd: Bool }

    /// One rectangle, in points, for each line of `part` that the range covers.
    public func pieces(from start: TextPosition, to end: TextPosition, in part: LayoutPart) -> [SelectionPiece] {
        guard start < end, !part.lines.isEmpty else { return [] }
        var first = 0, last = part.lines.count - 1, hasStart = false, hasEnd = false
        switch Self.find(start, in: part) {
        case .before: break
        case .at(let index): (first, hasStart) = (index, true)
        case .after: return []
        }
        switch Self.find(end, in: part) {
        case .before: return []
        case .at(let index): (last, hasEnd) = (index, true)
        case .after: break
        }
        guard first <= last else { return [] }
        return (first...last).compactMap { index in
            let line = part.lines[index], ends = hasEnd && index == last, starts = hasStart && index == first
            let left = starts ? x(of: start, in: line) : (stops(line).first?.x ?? 0)
            var right = ends ? x(of: end, in: line) : (stops(line).last?.x ?? 0)
            // Show that a paragraph break is part of the selection.
            if !ends, line.byteEnd >= paragraphs[line.para].utf8.count { right += 4000 }
            guard right > left else { return nil }
            return SelectionPiece(rect: CGRect(x: CGFloat(left) / 1000, y: CGFloat(line.y) / 1000,
                                               width: CGFloat(right - left) / 1000, height: CGFloat(line.h) / 1000),
                                  hasStart: starts, hasEnd: ends)
        }
    }

    public func selectionRects(in part: LayoutPart) -> [CGRect] { pieces(from: selectionStart, to: selectionEnd, in: part).map(\.rect) }

    /// The parts of a range near the viewport or, if none are, near where it starts.
    public func pieces(from start: TextPosition, to end: TextPosition) -> [SelectionPiece] {
        let near = pieces(from: start, to: end, in: window)
        return near.isEmpty ? place(of: start).map { pieces(from: start, to: end, in: $0.part) } ?? [] : near
    }

    /// Maps a point in sheet coordinates (points) to the nearest caret stop.
    public func position(at point: CGPoint) -> TextPosition {
        guard let place = place(atHeight: milliPoints(point.y)) else { return TextPosition(para: 0, byte: 0) }
        return nearestStop(place, x: milliPoints(point.x))
    }

    private func milliPoints(_ points: CGFloat) -> Int { Int(min(max(points, -1e9), 1e9) * 1000) }

    /// Caret stops of a line. The end of a soft-wrapped line is the same position as the start of the
    /// next, where the caret would be drawn, so it is left out to keep the caret on this line.
    private func ownStops(_ line: DisplayList.Line) -> [(byte: Int, x: Int)] {
        let all = stops(line)
        let continues = line.byteEnd < paragraphs[line.para].utf8.count || line.softBreakAfter == true
        return continues && all.count > 1 ? all.dropLast() : all
    }

    private func nearestStop(_ place: Place, x: Int) -> TextPosition {
        let line = place.line, candidates = ownStops(line)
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
        guard commitMarked() else { return }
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
        case .wordLeft: return boundary(.wordStart, from: p, forward: false)
        case .wordRight: return boundary(.wordEnd, from: p, forward: true)
        case .documentStart: return TextPosition(para: 0, byte: 0)
        case .documentEnd: return documentEnd
        case .lineStart, .lineEnd:
            guard let place = place(of: p) else { return p }
            return nearestStop(place, x: movement == .lineStart ? Int.min / 2 : Int.max / 2)
        case .up, .down:
            guard let place = place(of: p) else { return p }
            let goal = goalX ?? x(of: p, in: place.line)
            goalX = goal
            guard let next = neighbour(of: place, forward: movement == .down) else {
                return movement == .up ? TextPosition(para: 0, byte: 0) : documentEnd
            }
            return nearestStop(next, x: goal)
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
            readFailed(error)
            return p
        }
    }

    /// The span between two of the core's word boundaries that starts, ends or contains `p`. It can be
    /// spaces or punctuation: only the core may say what a word is.
    public func word(at p: TextPosition, forward: Bool) -> (start: TextPosition, end: TextPosition)? {
        guard p.byte != (forward ? paragraphs[p.para].utf8.count : 0) else { return nil }
        let edge = boundary(.word, from: p, forward: forward)
        let other = boundary(.word, from: edge, forward: !forward)
        return forward ? (other, edge) : (edge, other)
    }

    public func selectWord(at p: TextPosition) {
        guard let word = word(at: p, forward: true) ?? word(at: p, forward: false) else { return select(anchor: p, head: p) }
        select(anchor: word.start, head: word.end)
    }

    /// Selects the word under a point: the one with the character there, not the nearest caret stop,
    /// which for the right half of a word's last letter already belongs to the space after it.
    public func selectWord(at point: CGPoint) {
        guard let line = place(atHeight: milliPoints(point.y))?.line else { return }
        let characters = stops(line).dropLast(), x = milliPoints(point.x)
        let byte = (characters.last { $0.x <= x } ?? characters.first)?.byte ?? line.byteStart
        selectWord(at: TextPosition(para: line.para, byte: byte))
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
        let offset = max(0, min(offset, length))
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
    public var inputText: NSString { inputText(in: NSRange(location: 0, length: inputLength)) as NSString }

    public func inputText(in range: NSRange) -> String {
        let range = NSIntersectionRange(range, NSRange(location: 0, length: inputLength))
        guard let marked, let composition = markedRange else { return committedText(in: range) }
        let before = NSRange(location: range.location, length: max(0, min(NSMaxRange(range), composition.location) - range.location))
        let inside = NSIntersectionRange(range, composition)
        let from = max(range.location, NSMaxRange(composition))
        let after = NSRange(location: from - composition.length, length: max(0, NSMaxRange(range) - from))
        return committedText(in: before)
            + (inside.length == 0 ? "" : (marked.text as NSString).substring(with: NSRange(location: inside.location - composition.location, length: inside.length)))
            + committedText(in: after)
    }

    private func committedText(in range: NSRange) -> String {
        guard range.length > 0 else { return "" }
        let first = committedPosition(at: range.location).para, last = committedPosition(at: NSMaxRange(range)).para
        let text = paragraphs[first...last].joined(separator: "\n") as NSString
        return text.substring(with: NSRange(location: range.location - starts[first], length: range.length))
    }

    public var inputLength: Int { length + markedLength }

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

    // MARK: Line numbers, for accessibility

    private struct LineStart { let start: TextPosition, end: Int }

    /// Line numbers count from the top of the document, which a part of the layout can't tell. All lines are
    /// read, some pages at a time, only if an assistive app asks, and once for each edit.
    private var allLines: [LineStart] {
        if let lineTable { return lineTable }
        var table: [LineStart] = []
        let total = displayList.sheetHeight, step = max(displayList.page.h, 1) * 20
        for from in stride(from: 0, to: total, by: step) {
            do {
                // A line across the edge of a part is in both; count it where it starts.
                let lines = try read(from..<from + step).lines.filter { $0.y >= from && $0.y < from + step }
                table += lines.map { LineStart(start: $0.start, end: $0.byteEnd) }
            } catch {
                readFailed(error)
                return table
            }
        }
        lineTable = table
        return table
    }

    public var lineCount: Int { allLines.count }

    public func lineIndex(of p: TextPosition) -> Int {
        let lines = allLines
        var low = 0, high = lines.count
        while low < high {
            let mid = (low + high) / 2
            if lines[mid].start <= p { low = mid + 1 } else { high = mid }
        }
        return max(0, low - 1)
    }

    /// UTF-16 range of a display line.
    public func inputRange(ofLine index: Int) -> NSRange? {
        let lines = allLines
        guard lines.indices.contains(index) else { return nil }
        let line = lines[index]
        var result = range(from: line.start, to: TextPosition(para: line.start.para, byte: line.end))
        if index + 1 < lines.count, lines[index + 1].start.para != line.start.para { result.length += 1 }
        return result
    }

    // MARK: Editing — each entry point is exactly one transaction

    public func insert(_ text: String) {
        let text = Self.acceptable(text)
        guard !text.isEmpty else {
            let hadMarked = marked != nil
            marked = nil
            if hasSelection { deleteSelection() } else if hadMarked { onTextDidChange?() }
            return
        }
        // A composition stays until the core has taken the text, or a refused edit would lose the word.
        if marked != nil { marked = Marked(text: text, selection: NSRange(location: text.utf16.count, length: 0)) }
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
        if range == markedRange { return insert(text) }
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

    /// A caret with the format chosen for the next text there.
    public struct Caret {
        fileprivate let position: TextPosition
        fileprivate let pendingFormat: TextFormat?
    }

    /// Nil while text is selected.
    public var caret: Caret? { hasSelection ? nil : Caret(position: head, pendingFormat: pendingFormat) }

    /// Deletes a selection that the system made from `caret` for this deletion. If the core refuses, the caret is as it was.
    public func deleteSelection(madeFrom caret: Caret) {
        deleteSelection()
        guard hasSelection else { return }
        place(anchor: caret.position, head: caret.position)
        pendingFormat = caret.pendingFormat
        if let pending = caret.pendingFormat { format = pending }
    }

    private func replace(from start: TextPosition, to end: TextPosition, with text: String) {
        let typing = pendingFormat
        let carried = pendingFormat ?? format
        let caret = Self.end(of: text, insertedAt: start)
        let change = TextChange.paragraphs(first: start.para, old: end.para - start.para + 1, new: caret.para - start.para + 1)
        let done = mutate(.edit, text: change, caret: { caret }) { [self] in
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
        if done, text.hasSuffix("\n"), paragraphs[head.para].isEmpty, carried != format {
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
        guard commitMarked() else { return }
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
        mutate(.edit, text: .none, caret: nil) { [self] in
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
        guard commitMarked() else { return false }
        let did = mutate(kind, text: .unknown, caret: nil, body)
        switch (kind, did) {
        case (.undo, true): canRedo = true
        case (.redo, true): canUndo = true
        case (.undo, false): canUndo = false
        default: canRedo = false
        }
        return did
    }

    @discardableResult
    private func mutate(_ kind: ChangeKind, text: TextChange, caret: (() -> TextPosition)?, _ body: () throws -> Bool) -> Bool {
        do {
            guard try body() else { return false }
            onTextWillChange?()
            onSelectionWillChange?()
            marked = nil
            try refresh(text)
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
            // The core undid the transaction. Caret, selection and pending format are still those from before it.
            try? refresh(.unknown)
            anchor = clamp(anchor)
            head = clamp(head)
            if document.core.trap != nil { marked = nil } else { marked?.refused = true }
            onTextDidChange?()
            onSelectionDidChange?()
            if let refused = error as? NightlifeError, case .unsupported = refused { onError?(EditRefused(reason: refused)) } else { onError?(error) }
            return false
        }
    }

    // MARK: IME composition

    /// Shows a composition at the caret. It stays outside the document until it is committed.
    public func setMarked(_ text: String, selection: NSRange) {
        if marked == nil, hasSelection, !text.isEmpty {
            deleteSelection()
            guard !hasSelection else { return } // refused
        }
        onTextWillChange?()
        onSelectionWillChange?()
        let length = text.utf16.count
        let location = min(max(0, selection.location == NSNotFound ? length : selection.location), length)
        marked = text.isEmpty ? nil
            : Marked(text: text, selection: NSRange(location: location, length: min(selection.length, length - location)))
        onTextDidChange?()
        onSelectionDidChange?()
    }

    /// Returns false when the core refuses the text. The composition is then still there, and whatever
    /// needed it out of the way must not go on. Calls the system makes by itself, such as when the
    /// error's own alert takes the focus, pass `retry: false`, or each would bring up the next alert.
    @discardableResult
    public func commitMarked(retry: Bool = true) -> Bool {
        guard let marked else { return true }
        if retry || !marked.refused { insert(marked.text) }
        return self.marked == nil
    }

    // MARK: Pasteboard text

    public var selectedText: String { committedText(in: range(from: selectionStart, to: selectionEnd)) }
}
