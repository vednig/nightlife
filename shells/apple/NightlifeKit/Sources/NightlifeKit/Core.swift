import CNightlifeCore
import Foundation

/// A failed bridge call. Built from the status code, or from the Blood trap record when the call
/// trapped (a trapped export returns 0, so the status alone cannot be trusted).
public enum NightlifeError: Error, Equatable {
    case invalidHandle(String)
    case invalidArgument(String)
    case invalidUTF8(String)
    case format(String)
    case unsupported(String)
    case transactionState(String)
    case range(String)
    case version(String)
    case thread(String)
    case trap(code: Int32, message: String)
    case `internal`(String)
    case unknown(status: Int32, message: String)

    init(status: Int32, message: String) {
        switch status {
        case 1: self = .invalidHandle(message)
        case 2: self = .invalidArgument(message)
        case 3: self = .invalidUTF8(message)
        case 4: self = .format(message)
        case 5: self = .unsupported(message)
        case 6: self = .transactionState(message)
        case 7: self = .range(message)
        case 8: self = .version(message)
        case 9: self = .thread(message)
        case 10: self = .trap(code: 0, message: message)
        case 11: self = .internal(message)
        default: self = .unknown(status: status, message: message)
        }
    }

    public var message: String {
        switch self {
        case .invalidHandle(let m), .invalidArgument(let m), .invalidUTF8(let m), .format(let m),
             .unsupported(let m), .transactionState(let m), .range(let m), .version(let m),
             .thread(let m), .internal(let m):
            return m
        case .trap(_, let m), .unknown(_, let m):
            return m
        }
    }
}

extension NightlifeError: LocalizedError {
    public var errorDescription: String? {
        switch self {
        case .format: return "The document can’t be read."
        case .unsupported: return "This kind of document isn’t supported."
        case .trap: return "The document engine stopped while handling the request."
        case .version: return "The document engine doesn’t match this version of the app."
        default: return "The document engine reported a problem."
        }
    }

    public var failureReason: String? { message.isEmpty ? nil : message }

    public var recoverySuggestion: String? { failureReason }
}

/// One bridge context. The contract is single-threaded per context, so the wrapper is confined to
/// the main actor and every call happens on the thread that created it.
@MainActor
public final class Core {
    public static let clientMajor: UInt32 = 1
    public static let clientMinor: UInt32 = 1

    let ctx: UInt64

    /// False when built against the fallback transcription of the contract (see shim.h).
    public static let usesNormativeHeader = NL_APPLE_NORMATIVE_HEADER == 1
    public static var abiVersion: UInt32 { nl_abi_version() }

    public init() throws {
        var handle: UInt64 = 0
        let status = nl_ctx_new(Self.clientMajor, Self.clientMinor, &handle)
        let trap = blood_last_trap_code()
        if trap != 0 { throw NightlifeError.trap(code: trap, message: Self.trapMessage()) }
        guard status == 0 else {
            throw NightlifeError(
                status: status,
                message: "The engine reports ABI \(Self.abiVersion >> 16).\(Self.abiVersion & 0xffff); "
                    + "the app needs \(Self.clientMajor).\(Self.clientMinor).")
        }
        ctx = handle
    }

    /// Frees the context and everything it owns. The app keeps one context for its lifetime;
    /// tests call this to check handle hygiene.
    public func shutdown() throws { try check { nl_ctx_free(ctx) } }

    // MARK: The checked helper — every bridge call in the app goes through here.

    func check(_ body: () -> Int32) throws {
        let status = body()
        let trap = blood_last_trap_code()
        if trap != 0 { throw NightlifeError.trap(code: trap, message: Self.trapMessage()) }
        guard status == 0 else { throw NightlifeError(status: status, message: lastError()) }
    }

    func bytes(_ body: (UnsafeMutablePointer<UInt64>) -> Int32) throws -> Data {
        var buffer: UInt64 = 0
        try check { body(&buffer) }
        let handle = buffer
        defer { try? check { nl_buf_free(ctx, handle) } }
        var length: UInt64 = 0
        try check { nl_buf_len(ctx, handle, &length) }
        guard length > 0 else { return Data() }
        var data = Data(count: Int(length))
        try check {
            data.withUnsafeMutableBytes { raw in
                nl_buf_copy(ctx, handle, raw.bindMemory(to: UInt8.self).baseAddress, raw.count)
            }
        }
        return data
    }

    func string(_ body: (UnsafeMutablePointer<UInt64>) -> Int32) throws -> String {
        String(decoding: try bytes(body), as: UTF8.self)
    }

    private static func trapMessage() -> String {
        blood_last_trap_msg().map { String(cString: $0) } ?? ""
    }

    /// Reads the context's message without going through `check`, which would recurse on failure.
    private func lastError() -> String {
        var buffer: UInt64 = 0
        guard nl_ctx_last_error(ctx, &buffer) == 0, blood_last_trap_code() == 0, buffer != 0 else { return "" }
        defer { _ = nl_buf_free(ctx, buffer) }
        var length: UInt64 = 0
        guard nl_buf_len(ctx, buffer, &length) == 0, length > 0 else { return "" }
        var raw = [UInt8](repeating: 0, count: Int(length))
        guard nl_buf_copy(ctx, buffer, &raw, raw.count) == 0 else { return "" }
        return String(decoding: raw, as: UTF8.self)
    }

    // MARK: Context-level operations

    public func newDocument() throws -> Document {
        var doc: UInt64 = 0
        try check { nl_doc_new(ctx, &doc) }
        return Document(core: self, handle: doc)
    }

    public func openDocx(_ data: Data) throws -> Document {
        var doc: UInt64 = 0
        try check {
            data.withUnsafeBytes { raw in
                nl_doc_open_docx(ctx, raw.bindMemory(to: UInt8.self).baseAddress, raw.count, &doc)
            }
        }
        return Document(core: self, handle: doc)
    }

    public func commands() throws -> CommandRegistry {
        try CommandRegistry(json: bytes { nl_command_list(ctx, $0) })
    }
}

/// An open document handle.
@MainActor
public final class Document {
    let core: Core
    let handle: UInt64
    public private(set) var isClosed = false

    init(core: Core, handle: UInt64) {
        self.core = core
        self.handle = handle
    }

    deinit {
        // The last reference can go away on any thread; the handle must be freed on the context's.
        guard !isClosed else { return }
        let core = core, handle = handle
        DispatchQueue.main.async { MainActor.assumeIsolated { _ = nl_doc_close(core.ctx, handle) } }
    }

    public func close() throws {
        guard !isClosed else { return }
        try core.check { nl_doc_close(core.ctx, handle) }
        isClosed = true
    }

    /// The document as DOCX bytes. It stays dirty until `markSaved`.
    public func saveDocx() throws -> Data { try core.bytes { nl_doc_save_docx(core.ctx, handle, $0) } }

    /// Call once the bytes from the latest `saveDocx` are safely in the user's file, and only then.
    public func markSaved() throws { try core.check { nl_doc_mark_saved(core.ctx, handle) } }

    public enum BoundaryKind: UInt32 { case grapheme = 1, word = 2 }

    /// The next or previous boundary in a paragraph; at the paragraph's end it returns the same offset.
    public func boundary(_ kind: BoundaryKind, paragraph: Int, byteOffset: Int, forward: Bool) throws -> Int {
        var result: UInt64 = 0
        try core.check {
            nl_doc_boundary(core.ctx, handle, UInt64(paragraph), UInt64(byteOffset), kind.rawValue,
                            UInt32(forward ? NL_DIR_NEXT : NL_DIR_PREV), &result)
        }
        return Int(result)
    }

    public func paragraphCount() throws -> Int {
        var count: UInt64 = 0
        try core.check { nl_doc_paragraph_count(core.ctx, handle, &count) }
        return Int(count)
    }

    public func paragraphText(_ index: Int) throws -> String {
        try core.string { nl_doc_paragraph_text(core.ctx, handle, UInt64(index), $0) }
    }

    public func fidelityReport() throws -> FidelityReport {
        try FidelityReport(json: core.bytes { nl_doc_fidelity_report(core.ctx, handle, $0) })
    }

    public func isDirty() throws -> Bool {
        var dirty: UInt32 = 0
        try core.check { nl_doc_is_dirty(core.ctx, handle, &dirty) }
        return dirty != 0
    }

    public func layout(widthMilliPoints: Int) throws -> DisplayList {
        try DisplayList(json: core.bytes { nl_doc_layout(core.ctx, handle, UInt32(widthMilliPoints), $0) })
    }

    public func undo() throws -> Bool {
        var did: UInt32 = 0
        try core.check { nl_doc_undo(core.ctx, handle, &did) }
        return did != 0
    }

    public func redo() throws -> Bool {
        var did: UInt32 = 0
        try core.check { nl_doc_redo(core.ctx, handle, &did) }
        return did != 0
    }

    /// Runs `body` in one bridge transaction: commit on success, abort if anything throws.
    public func transaction(_ body: (Transaction) throws -> Void) throws {
        var txn: UInt64 = 0
        try core.check { nl_txn_begin(core.ctx, handle, &txn) }
        do {
            try body(Transaction(core: core, handle: txn))
            try core.check { nl_txn_commit(core.ctx, txn) }
        } catch {
            try? core.check { nl_txn_abort(core.ctx, txn) }
            throw error
        }
    }
}

public struct TextFormat: OptionSet, Sendable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }
    public static let bold = TextFormat(rawValue: 1)
    public static let italic = TextFormat(rawValue: 2)
    public static let underline = TextFormat(rawValue: 4)
}

/// An open transaction. Only valid inside `Document.transaction`.
@MainActor
public struct Transaction {
    let core: Core
    let handle: UInt64

    public func insert(_ text: String, paragraph: Int, byteOffset: Int) throws {
        var text = text
        try text.withUTF8 { utf8 in
            try core.check {
                nl_txn_insert_text(core.ctx, handle, UInt64(paragraph), UInt64(byteOffset), utf8.baseAddress, utf8.count)
            }
        }
    }

    public func delete(paragraph: Int, byteOffset: Int, byteCount: Int) throws {
        try core.check {
            nl_txn_delete_text(core.ctx, handle, UInt64(paragraph), UInt64(byteOffset), UInt64(byteCount))
        }
    }

    public func setFormat(paragraph: Int, byteOffset: Int, byteCount: Int, mask: TextFormat, values: TextFormat) throws {
        try core.check {
            nl_txn_set_format(core.ctx, handle, UInt64(paragraph), UInt64(byteOffset), UInt64(byteCount),
                              mask.rawValue, values.rawValue)
        }
    }
}
