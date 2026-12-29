import CoreGraphics
import CoreText
import Foundation

/// The bundled Carlito faces (SIL OFL 1.1), registered for this process only.
public enum FontBook {
    static let faces = ["Carlito-Regular", "Carlito-Bold", "Carlito-Italic", "Carlito-BoldItalic"]

    /// Names of faces that failed to register; empty when all is well.
    public static let missing: [String] = faces.filter { name in
        guard let url = Bundle.module.url(forResource: name, withExtension: "ttf", subdirectory: "Fonts") else { return true }
        var error: Unmanaged<CFError>?
        if CTFontManagerRegisterFontsForURL(url as CFURL, .process, &error) { return false }
        let code = error.map { CFErrorGetCode($0.takeRetainedValue()) }
        return code != CTFontManagerError.alreadyRegistered.rawValue
    }

    private struct Key: Hashable { let name: String; let size: Int }
    @MainActor private static var cache: [Key: CTFont] = [:]

    @MainActor static func font(for run: DisplayList.Run) -> CTFont {
        _ = missing
        let style = run.b != 0 ? (run.i != 0 ? "-BoldItalic" : "-Bold") : (run.i != 0 ? "-Italic" : "-Regular")
        let key = Key(name: run.font + style, size: run.size)
        if let font = cache[key] { return font }
        let font = CTFontCreateWithName(key.name as CFString, CGFloat(run.size) / 1000, nil)
        cache[key] = font
        return font
    }
}

public struct PageTheme: Equatable, Sendable {
    public var canvas: CGColor
    public var sheet: CGColor
    public var sheetEdge: CGColor
    public var text: CGColor
    public var accent: CGColor
    public var selection: CGColor

    /// WCAG contrast of the focus ring (accent on canvas) is at least 3:1 in every variant;
    /// `KitTests.testFocusRingContrast` checks it.
    public static func current(dark: Bool, highContrast: Bool) -> PageTheme {
        func rgb(_ hex: UInt32, _ alpha: CGFloat = 1) -> CGColor {
            CGColor(srgbRed: CGFloat(hex >> 16 & 255) / 255, green: CGFloat(hex >> 8 & 255) / 255, blue: CGFloat(hex & 255) / 255, alpha: alpha)
        }
        switch (dark, highContrast) {
        case (false, false):
            return .init(canvas: rgb(0xE9E9ED), sheet: rgb(0xFFFFFF), sheetEdge: rgb(0xC9C9D1), text: rgb(0x1B1B1F), accent: rgb(0x4B45C6), selection: rgb(0xCFCDF5))
        case (true, false):
            return .init(canvas: rgb(0x17171A), sheet: rgb(0x26262B), sheetEdge: rgb(0x3D3D45), text: rgb(0xF0F0F3), accent: rgb(0xA5A1FF), selection: rgb(0x4A4691))
        case (false, true):
            return .init(canvas: rgb(0xFFFFFF), sheet: rgb(0xFFFFFF), sheetEdge: rgb(0x000000), text: rgb(0x000000), accent: rgb(0x2B2599), selection: rgb(0xBDB9FF))
        case (true, true):
            return .init(canvas: rgb(0x000000), sheet: rgb(0x000000), sheetEdge: rgb(0xFFFFFF), text: rgb(0xFFFFFF), accent: rgb(0xC4C1FF), selection: rgb(0x4F49B8))
        }
    }
}

/// Draws one display list with CoreText and CoreGraphics. The caller's context must be flipped
/// (origin top-left, y down) with the origin at the sheet's top-left corner, one unit per point.
@MainActor
public struct PageRenderer {
    public let displayList: DisplayList
    public let theme: PageTheme

    public init(displayList: DisplayList, theme: PageTheme) {
        self.displayList = displayList
        self.theme = theme
    }

    public var sheetSize: CGSize {
        CGSize(width: CGFloat(displayList.page.w) / 1000, height: CGFloat(displayList.sheetHeight) / 1000)
    }

    public func drawSheet(in context: CGContext, focused: Bool) {
        let sheet = CGRect(origin: .zero, size: sheetSize)
        context.setFillColor(theme.sheet)
        context.fill(sheet)
        context.setFillColor(theme.sheetEdge)
        for page in 1..<max(2, displayList.pages) where page < displayList.pages {
            context.fill(CGRect(x: 0, y: CGFloat(page * displayList.page.h) / 1000 - 0.5, width: sheet.width, height: 1))
        }
        context.setStrokeColor(focused ? theme.accent : theme.sheetEdge)
        context.setLineWidth(focused ? 2 : 1)
        // Outside the sheet, so the ring is measured against the canvas and never covers text.
        let inset: CGFloat = focused ? -2 : -0.5
        context.stroke(sheet.insetBy(dx: inset, dy: inset))
    }

    public func drawSelection(_ rects: [CGRect], in context: CGContext) {
        context.setFillColor(theme.selection)
        context.fill(rects)
    }

    public func drawText(in context: CGContext, dirty: CGRect) {
        let lines = displayList.lines
        let top = Int(dirty.minY * 1000), bottom = Int(min(dirty.maxY, 1e9) * 1000)
        var low = 0, high = lines.count
        while low < high {
            let mid = (low + high) / 2
            if lines[mid].y + lines[mid].h < top { low = mid + 1 } else { high = mid }
        }
        context.saveGState()
        context.setFillColor(theme.text)
        for line in lines[low...] {
            if line.y > bottom { break }
            for run in line.runs { draw(run, baseline: line.baseline, in: context) }
        }
        context.restoreGState()
    }

    /// A labelled box for each construct the core doesn't lay out yet.
    public func drawPlaceholders(in context: CGContext, dirty: CGRect) {
        for block in displayList.placeholders {
            let box = displayList.rect(of: block).insetBy(dx: 0.5, dy: 0.5)
            guard box.intersects(dirty) else { continue }
            context.saveGState()
            context.setFillColor(theme.canvas)
            context.fill(box)
            context.setStrokeColor(theme.text)
            context.setLineWidth(1)
            context.setLineDash(phase: 0, lengths: [4, 3])
            context.stroke(box)
            context.clip(to: box)
            let font = CTFontCreateUIFontForLanguage(.system, min(11, box.height * 0.6), nil)!
            let full = Self.line(block.label, font: font, color: theme.text), more = Self.line("…", font: font, color: theme.text)
            let line = CTLineCreateTruncatedLine(full, Double(box.width - 16), .end, more) ?? full
            context.textMatrix = CGAffineTransform(scaleX: 1, y: -1)
            context.textPosition = CGPoint(x: box.minX + 8, y: box.midY + (CTFontGetAscent(font) - CTFontGetDescent(font)) / 2)
            CTLineDraw(line, context)
            context.restoreGState()
        }
    }

    private func draw(_ run: DisplayList.Run, baseline: Int, in context: CGContext) {
        let font = FontBook.font(for: run)
        let y = CGFloat(baseline) / 1000
        context.textMatrix = CGAffineTransform(scaleX: 1, y: -1)

        // Glyphs go at the core's own advances, with no kerning or ligatures, so
        // drawing and caret stops cannot drift apart.
        var glyphs: [CGGlyph] = [], positions: [CGPoint] = []
        var foreign: (text: String, x: Int)? // characters Carlito lacks
        var pen = run.x
        func drawForeign() {
            guard let pending = foreign else { return }
            // CoreText substitutes a system font. The core measures such characters without shaping, so
            // the substitute's widths can differ from the caret stops (documented G1 limit).
            context.textPosition = CGPoint(x: CGFloat(pending.x) / 1000, y: y)
            CTLineDraw(Self.line(pending.text, font: font, color: theme.text), context)
            foreign = nil
        }
        var advances = run.advances[...]
        for character in run.text {
            defer { pen += advances.prefix(character.unicodeScalars.count).reduce(0, +); advances = advances.dropFirst(character.unicodeScalars.count) }
            // Carlito has no combining marks, only composed letters. The advances stay those of the original text.
            let composed = String(character).precomposedStringWithCanonicalMapping.unicodeScalars
            if composed.first?.properties.generalCategory == .control { drawForeign(); continue } // tabs, soft breaks
            var units = Array(String(composed).utf16), found = [CGGlyph](repeating: 0, count: units.count)
            if composed.count == 1, CTFontGetGlyphsForCharacters(font, &units, &found, units.count) {
                drawForeign()
                glyphs.append(found[0])
                // Glyph positions are in text space, which the text matrix flips.
                positions.append(CGPoint(x: CGFloat(pen) / 1000, y: -y))
            } else {
                if foreign == nil { foreign = ("", pen) }
                foreign?.text.unicodeScalars.append(contentsOf: composed)
            }
        }
        drawForeign()
        if !glyphs.isEmpty { CTFontDrawGlyphs(font, &glyphs, &positions, glyphs.count, context) }
        if run.u != 0 { underline(from: CGFloat(run.x) / 1000, width: CGFloat(run.w) / 1000, baseline: y, font: font, in: context) }
    }

    private func underline(from x: CGFloat, width: CGFloat, baseline: CGFloat, font: CTFont, in context: CGContext) {
        let thickness = max(CTFontGetUnderlineThickness(font), 0.5)
        context.fill(CGRect(x: x, y: baseline - CTFontGetUnderlinePosition(font) - thickness / 2, width: width, height: thickness))
    }

    static func line(_ text: String, font: CTFont, color: CGColor) -> CTLine {
        CTLineCreateWithAttributedString(NSAttributedString(string: text, attributes: [
            NSAttributedString.Key(kCTFontAttributeName as String): font,
            NSAttributedString.Key(kCTForegroundColorAttributeName as String): color,
        ]))
    }

    /// Where a composition is drawn, and where its own caret or selection sits.
    public struct MarkedLayout {
        let line: CTLine
        let ascent: CGFloat
        public let box: CGRect
        public let selection: CGRect
    }

    public func layoutMarked(_ marked: EditorController.Marked, at caret: CGRect) -> MarkedLayout {
        let font = CTFontCreateWithName("Carlito-Regular" as CFString, max(11, caret.height * 0.8), nil)
        let line = Self.line(marked.text, font: font, color: theme.text)
        var ascent: CGFloat = 0, descent: CGFloat = 0
        let width = CGFloat(CTLineGetTypographicBounds(line, &ascent, &descent, nil))
        let start = min(caret.minX, max(0, sheetSize.width - width - 4))
        let box = CGRect(x: start, y: caret.minY, width: width + 2, height: max(caret.height, ascent + descent) + 2)
        let from = CTLineGetOffsetForStringIndex(line, marked.selection.location, nil)
        let to = CTLineGetOffsetForStringIndex(line, NSMaxRange(marked.selection), nil)
        return MarkedLayout(line: line, ascent: ascent, box: box,
                            selection: CGRect(x: start + from, y: box.minY, width: to - from, height: box.height))
    }

    /// Minimal inline composition: the marked text is drawn over the page at the caret, underlined.
    /// It does not push later text aside until it is committed.
    public func drawMarked(_ layout: MarkedLayout, in context: CGContext) {
        context.saveGState()
        context.setFillColor(theme.sheet)
        context.fill(layout.box)
        context.setFillColor(theme.selection)
        context.fill(layout.selection)
        context.textMatrix = CGAffineTransform(scaleX: 1, y: -1)
        context.textPosition = CGPoint(x: layout.box.minX, y: layout.box.minY + layout.ascent)
        CTLineDraw(layout.line, context)
        context.setFillColor(theme.accent)
        context.fill(CGRect(x: layout.box.minX, y: layout.box.maxY - 1.5, width: layout.box.width - 2, height: 1.5))
        context.restoreGState()
    }
}
