import NightlifeKit
import SwiftUI

@main
struct NightWordApp: App {
    @NSApplicationDelegateAdaptor private var delegate: AppDelegate
    @StateObject private var menu = MenuModel.shared

    init() {
        // The first NSDocumentController created becomes the shared one.
        _ = DocumentController()
    }

    var body: some Scene {
        Settings { ShortcutList() }
            .commands { DocumentCommands(menu: menu) }
    }
}

/// The engine context lives as long as the app.
@MainActor
enum Engine {
    static let core = Result { try Core() }
    static let registry: CommandRegistry? = try? core.get().commands()

    #if NL_FAKE_CORE
    static let isTestDouble = true
    #else
    static let isTestDouble = false
    #endif
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationDidFinishLaunching(_ notification: Notification) {
        if case .failure(let error) = Engine.core {
            NSAlert(error: error).runModal()
            return NSApp.terminate(nil)
        }
        // SwiftUI owns the delegate's launch handling, so an app without a document scene has to
        // ask for its first window. Restored or double-clicked documents arrive before this runs.
        DispatchQueue.main.async {
            if NSDocumentController.shared.documents.isEmpty { NSDocumentController.shared.newDocument(nil) }
        }
    }

    func application(_ application: NSApplication, open urls: [URL]) {
        for url in urls {
            NSDocumentController.shared.openDocument(withContentsOf: url, display: true) { _, _, error in
                if let error { NSApp.presentError(error) }
            }
        }
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows: Bool) -> Bool {
        if !hasVisibleWindows { NSDocumentController.shared.newDocument(nil) }
        return true
    }

    func applicationSupportsSecureRestorableState(_ app: NSApplication) -> Bool { true }
}

final class DocumentController: NSDocumentController {
    override func noteNewRecentDocumentURL(_ url: URL) {
        super.noteNewRecentDocumentURL(url)
        MenuModel.shared.recents = recentDocumentURLs
    }

    override func clearRecentDocuments(_ sender: Any?) {
        super.clearRecentDocuments(sender)
        MenuModel.shared.recents = recentDocumentURLs
    }
}

/// What the menu bar shows: the main window's document and the recent files.
@MainActor
final class MenuModel: ObservableObject {
    static let shared = MenuModel()

    @Published private(set) var document: WordDocument?
    @Published var recents: [URL] = []
    private var observers: [Any] = []
    private var editorChanges: Any?

    private init() {
        for name in [NSWindow.didBecomeMainNotification, NSWindow.didResignMainNotification, NSWindow.willCloseNotification] {
            observers.append(NotificationCenter.default.addObserver(forName: name, object: nil, queue: .main) { _ in
                DispatchQueue.main.async { MainActor.assumeIsolated { MenuModel.shared.update() } }
            })
        }
    }

    func update() {
        document = NSApp.mainWindow?.windowController?.document as? WordDocument
        recents = NSDocumentController.shared.recentDocumentURLs
        editorChanges = document?.editor.objectWillChange.sink { [weak self] in
            DispatchQueue.main.async { self?.objectWillChange.send() }
        }
    }
}

struct DocumentCommands: Commands {
    @ObservedObject var menu: MenuModel

    var body: some Commands {
        CommandGroup(replacing: .newItem) {
            item(.new) { NSDocumentController.shared.newDocument(nil) }
            item(.open, suffix: "…") { NSDocumentController.shared.openDocument(nil) }
            Menu("Open Recent") {
                ForEach(menu.recents, id: \.self) { url in
                    Button(url.lastPathComponent) {
                        NSDocumentController.shared.openDocument(withContentsOf: url, display: true) { _, _, error in
                            if let error { NSApp.presentError(error) }
                        }
                    }
                }
                Divider()
                Button("Clear Menu") { NSDocumentController.shared.clearRecentDocuments(nil) }.disabled(menu.recents.isEmpty)
            }
        }
        CommandGroup(replacing: .saveItem) {
            Button("Close") { NSApp.keyWindow?.performClose(nil) }.keyboardShortcut("w")
            item(.save) { menu.document?.save(nil) }.disabled(menu.document == nil)
            item(.saveAs, suffix: "…") { menu.document?.saveAs(nil) }.disabled(menu.document == nil)
            Divider()
            Button("Info") { menu.document?.showInfo() }.disabled(menu.document == nil)
        }
        CommandGroup(replacing: .undoRedo) {
            item(.undo) { menu.document?.editor.undo() }.disabled(menu.document?.editor.canUndo != true)
            item(.redo) { menu.document?.editor.redo() }.disabled(menu.document?.editor.canRedo != true)
        }
        CommandMenu("Format") {
            ForEach(CommandID.formats, id: \.self) { id in
                Toggle(title(id), isOn: Binding(
                    get: { id.format.map { menu.document?.editor.format.contains($0) ?? false } ?? false },
                    set: { _ in if let editor = menu.document?.editor { runEditorCommand(id, on: editor) } }))
                    .keyboardShortcut(Engine.registry?.shortcut(id))
                    .disabled(menu.document == nil)
            }
        }
    }

    private func title(_ id: CommandID) -> String { Engine.registry?.label(id) ?? id.rawValue }

    private func item(_ id: CommandID, suffix: String = "", action: @escaping () -> Void) -> some View {
        Button(title(id) + suffix, action: action).keyboardShortcut(Engine.registry?.shortcut(id))
    }
}

/// Settings: the shortcuts in the engine's shared registry, read-only in this version.
struct ShortcutList: View {
    var body: some View {
        Form {
            Section("Keyboard shortcuts") {
                ForEach(CommandID.allCases, id: \.self) { id in
                    if let registry = Engine.registry, let shortcut = registry.shortcut(id) {
                        LabeledContent(registry.label(id), value: shortcut.display)
                    }
                }
            }
            LabeledContent("Engine interface", value: "\(Core.abiVersion >> 16).\(Core.abiVersion & 0xffff)")
        }
        .formStyle(.grouped)
        .frame(width: 380, height: 440)
    }
}
