import CNightlifeCore
import Foundation
import os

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

/// What people see: a short title, and the core's own sentence about the failure. Messages the core
/// writes for developers, and trap records, go to the log only.
extension NightlifeError: LocalizedError {
    public var errorDescription: String? {
        switch self {
        case .format: return "This document can’t be opened."
        case .unsupported: return "This document isn’t supported."
        case .invalidUTF8: return "This text can’t be added."
        case .trap: return "This document stopped working."
        case .version: return "NightWord can’t continue."
        default: return "NightWord couldn’t do that."
        }
    }

    public var failureReason: String? {
        switch self {
        case .format(let sentence), .unsupported(let sentence), .internal(let sentence):
            return sentence.isEmpty ? String(cString: nl_status_text(status)) : sentence
        default: return String(cString: nl_status_text(status))
        }
    }

    private var status: Int32 {
        switch self {
        case .invalidHandle: return NL_E_INVALID_HANDLE
        case .invalidArgument: return NL_E_INVALID_ARG
        case .invalidUTF8: return NL_E_UTF8
        case .format: return NL_E_FORMAT
        case .unsupported: return NL_E_UNSUPPORTED
        case .transactionState: return NL_E_TXN_STATE
        case .range: return NL_E_RANGE
        case .version: return NL_E_VERSION
        case .thread: return NL_E_THREAD
        case .trap: return NL_E_TRAP
        case .internal: return NL_E_INTERNAL
        case .unknown(let status, _): return status
        }
    }

    /// The status or trap number and the engine's message, for the log.
    var logged: Self {
        log.error("\(String(describing: self).prefix { $0 != "(" }, privacy: .public): \(self.message, privacy: .private)")
        return self
    }
}

private let log = Logger(subsystem: "org.nightlife.nightword", category: "engine")

/// An edit the core refused, because the document or a paragraph would become too large. Nothing changed.
struct EditRefused: LocalizedError {
    let reason: NightlifeError
    var errorDescription: String? { "NightWord couldn’t make that change." }
    var failureReason: String? { reason.failureReason }
}

/// Reads one of the engine's JSON payloads. A payload the app can't read is an engine fault, not the user's.
func decodePayload<T: Decodable>(_ type: T.Type, from json: Data) throws -> T {
    do { return try JSONDecoder().decode(type, from: json) } catch {
        log.error("unreadable \(type): \(error, privacy: .private)")
        throw NightlifeError.internal("")
    }
}

/// One bridge context. The app makes one for each document, so a trap loses only the document it
/// happened in, and opening that again starts afresh. The contract is single-threaded per context, so the wrapper is confined to
/// the main actor and every call happens on the thread that created it.
@MainActor
public final class Core {
    public static let clientMajor: UInt32 = 1
    public static let clientMinor: UInt32 = 3

    let ctx: UInt64
    /// Set by the first trap, and by nothing else: after any other failure, NL_E_INTERNAL included, the
    /// context and its document stay valid. After a trap the only call still made is the context's own free.
    public private(set) var trap: NightlifeError?

    /// Read once, before anything can trap; 0, which no core reports, if this call itself trapped.
    public static let abiVersion: UInt32 = {
        let version = nl_abi_version()
        return blood_last_trap_code() == 0 ? version : 0
    }()

    public init() throws {
        var handle: UInt64 = 0
        let status = nl_ctx_new(Self.clientMajor, Self.clientMinor, &handle)
        let trap = blood_last_trap_code()
        if trap != 0 { throw NightlifeError.trap(code: trap, message: Self.trapMessage()).logged }
        guard status == 0 else {
            throw NightlifeError(
                status: status,
                message: "The engine reports ABI \(Self.abiVersion >> 16).\(Self.abiVersion & 0xffff); "
                    + "the app needs \(Self.clientMajor).\(Self.clientMinor).").logged
        }
        ctx = handle
    }

    deinit {
        // As for `Document`: the last reference can go away on any thread. Allowed after a trap too.
        let ctx = ctx
        DispatchQueue.main.async { _ = nl_ctx_free(ctx) }
    }

    // MARK: The checked helpers. Every call that uses a context goes through `call`.

    /// Makes one call and looks for a trap before anything else can run on this thread; the trap record is
    /// per thread, and the main actor keeps every call on the one that made the context.
    private func call(_ body: () -> Int32) throws -> Int32 {
        if let trap { throw trap }
        let status = body()
        let code = blood_last_trap_code()
        guard code == 0 else {
            let error = NightlifeError.trap(code: code, message: Self.trapMessage()).logged
            trap = error
            throw error
        }
        return status
    }

    func check(_ body: () -> Int32) throws {
        let status = try call(body)
        guard status == 0 else { throw NightlifeError(status: status, message: try lastError()).logged }
    }

    func bytes(_ body: (UnsafeMutablePointer<UInt64>) -> Int32) throws -> Data {
        var buffer: UInt64 = 0
        try check { body(&buffer) }
        let handle = buffer
        defer { _ = try? call { nl_buf_free(ctx, handle) } }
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

    /// The context's message for the last failure. Uses `call`, because `check` would come back here; it
    /// throws only if reading the message traps.
    private func lastError() throws -> String {
        var buffer: UInt64 = 0
        guard try call({ nl_ctx_last_error(ctx, &buffer) }) == 0, buffer != 0 else { return "" }
        let handle = buffer
        defer { _ = try? call { nl_buf_free(ctx, handle) } }
        var length: UInt64 = 0
        guard try call({ nl_buf_len(ctx, handle, &length) }) == 0, length > 0 else { return "" }
        var raw = [UInt8](repeating: 0, count: Int(length))
        guard try call({ nl_buf_copy(ctx, handle, &raw, raw.count) }) == 0 else { return "" }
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
        DispatchQueue.main.async { MainActor.assumeIsolated { try? core.check { nl_doc_close(core.ctx, handle) } } }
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

    public enum BoundaryKind: UInt32 { case grapheme = 1, word = 2, wordStart = 3, wordEnd = 4 }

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

    /// Only the lines and blocks that touch `y`. A `width` of 0 is the document's own page. The core keeps
    /// the layout for one width, so asking for another costs a full layout.
    public func layout(width: Int, y: Range<Int>) throws -> DisplayList {
        try DisplayList(json: core.bytes {
            nl_doc_layout_range(core.ctx, handle, UInt32(width), UInt64(y.lowerBound), UInt64(y.upperBound), $0)
        })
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
        } catch {
            try? core.check { nl_txn_abort(core.ctx, txn) }
            throw error
        }
        do {
            try core.check { nl_txn_commit(core.ctx, txn) }
        } catch let error as NightlifeError {
            // A refused commit has already undone and closed the transaction.
            if case .unsupported = error {} else { try? core.check { nl_txn_abort(core.ctx, txn) } }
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
