import Foundation

/// Fidelity report JSON (docs/BRIDGE.md).
public struct FidelityReport: Decodable, Equatable, Sendable {
    public struct Construct: Decodable, Equatable, Sendable {
        public let construct: String
        public let count: Int
        public let handling: String
        public let location: String

        /// What people call it. The engine reports XML element and part names.
        public var name: String {
            switch construct {
            case "w:tbl": return "Tables"
            case "w:drawing", "w:pict", "w:object": return "Pictures and drawings"
            case "w:footnoteReference", "footnotes": return "Footnotes"
            case "w:endnoteReference", "endnotes": return "Endnotes"
            case "w:hyperlink": return "Links"
            case "w:fldChar", "w:instrText", "w:fldSimple": return "Fields"
            case "w:ins", "w:del", "w:moveFrom", "w:moveTo", "w:pPrChange", "w:rPrChange", "w:trackRevisions": return "Tracked changes"
            case "w:commentRangeStart", "w:commentRangeEnd", "w:commentReference", "comments": return "Comments"
            case "w:bookmarkStart", "w:bookmarkEnd": return "Bookmarks"
            case "w:color": return "Text color"
            case "w:vertAlign": return "Superscript and subscript"
            case "w:pStyle", "w:rStyle", "styles": return "Styles"
            case "w:numPr", "numbering": return "Lists and numbering"
            case "w:sectPr": return "Page setup"
            case "w:sdt": return "Form fields and content controls"
            case "w:sdt-read-only": return "Locked or linked text"
            case "w:p": return "Paragraphs"
            case "header", "footer": return "Headers and footers"
            case "vbaProject.bin": return "Macros"
            case "digital-signature": return "Digital signature"
            case "complex-script-text": return "Text in complex scripts"
            case "estimated-width-text": return "Characters missing from the document font"
            default: return "Other content"
            }
        }

        /// Its text is on the page, unlike that of other content that is `preserved-verbatim` (contract v1.5).
        var isReadOnly: Bool { construct == "w:sdt-read-only" }

        public var handlingDescription: String {
            if isReadOnly { return "Shown, but can’t be changed here" }
            switch handling {
            case "preserved-verbatim": return "Kept unchanged in the file, not shown here"
            case "dropped-on-edit": return "Lost if the surrounding text is edited"
            case "not-rendered": return "Not shown here"
            case "placeholder-rendered": return "Shown as a placeholder, and kept when you save"
            default: return "Not fully supported here"
            }
        }
    }

    /// Names of the unsupported content in plain words, each once, in the engine's order.
    public var contentNames: [String] { names(of: { _ in true }) }

    func names(of included: (Construct) -> Bool) -> [String] {
        var seen: Set<String> = []
        return unsupported.filter(included).map(\.name).filter { seen.insert($0).inserted }
    }

    public let format: String
    public let level: String
    public let preservedParts: [String]
    public let unsupported: [Construct]
    public let contentLoss: Bool

    public var bannerText: String {
        if contentLoss { return "Saving will remove parts of this document." }
        let hidden = unsupported.filter { !$0.isReadOnly }, placeholders = hidden.filter { $0.handling == "placeholder-rendered" }.count
        var sentences: [String] = []
        if placeholders > 0 { sentences.append("Some content appears as a placeholder and is kept when you save.") }
        if placeholders < hidden.count { sentences.append(placeholders == 0 ? "Some of this document isn’t shown." : "Some isn’t shown.") }
        if hidden.count < unsupported.count { sentences.append("Some text can’t be changed here.") }
        return sentences.isEmpty ? "Some of this document isn’t shown." : sentences.joined(separator: " ")
    }

    enum CodingKeys: String, CodingKey {
        case format, level, unsupported
        case preservedParts = "preserved_parts"
        case contentLoss = "content_loss"
    }

    init(json: Data) throws { self = try decodePayload(Self.self, from: json) }
}

/// Display list JSON v1, with the contract v1.1 additions. All lengths are integer milli-points.
public struct DisplayList: Decodable, Equatable, Sendable {
    public struct Page: Decodable, Equatable, Sendable {
        public let w: Int
        public let h: Int
        public let margin: Int
        public let margins: Margins?
        public struct Margins: Decodable, Equatable, Sendable { public let top, right, bottom, left: Int }
        /// The room for a line of text.
        public var textWidth: Int { w - margin - (margins?.right ?? margin) }
    }

    public struct Run: Decodable, Equatable, Sendable {
        public let x: Int
        public let w: Int
        public let text: String
        public let byteStart: Int
        public let font: String
        public let size: Int
        public let b: Int
        public let i: Int
        public let u: Int
        /// One entry per Unicode scalar of `text`.
        public let advances: [Int]

        enum CodingKeys: String, CodingKey {
            case x, w, text, font, size, b, i, u, advances
            case byteStart = "byte_start"
        }

        public var format: TextFormat {
            var f: TextFormat = []
            if b != 0 { f.insert(.bold) }
            if i != 0 { f.insert(.italic) }
            if u != 0 { f.insert(.underline) }
            return f
        }

        public var byteEnd: Int { byteStart + text.utf8.count }

        /// Byte offset in the paragraph and x of every scalar edge in this run, in order, ends included.
        /// Some fall inside a character; the core's boundaries say which.
        public var caretStops: [(byte: Int, x: Int)] {
            var stops: [(Int, Int)] = [(byteStart, x)]
            var byte = byteStart, position = x
            for (scalar, unicode) in text.unicodeScalars.enumerated() {
                byte += UTF8.width(unicode)
                if scalar < advances.count { position += advances[scalar] }
                stops.append((byte, position))
            }
            return stops
        }
    }

    public struct Line: Decodable, Equatable, Sendable {
        public let para: Int
        public let y: Int
        public let baseline: Int
        public let h: Int
        public let runs: [Run]
        /// The line ends at a soft break (contract v1.1).
        public let softBreakAfter: Bool?

        enum CodingKeys: String, CodingKey {
            case para, y, baseline, h, runs
            case softBreakAfter = "soft_break_after"
        }

        var start: TextPosition { TextPosition(para: para, byte: byteStart) }
        public var byteStart: Int { runs.first?.byteStart ?? 0 }
        public var byteEnd: Int { runs.last?.byteEnd ?? 0 }
    }

    /// Content the core doesn't lay out yet, such as a table. It must stay visible.
    public struct Block: Decodable, Equatable, Sendable {
        public let kind: String
        public let y: Int
        public let h: Int
        public let label: String
    }

    public let v: Int
    public let page: Page
    /// Pages are stacked without gaps: page n starts at y = n × page.h.
    public let pages: Int
    /// The lines asked for: all of them, or those in a range.
    public let lines: [Line]
    /// Height of the whole document, whatever part of it `lines` holds (contract v1.2).
    private let totalHeight: Int?
    private let blocks: [Block]?
    /// In document order. Like a line's, a block's `y` is measured from the top of the first page.
    public var placeholders: [Block] { blocks ?? [] }

    public func rect(of block: Block) -> CGRect {
        CGRect(x: CGFloat(page.margin) / 1000, y: CGFloat(block.y) / 1000,
               width: CGFloat(page.textWidth) / 1000, height: CGFloat(block.h) / 1000)
    }

    enum CodingKeys: String, CodingKey {
        case v, page, pages, lines, blocks
        case totalHeight = "total_h"
    }

    init(json: Data) throws {
        self = try decodePayload(Self.self, from: json)
        guard v == 1 else {
            throw NightlifeError.version("The engine sent display list version \(v); the app reads version 1.").logged
        }
    }

    public var sheetHeight: Int { totalHeight ?? max(1, pages) * page.h }
}

/// The shared command and shortcut registry (`nl_command_list`).
public struct CommandRegistry: Sendable {
    public struct Command: Decodable, Equatable, Sendable {
        public struct Chords: Decodable, Equatable, Sendable { public let apple: String? }
        public let id: String
        public let label: String
        public let shortcut: Chords?
    }

    private struct Payload: Decodable { let v: Int; let commands: [Command] }

    public let commands: [Command]
    private let byID: [String: Command]

    init(json: Data) throws {
        let payload = try decodePayload(Payload.self, from: json)
        guard payload.v == 1 else {
            throw NightlifeError.version("The engine sent command list version \(payload.v); the app reads version 1.").logged
        }
        commands = payload.commands
        byID = Dictionary(commands.map { ($0.id, $0) }, uniquingKeysWith: { first, _ in first })
    }

    public subscript(id: CommandID) -> Command? { byID[id.rawValue] }
}

/// The registry commands this shell implements.
public enum CommandID: String, CaseIterable, Sendable {
    case new = "file.new"
    case open = "file.open"
    case save = "file.save"
    case saveAs = "file.save_as"
    case close = "file.close"
    case undo = "edit.undo"
    case redo = "edit.redo"
    case bold = "format.bold"
    case italic = "format.italic"
    case underline = "format.underline"
}

/// A parsed registry chord such as `Cmd+Shift+S`.
public struct Shortcut: Equatable, Sendable {
    public let key: Character
    public let command: Bool
    public let shift: Bool
    public let option: Bool
    public let control: Bool

    public init?(_ chord: String) {
        var parts = chord.split(separator: "+", omittingEmptySubsequences: false).map(String.init)
        if chord.hasSuffix("++") { parts = parts.dropLast(2) + ["+"] }
        guard let last = parts.popLast(), last.count == 1, last != "-", let key = last.lowercased().first else { return nil }
        self.key = key
        let modifiers = Set(parts)
        guard modifiers.isSubset(of: ["Cmd", "Shift", "Option", "Alt", "Ctrl"]) else { return nil }
        command = modifiers.contains("Cmd")
        shift = modifiers.contains("Shift")
        option = modifiers.contains("Option") || modifiers.contains("Alt")
        control = modifiers.contains("Ctrl")
    }

    /// Apple's order: Control, Option, Shift, Command, key.
    public var display: String {
        (control ? "⌃" : "") + (option ? "⌥" : "") + (shift ? "⇧" : "") + (command ? "⌘" : "") + key.uppercased()
    }
}
