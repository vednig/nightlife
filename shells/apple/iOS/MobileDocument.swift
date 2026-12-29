import NightlifeKit
import SwiftUI
import UniformTypeIdentifiers

/// The open document on iPhone and iPad: file access, dirty state, prompts. Saving is explicit, not
/// automatic, so a file is never rewritten without the content-loss warning.
@MainActor
final class MobileDocument: ObservableObject {
    enum Picker: Identifiable { case open, export(URL); var id: Int { if case .open = self { 0 } else { 1 } } }
    enum Next { case new, open(URL?) }

    static let docx = UTType("org.openxmlformats.wordprocessingml.document")!

    @Published private(set) var editor: EditorController?
    @Published private(set) var url: URL?
    @Published private(set) var isEdited = false
    /// The view the user chose; until then it follows the width of the screen.
    @Published var pageMode: PageMode?
    @Published var picker: Picker?
    @Published var error: AlertText?
    @Published var showsInfo = false
    @Published var bannerDismissed = false
    /// Waits for an answer to "save changes first?".
    @Published var pendingNext: Next?
    /// Waits for an answer to the content-loss warning; true means Save As.
    @Published var pendingLoss: Bool?

    struct AlertText: Identifiable { let id = UUID(); let title: String; let message: String }

    private var acceptedLoss = false
    /// Opened from the draft: unsaved, although the core sees no change since it was opened.
    private var recovered = false
    /// What to do once a save the user asked for has finished.
    private var afterSave: Next?

    var name: String { url?.lastPathComponent ?? "Untitled" }

    private static var draft: URL {
        URL.applicationSupportDirectory.appending(path: "Draft.docx")
    }

    init() {
        if ProcessInfo.processInfo.arguments.contains("-NLDiscardDraft") { try? FileManager.default.removeItem(at: Self.draft) }
        do {
            if let data = try? Data(contentsOf: Self.draft), let editor = try? EditorController(document: Core().openDocx(data)) {
                show(editor, url: nil)
                isEdited = true
                recovered = true
            } else {
                show(try EditorController(document: Core().newDocument()), url: nil)
            }
        } catch { report(error) }
    }

    private func show(_ next: EditorController, url: URL?) {
        try? editor?.document.close()
        next.onChange = { [weak self] _ in
            guard let self else { return }
            // The core compares content, so undoing back to the saved text is clean again.
            let edited = self.recovered || (try? next.document.isDirty()) ?? true
            if edited != self.isEdited { self.isEdited = edited }
        }
        next.onError = { [weak self] in self?.report($0) }
        editor = next
        self.url = url
        isEdited = false
        recovered = false
        acceptedLoss = false
        bannerDismissed = false
    }

    func report(_ error: Error) {
        let localized = error as? LocalizedError
        self.error = AlertText(title: error.localizedDescription, message: localized?.failureReason ?? "")
    }

    // MARK: Commands

    func run(_ id: CommandID) {
        switch id {
        case .new: request(.new)
        case .open: request(.open(nil))
        case .save: save()
        case .saveAs: save(asCopy: true)
        case .close: request(.new)
        default: if let editor { runEditorCommand(id, on: editor) }
        }
    }

    func requestOpen(_ url: URL) { request(.open(url)) }

    private func request(_ next: Next) {
        if isEdited { pendingNext = next } else { proceed(next) }
    }

    func saveThenProceed() {
        afterSave = pendingNext
        pendingNext = nil
        save()
    }

    func discardAndProceed() {
        guard let next = pendingNext else { return }
        pendingNext = nil
        isEdited = false
        proceed(next)
    }

    private func proceed(_ next: Next) {
        switch next {
        case .new:
            do { show(try EditorController(document: Core().newDocument()), url: nil) } catch { report(error) }
        case .open(nil): picker = .open
        case .open(let url?): open(url)
        }
    }

    // MARK: Files

    func open(_ url: URL) {
        do {
            let data = try Self.access(url) { try Data(contentsOf: $0) }
            show(try EditorController(document: Core().openDocx(data)), url: url)
        } catch { report(error) }
    }

    func save(asCopy: Bool = false) {
        guard let editor else { return }
        if editor.report.contentLoss, !acceptedLoss {
            pendingLoss = asCopy
            return
        }
        // The editor has shown why; saving without the word would hide that it is missing.
        guard editor.commitMarked() else { return }
        do {
            let data = try editor.document.saveDocx()
            guard let url, !asCopy else {
                // The export picker moves this file to where the user chooses.
                let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
                try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
                let file = folder.appending(path: self.url?.lastPathComponent ?? "Untitled.docx")
                try data.write(to: file)
                picker = .export(file)
                return
            }
            try Self.replace(url, with: data)
            saved(to: url)
        } catch {
            afterSave = nil
            report(error)
        }
    }

    func acceptLoss() {
        guard let asCopy = pendingLoss else { return }
        pendingLoss = nil
        acceptedLoss = true
        save(asCopy: asCopy)
    }

    func cancelLoss() { pendingLoss = nil; afterSave = nil }

    private func saved(to url: URL) {
        do { try editor?.document.markSaved() } catch { report(error) }
        self.url = url
        isEdited = false
        recovered = false
        try? FileManager.default.removeItem(at: Self.draft)
        if let next = afterSave {
            afterSave = nil
            proceed(next)
        }
    }

    func picked(_ urls: [URL]) {
        let finished = picker
        picker = nil
        guard let url = urls.first else { afterSave = nil; return }
        if case .export = finished { saved(to: url) } else { open(url) }
    }

    private static func access<T>(_ url: URL, _ body: (URL) throws -> T) throws -> T {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        var coordination: NSError?
        var result: Result<T, Error>?
        NSFileCoordinator().coordinate(readingItemAt: url, options: [], error: &coordination) { url in result = Result { try body(url) } }
        if let coordination { throw coordination }
        return try result!.get()
    }

    /// Writes beside the target, then swaps the two, under file coordination.
    private static func replace(_ url: URL, with data: Data) throws {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        var coordination: NSError?
        var failure: Error?
        NSFileCoordinator().coordinate(writingItemAt: url, options: .forReplacing, error: &coordination) { url in
            do {
                let folder = try FileManager.default.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: url, create: true)
                defer { try? FileManager.default.removeItem(at: folder) }
                let fresh = folder.appending(path: url.lastPathComponent)
                try data.write(to: fresh)
                _ = try FileManager.default.replaceItemAt(url, withItemAt: fresh)
            } catch { failure = error }
        }
        if let error = coordination ?? failure { throw error }
    }

    /// iOS can end the app in the background without asking, so unsaved work is kept in the app's own
    /// storage and offered back, as an untitled document, at the next launch.
    func keepDraft() {
        do {
            guard isEdited, let editor else { return try removeDraft() }
            editor.commitMarked(retry: false) // if refused, the draft keeps everything else
            try FileManager.default.createDirectory(at: .applicationSupportDirectory, withIntermediateDirectories: true)
            try editor.document.saveDocx().write(to: Self.draft, options: .atomic)
        } catch { report(error) }
    }

    private func removeDraft() throws {
        if FileManager.default.fileExists(atPath: Self.draft.path) { try FileManager.default.removeItem(at: Self.draft) }
    }
}
