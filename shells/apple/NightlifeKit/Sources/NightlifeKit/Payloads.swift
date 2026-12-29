import Foundation

/// Fidelity report JSON (docs/BRIDGE.md).
public struct FidelityReport: Decodable, Equatable, Sendable {
    public struct Construct: Decodable, Equatable, Sendable {
        public let construct: String
        public let count: Int
        public let handling: String
        public let location: String

        public var handlingDescription: String {
            switch handling {
            case "preserved-verbatim": return "Kept unchanged in the file, not shown here"
            case "dropped-on-edit": return "Lost if the surrounding text is edited"
            case "not-rendered": return "Not shown here"
            case "placeholder-rendered": return "Shown as a placeholder, and kept when you save"
            default: return handling
            }
        }
    }

    public let format: String
    public let level: String
    public let preservedParts: [String]
    public let unsupported: [Construct]
    public let contentLoss: Bool

    public var bannerText: String {
        if contentLoss { return "Saving will remove parts of this document." }
        let placeholders = unsupported.filter { $0.handling == "placeholder-rendered" }.count
        if placeholders == 0 { return "Some of this document isn’t shown." }
        let kept = "Some content appears as a placeholder and is kept when you save."
        return placeholders == unsupported.count ? kept : kept + " Some isn’t shown."
    }

    enum CodingKeys: String, CodingKey {
        case format, level, unsupported
        case preservedParts = "preserved_parts"
        case contentLoss = "content_loss"
    }

    init(json: Data) throws { self = try JSONDecoder().decode(Self.self, from: json) }
}

/// Display list JSON v1, with the contract v1.1 additions. All lengths are integer milli-points.
public struct DisplayList: Decodable, Equatable, Sendable {
    public struct Page: Decodable, Equatable, Sendable {
        public let w: Int
        public let h: Int
        public let margin: Int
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
    public let lines: [Line]
    private let blocks: [Block]?
    /// In document order. Like a line's, a block's `y` is measured from the top of the first page.
    public var placeholders: [Block] { blocks ?? [] }

    public func rect(of block: Block) -> CGRect {
        CGRect(x: CGFloat(page.margin) / 1000, y: CGFloat(block.y) / 1000,
               width: CGFloat(page.w - 2 * page.margin) / 1000, height: CGFloat(block.h) / 1000)
    }

    init(json: Data) throws {
        self = try JSONDecoder().decode(Self.self, from: json)
        guard v == 1 else {
            throw NightlifeError.version("The engine sent display list version \(v); the app reads version 1.")
        }
    }

    public var sheetHeight: Int { max(1, pages) * page.h }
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
        let payload = try JSONDecoder().decode(Payload.self, from: json)
        guard payload.v == 1 else {
            throw NightlifeError.version("The engine sent command list version \(payload.v); the app reads version 1.")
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
