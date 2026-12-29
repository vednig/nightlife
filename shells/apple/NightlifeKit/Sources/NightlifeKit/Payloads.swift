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
            default: return handling
            }
        }
    }

    public let format: String
    public let level: String
    public let preservedParts: [String]
    public let unsupported: [Construct]
    public let contentLoss: Bool

    enum CodingKeys: String, CodingKey {
        case format, level, unsupported
        case preservedParts = "preserved_parts"
        case contentLoss = "content_loss"
    }

    init(json: Data) throws { self = try JSONDecoder().decode(Self.self, from: json) }
}

/// Display list JSON v1. All lengths are integer milli-points.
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

        /// Caret stops of this run: byte offset in the paragraph and x, in order, ends included.
        /// Stops that fall inside a grapheme cluster are left out.
        public var caretStops: [(byte: Int, x: Int)] {
            var stops: [(Int, Int)] = [(byteStart, x)]
            var byte = byteStart, position = x, scalar = 0
            for character in text {
                for unicode in character.unicodeScalars {
                    byte += UTF8.width(unicode)
                    if scalar < advances.count { position += advances[scalar] }
                    scalar += 1
                }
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

    public let v: Int
    public let page: Page
    public let lines: [Line]

    init(json: Data) throws {
        self = try JSONDecoder().decode(Self.self, from: json)
        guard v == 1 else {
            throw NightlifeError.version("The engine sent display list version \(v); the app reads version 1.")
        }
    }

    /// Height of the drawn sheet: at least a page, and always enough for the last line plus margin.
    public var sheetHeight: Int { max(page.h, (lines.last.map { $0.y + $0.h } ?? 0) + page.margin) }
}

/// The shared command and shortcut registry (`nl_command_list`).
public struct CommandRegistry: Sendable {
    public struct Command: Sendable, Equatable {
        public let id: String
        public let label: String
        public let shortcutMac: String
    }

    public let commands: [Command]
    private let byID: [String: Command]

    /// Accepts either a bare array or an object with a `commands` array, and `id` or `command_id`
    /// as the key: BRIDGE.md only says "JSON (subset of commands.tsv)".
    init(json: Data) throws {
        let root = try JSONSerialization.jsonObject(with: json)
        let rows = (root as? [[String: Any]]) ?? ((root as? [String: Any])?["commands"] as? [[String: Any]])
        guard let rows else { throw NightlifeError.internal("The command registry isn’t in a known shape.") }
        commands = rows.compactMap { row in
            guard let id = (row["command_id"] ?? row["id"]) as? String else { return nil }
            return Command(id: id, label: row["label"] as? String ?? id, shortcutMac: row["shortcut_mac"] as? String ?? "-")
        }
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
