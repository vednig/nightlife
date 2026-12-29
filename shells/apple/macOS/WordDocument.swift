import Combine
import NightlifeKit
import SwiftUI

/// The platform document. NSDocument supplies atomic safe-saves, the proxy icon, Open Recent, the
/// edited dot and the close prompt; the bytes come from and go to the engine.
///
/// Autosave-in-place stays off on purpose: it would write over the user's file without the
/// content-loss warning, and it would replace Save As with Duplicate.
@objc(WordDocument)
final class WordDocument: NSDocument {
    private(set) var editor: EditorController!
    private var acceptedLoss = false

    override class var autosavesInPlace: Bool { false }

    override init() {
        super.init()
        hasUndoManager = false // the engine owns history
    }

    convenience init(type typeName: String) throws {
        self.init()
        fileType = typeName
        try MainActor.assumeIsolated { attach(try EditorController(document: Core().newDocument())) }
    }

    override func read(from data: Data, ofType typeName: String) throws {
        try MainActor.assumeIsolated {
            attach(try EditorController(document: Core().openDocx(data)))
            acceptedLoss = false
            // Revert To Saved reads into a document that already has a window.
            windowControllers.compactMap { $0 as? DocumentWindowController }.forEach { $0.show(self) }
        }
    }

    override func data(ofType typeName: String) throws -> Data {
        try MainActor.assumeIsolated {
            // The editor has shown why; saving without the word would hide that it is missing.
            guard editor.commitMarked() else { throw CocoaError(.userCancelled) }
            return try editor.document.saveDocx()
        }
    }

    @MainActor
    private func attach(_ editor: EditorController) {
        self.editor = editor
        editor.onChange = { [weak self] kind in
            switch kind {
            case .edit: self?.updateChangeCount(.changeDone)
            case .undo: self?.updateChangeCount(.changeUndone)
            case .redo: self?.updateChangeCount(.changeRedone)
            }
        }
        editor.onError = { [weak self] error in self?.present(error) }
    }

    private func present(_ error: Error) {
        // AppKit adds the reason itself when opening or saving fails, but not to errors shown directly.
        let error = NSError(domain: "org.nightlife.nightword", code: 0, userInfo: [
            NSLocalizedDescriptionKey: error.localizedDescription,
            NSLocalizedRecoverySuggestionErrorKey: (error as NSError).localizedFailureReason ?? "",
        ])
        if let window = windowForSheet {
            presentError(error, modalFor: window, delegate: nil, didPresent: nil, contextInfo: nil)
        } else { presentError(error) }
    }

    override func makeWindowControllers() {
        let controller = DocumentWindowController()
        addWindowController(controller)
        controller.show(self)
    }

    override func close() {
        super.close()
        try? editor?.document.close()
    }

    // MARK: Content-loss warning

    override func save(withDelegate delegate: Any?, didSave didSaveSelector: Selector?, contextInfo: UnsafeMutableRawPointer?) {
        confirmLoss { [self] go in
            if go { return saveConfirmed(delegate, didSaveSelector, contextInfo) }
            // Closing waits for this callback; without it the window could never close.
            guard let target = delegate as? NSObject, let didSaveSelector else { return }
            typealias Callback = @convention(c) (NSObject, Selector, NSDocument, Bool, UnsafeMutableRawPointer?) -> Void
            unsafeBitCast(target.method(for: didSaveSelector), to: Callback.self)(target, didSaveSelector, self, false, contextInfo)
        }
    }

    private func saveConfirmed(_ delegate: Any?, _ didSave: Selector?, _ contextInfo: UnsafeMutableRawPointer?) {
        super.save(withDelegate: delegate, didSave: didSave, contextInfo: contextInfo)
    }

    /// The engine keeps the document dirty until the file itself is written.
    override func save(to url: URL, ofType typeName: String, for operation: NSDocument.SaveOperationType,
                       completionHandler: @escaping (Error?) -> Void) {
        super.save(to: url, ofType: typeName, for: operation) { [self] error in
            if error == nil, operation == .saveOperation || operation == .saveAsOperation {
                MainActor.assumeIsolated { do { try editor.document.markSaved() } catch { present(error) } }
            }
            completionHandler(error)
        }
    }

    override func saveAs(_ sender: Any?) { confirmLoss { if $0 { super.saveAs(sender) } } }

    private func confirmLoss(_ then: @escaping (Bool) -> Void) {
        guard editor.report.contentLoss, !acceptedLoss, let window = windowForSheet else { return then(true) }
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = "Saving will remove content from this document"
        alert.informativeText = editor.report.lossWarning
        alert.addButton(withTitle: "Cancel")
        alert.addButton(withTitle: "Save Anyway").hasDestructiveAction = true
        alert.beginSheetModal(for: window) { [self] response in
            acceptedLoss = response == .alertSecondButtonReturn
            then(acceptedLoss)
        }
    }

    // MARK: Commands

    func run(_ id: CommandID) {
        switch id {
        case .new: NSDocumentController.shared.newDocument(nil)
        case .open: NSDocumentController.shared.openDocument(nil)
        case .save: save(nil)
        case .saveAs: saveAs(nil)
        case .close: windowForSheet?.performClose(nil)
        default: runEditorCommand(id, on: editor)
        }
    }

    func showInfo() { (windowControllers.first as? DocumentWindowController)?.state.showsInfo = true }
}

/// Resolves the registry's shortcuts before the menu bar sees them. SwiftUI refreshes menu items only
/// when a menu opens, so until then a key equivalent would meet whatever state the item last had.
final class DocumentWindow: NSWindow {
    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        guard event.type == .keyDown, attachedSheet == nil, let document = windowController?.document as? WordDocument,
              let id = CommandID.allCases.first(where: { Engine.registry?.shortcut($0)?.matches(event) ?? false })
        else { return super.performKeyEquivalent(with: event) }
        document.run(id)
        return true
    }
}

private extension Shortcut {
    func matches(_ event: NSEvent) -> Bool {
        let flags = event.modifierFlags.intersection([.command, .shift, .option, .control])
        guard flags.contains(.command) == command, flags.contains(.shift) == shift,
              flags.contains(.option) == option, flags.contains(.control) == control else { return false }
        // The second form gives the Latin letter on keyboards such as Russian or Greek.
        return [event.charactersIgnoringModifiers, event.characters(byApplyingModifiers: .command)]
            .contains { $0?.lowercased() == String(key) }
    }
}

final class WindowState: ObservableObject {
    @Published var showsInfo = false
    @Published var bannerDismissed = false
}

final class DocumentWindowController: NSWindowController, NSToolbarDelegate {
    private(set) var state = WindowState()
    private weak var formatGroup: NSToolbarItemGroup?
    private var subscriptions: Set<AnyCancellable> = []
    private var editor: EditorController? { (document as? WordDocument)?.editor }

    private static let undoItem = NSToolbarItem.Identifier(CommandID.undo.rawValue)
    private static let redoItem = NSToolbarItem.Identifier(CommandID.redo.rawValue)
    private static let formatItem = NSToolbarItem.Identifier("format")

    convenience init() {
        let window = DocumentWindow(contentRect: NSRect(x: 0, y: 0, width: 860, height: 760),
                                    styleMask: [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView],
                                    backing: .buffered, defer: true)
        window.minSize = NSSize(width: 460, height: 360)
        window.toolbarStyle = .unified
        window.tabbingMode = .automatic
        window.isRestorable = true
        self.init(window: window)
        shouldCascadeWindows = true
        window.center()
    }

    func show(_ document: WordDocument) {
        state = WindowState()
        guard let window, let editor = document.editor, let registry = Engine.registry else { return }
        let size = window.contentLayoutRect.size
        window.contentViewController = NSHostingController(rootView: DocumentView(document: document, editor: editor, registry: registry, state: state))
        window.setContentSize(NSSize(width: max(size.width, 460), height: max(size.height, 360)))

        // The hosting controller resets the subtitle when it is installed.
        if Engine.isTestDouble { window.subtitle = "TEST CORE, not the product engine" }

        let toolbar = NSToolbar(identifier: "document")
        toolbar.delegate = self
        toolbar.displayMode = .iconOnly
        window.toolbar = toolbar

        subscriptions.removeAll()
        editor.$format.sink { [weak self] format in
            for (index, id) in CommandID.formats.enumerated() {
                self?.formatGroup?.setSelected(id.format.map(format.contains) ?? false, at: index)
            }
        }.store(in: &subscriptions)
        editor.objectWillChange.sink { [weak window] in
            DispatchQueue.main.async { window?.toolbar?.validateVisibleItems() }
        }.store(in: &subscriptions)
    }

    // MARK: Toolbar

    func toolbarDefaultItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
        [Self.undoItem, Self.redoItem, .flexibleSpace, Self.formatItem]
    }

    func toolbarAllowedItemIdentifiers(_ toolbar: NSToolbar) -> [NSToolbarItem.Identifier] {
        toolbarDefaultItemIdentifiers(toolbar) + [.space]
    }

    func toolbar(_ toolbar: NSToolbar, itemForItemIdentifier identifier: NSToolbarItem.Identifier,
                 willBeInsertedIntoToolbar flag: Bool) -> NSToolbarItem? {
        guard let registry = Engine.registry else { return nil }
        func image(_ id: CommandID) -> NSImage {
            NSImage(systemSymbolName: id.symbol, accessibilityDescription: registry.label(id)) ?? NSImage()
        }
        if identifier == Self.formatItem {
            let group = NSToolbarItemGroup(itemIdentifier: identifier, images: CommandID.formats.map(image), selectionMode: .selectAny,
                                           labels: CommandID.formats.map(registry.label), target: self, action: #selector(formatChanged))
            group.label = "Font"
            for (item, id) in zip(group.subitems, CommandID.formats) { item.toolTip = registry.hint(id) }
            formatGroup = group
            return group
        }
        let id: CommandID = identifier == Self.undoItem ? .undo : .redo
        let item = NSToolbarItem(itemIdentifier: identifier)
        item.image = image(id)
        item.label = registry.label(id)
        item.toolTip = registry.hint(id)
        item.isBordered = true
        item.target = self
        item.action = id == .undo ? #selector(undoClicked) : #selector(redoClicked)
        return item
    }

    @objc private func undoClicked() { editor?.undo() }
    @objc private func redoClicked() { editor?.redo() }

    @objc private func formatChanged(_ group: NSToolbarItemGroup) {
        guard let editor else { return }
        for (index, id) in CommandID.formats.enumerated() {
            guard let format = id.format, group.isSelected(at: index) != editor.format.contains(format) else { continue }
            editor.toggle(format)
        }
    }
}

extension DocumentWindowController: NSToolbarItemValidation {
    func validateToolbarItem(_ item: NSToolbarItem) -> Bool {
        switch item.itemIdentifier {
        case Self.undoItem: return editor?.canUndo ?? false
        case Self.redoItem: return editor?.canRedo ?? false
        default: return true
        }
    }
}

struct DocumentView: View {
    let document: WordDocument
    @ObservedObject var editor: EditorController
    let registry: CommandRegistry
    @ObservedObject var state: WindowState

    var body: some View {
        VStack(spacing: 0) {
            RibbonView(editor: editor, registry: registry, perform: document.run) { state.showsInfo = true }
            if Engine.isTestDouble { Text("TEST CORE, not the product engine").padding(4) }
            if !editor.report.unsupported.isEmpty, !state.bannerDismissed {
                FidelityBanner(report: editor.report) { state.showsInfo = true } dismiss: { state.bannerDismissed = true }
            }
            CanvasRepresentable(editor: editor)
        }
        .sheet(isPresented: $state.showsInfo) {
            InfoView(name: document.displayName, report: editor.report) { state.showsInfo = false }
                .frame(width: 460, height: 420)
        }
    }
}
