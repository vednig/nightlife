import NightlifeKit
import SwiftUI

struct RootView: View {
    @ObservedObject var model: MobileDocument

    var body: some View {
        NavigationStack {
            if let editor = model.editor, let registry = Engine.registry {
                DocumentScreen(model: model, editor: editor, registry: registry)
                    .id(ObjectIdentifier(editor))
            } else {
                ContentUnavailableView("NightWord can’t start", systemImage: "exclamationmark.triangle",
                                       description: Text("The document engine didn’t load."))
            }
        }
        .sheet(item: $model.picker, onDismiss: { }) { picker in
            FilePicker(kind: picker, picked: model.picked).ignoresSafeArea()
        }
        .sheet(isPresented: $model.showsInfo) {
            if let editor = model.editor {
                InfoView(name: model.name, report: editor.report) { model.showsInfo = false }
            }
        }
        .alert(item: $model.error) { Alert(title: Text($0.title), message: Text($0.message)) }
        .confirmationDialog("Save changes to “\(model.name)”?", isPresented: present($model.pendingNext), titleVisibility: .visible) {
            Button("Save") { model.saveThenProceed() }
            Button("Discard Changes", role: .destructive) { model.discardAndProceed() }
            Button("Cancel", role: .cancel) { model.pendingNext = nil }
        }
        .alert("Saving will remove content from this document", isPresented: present($model.pendingLoss)) {
            Button("Cancel", role: .cancel) { model.cancelLoss() }
            Button("Save Anyway", role: .destructive) { model.acceptLoss() }
        } message: { Text(model.editor?.report.lossWarning ?? "") }
    }

    /// Dismissal alone doesn't clear the value: the chosen button still needs it, and each one clears it.
    private func present<T>(_ value: Binding<T?>) -> Binding<Bool> {
        Binding(get: { value.wrappedValue != nil }, set: { _ in })
    }
}

struct DocumentScreen: View {
    @ObservedObject var model: MobileDocument
    @ObservedObject var editor: EditorController
    let registry: CommandRegistry
    @Environment(\.horizontalSizeClass) private var width

    var body: some View {
        VStack(spacing: 0) {
            if width == .regular {
                RibbonView(editor: editor, registry: registry, perform: model.run) { model.showsInfo = true }
            }
            if Engine.isTestDouble {
                Text("TEST CORE, not the product engine").font(.caption).padding(4)
            }
            if !editor.report.unsupported.isEmpty, !model.bannerDismissed {
                FidelityBanner(report: editor.report) { model.showsInfo = true } dismiss: { model.bannerDismissed = true }
            }
            MobileCanvasRepresentable(editor: editor, mode: mode)
        }
        .safeAreaInset(edge: .bottom, spacing: 0) { if width != .regular { commandBar } }
        .navigationBarTitleDisplayMode(.inline)
        .toolbar {
            ToolbarItem(placement: .principal) {
                VStack(spacing: 0) {
                    Text(model.name).font(.headline).lineLimit(1)
                    if model.isEdited { Text("Edited").font(.caption).foregroundStyle(.secondary) }
                }
                .accessibilityElement(children: .combine)
                .accessibilityIdentifier("document.title")
            }
            ToolbarItem(placement: .topBarLeading) { fileMenu }
            ToolbarItem(placement: .topBarTrailing) { modeButton }
            if width == .regular {
                ToolbarItemGroup(placement: .topBarTrailing) {
                    historyButton(.undo, enabled: editor.canUndo)
                    historyButton(.redo, enabled: editor.canRedo)
                }
            }
        }
        .background { shortcuts }
    }

    /// Phones and other narrow windows start in Reflow (DR-0006).
    private var mode: PageMode { model.pageMode ?? (width == .compact ? .reflow : .page) }

    /// Names the view in use; one tap changes to the other.
    private var modeButton: some View {
        let other: PageMode = mode == .page ? .reflow : .page
        return Button { model.pageMode = other } label: {
            // Not a Label: a toolbar shows only its icon, and the view has to be named (DR-0006).
            HStack(spacing: 4) {
                Image(systemName: mode == .page ? "doc.text" : "text.justify.left")
                Text(mode.rawValue)
            }
        }
        .accessibilityLabel("View: \(mode.rawValue)")
        .accessibilityHint("Changes to \(other.rawValue) view")
        .accessibilityIdentifier("view.mode")
    }

    private var fileMenu: some View {
        Menu("File") {
            ForEach([CommandID.new, .open, .save, .saveAs], id: \.self) { id in
                Button(registry.label(id), systemImage: id.symbol) { model.run(id) }.accessibilityIdentifier("menu." + id.rawValue)
            }
            Divider()
            Button("Info", systemImage: "info.circle") { model.showsInfo = true }
        }
        .accessibilityIdentifier("file.menu")
    }

    private func historyButton(_ id: CommandID, enabled: Bool) -> some View {
        Button(registry.label(id), systemImage: id.symbol) { model.run(id) }.disabled(!enabled)
    }

    /// The phone's command bar. It rides above the keyboard, and scrolls sideways at large text sizes.
    private var commandBar: some View {
        ScrollView(.horizontal, showsIndicators: false) {
            HStack(spacing: 8) {
                command(.undo).disabled(!editor.canUndo)
                command(.redo).disabled(!editor.canRedo)
                Divider().frame(height: 28)
                ForEach(CommandID.formats, id: \.self) { command($0) }
                Divider().frame(height: 28)
                Button { UIApplication.shared.sendAction(#selector(UIResponder.resignFirstResponder), to: nil, from: nil, for: nil) } label: {
                    Image(systemName: "keyboard.chevron.compact.down").frame(minWidth: 44, minHeight: 44).contentShape(.rect)
                }
                .foregroundStyle(.primary)
                .accessibilityLabel("Hide keyboard")
            }
            .padding(.horizontal, 12)
        }
        .scrollBounceBehavior(.basedOnSize, axes: .horizontal)
        .padding(.vertical, 4)
        .background(.bar)
        .overlay(alignment: .top) { Divider() }
    }

    private func command(_ id: CommandID) -> some View {
        CommandButton(id, registry: registry, style: .icon, isOn: id.format.map(editor.format.contains) ?? false) { model.run(id) }
    }

    /// Hardware-keyboard chords from the shared registry, which also lists them when ⌘ is held.
    private var shortcuts: some View {
        ForEach(CommandID.allCases, id: \.self) { id in
            Button(registry.label(id)) { model.run(id) }.keyboardShortcut(registry.shortcut(id))
        }
        .opacity(0)
        .accessibilityHidden(true)
        .allowsHitTesting(false)
    }
}

private struct FilePicker: UIViewControllerRepresentable {
    let kind: MobileDocument.Picker
    let picked: ([URL]) -> Void

    func makeCoordinator() -> Coordinator { Coordinator(picked: picked) }

    func makeUIViewController(context: Context) -> UIDocumentPickerViewController {
        let picker: UIDocumentPickerViewController
        switch kind {
        case .open: picker = UIDocumentPickerViewController(forOpeningContentTypes: [MobileDocument.docx])
        case .export(let url): picker = UIDocumentPickerViewController(forExporting: [url])
        }
        picker.delegate = context.coordinator
        return picker
    }

    func updateUIViewController(_ controller: UIDocumentPickerViewController, context: Context) {}

    final class Coordinator: NSObject, UIDocumentPickerDelegate {
        let picked: ([URL]) -> Void
        init(picked: @escaping ([URL]) -> Void) { self.picked = picked }
        func documentPicker(_ controller: UIDocumentPickerViewController, didPickDocumentsAt urls: [URL]) { picked(urls) }
        func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) { picked([]) }
    }
}
