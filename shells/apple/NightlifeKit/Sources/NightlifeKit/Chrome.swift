import SwiftUI

public extension Color {
    /// The product accent: indigo, lighter in dark mode so it keeps its contrast.
    static func nightlifeAccent(_ scheme: ColorScheme) -> Color {
        Color(cgColor: PageTheme.current(dark: scheme == .dark, highContrast: false).accent)
    }
}

extension CommandID {
    /// SF Symbols name.
    public var symbol: String {
        switch self {
        case .new: return "doc.badge.plus"
        case .open: return "folder"
        case .save: return "square.and.arrow.down"
        case .saveAs: return "square.and.arrow.down.on.square"
        case .close: return "xmark"
        case .undo: return "arrow.uturn.backward"
        case .redo: return "arrow.uturn.forward"
        case .bold: return "bold"
        case .italic: return "italic"
        case .underline: return "underline"
        }
    }

    public var format: TextFormat? {
        switch self {
        case .bold: return .bold
        case .italic: return .italic
        case .underline: return .underline
        default: return nil
        }
    }

    public static let formats: [CommandID] = [.bold, .italic, .underline]
}

public extension CommandRegistry {
    func label(_ id: CommandID) -> String { self[id]?.label ?? id.rawValue }

    func shortcut(_ id: CommandID) -> Shortcut? { self[id].flatMap { $0.shortcut?.apple.flatMap(Shortcut.init) } }

    /// "Bold (⌘B)", for tooltips.
    func hint(_ id: CommandID) -> String {
        label(id) + (shortcut(id).map { " (\($0.display))" } ?? "")
    }
}

public extension View {
    @ViewBuilder
    func keyboardShortcut(_ shortcut: Shortcut?) -> some View {
        if let shortcut {
            keyboardShortcut(KeyEquivalent(shortcut.key), modifiers: shortcut.modifiers)
        } else { self }
    }
}

extension Shortcut {
    var modifiers: SwiftUI.EventModifiers {
        var result: SwiftUI.EventModifiers = []
        if command { result.insert(.command) }
        if shift { result.insert(.shift) }
        if option { result.insert(.option) }
        if control { result.insert(.control) }
        return result
    }
}

/// Runs editor commands. File commands belong to each platform's document.
@MainActor
public func runEditorCommand(_ id: CommandID, on editor: EditorController) {
    switch id {
    case .undo: editor.undo()
    case .redo: editor.redo()
    default: if let format = id.format { editor.toggle(format) }
    }
}

/// A command as a button. Format commands show and announce their on state.
public struct CommandButton: View {
    public enum Style { case labelled, icon }

    let id: CommandID
    let registry: CommandRegistry
    let style: Style
    let isOn: Bool
    let action: () -> Void
    @Environment(\.colorScheme) private var scheme
    @Environment(\.isEnabled) private var isEnabled
    @ScaledMetric private var iconSize: CGFloat = 17

    public init(_ id: CommandID, registry: CommandRegistry, style: Style, isOn: Bool = false, action: @escaping () -> Void) {
        self.id = id
        self.registry = registry
        self.style = style
        self.isOn = isOn
        self.action = action
    }

    public var body: some View {
        Button(action: action) {
            Group {
                if style == .labelled {
                    VStack(spacing: 4) {
                        Image(systemName: id.symbol).font(.system(size: iconSize)).frame(height: iconSize * 1.3)
                        Text(registry.label(id)).font(.caption)
                    }
                    .padding(.horizontal, 8)
                } else {
                    Image(systemName: id.symbol).font(.system(size: iconSize, weight: .medium))
                }
            }
            .frame(minWidth: Self.target, minHeight: Self.target)
            .foregroundStyle(isOn ? Color.nightlifeAccent(scheme) : isEnabled ? Color.primary : Color.secondary.opacity(0.6))
            .background(isOn ? Color.nightlifeAccent(scheme).opacity(0.16) : .clear, in: .rect(cornerRadius: 6))
            .overlay {
                // The on state must not depend on tint alone.
                if isOn { RoundedRectangle(cornerRadius: 6).strokeBorder(Color.nightlifeAccent(scheme), lineWidth: 1) }
            }
            .contentShape(.rect)
        }
        .buttonStyle(.borderless)
        .accessibilityLabel(registry.label(id))
        .accessibilityAddTraits(isOn ? .isSelected : [])
        .accessibilityIdentifier(id.rawValue)
        .help(registry.hint(id))
    }

    #if os(iOS)
    static let target: CGFloat = 44
    #else
    static let target: CGFloat = 28
    #endif
}

/// The ribbon: tab row, then the groups of the chosen tab. Used on macOS and iPad.
public struct RibbonView: View {
    enum Tab: String, CaseIterable { case file = "File", home = "Home" }

    @ObservedObject var editor: EditorController
    let registry: CommandRegistry
    let perform: (CommandID) -> Void
    let showInfo: () -> Void
    @State private var tab = Tab.home

    public init(editor: EditorController, registry: CommandRegistry, perform: @escaping (CommandID) -> Void, showInfo: @escaping () -> Void) {
        self.editor = editor
        self.registry = registry
        self.perform = perform
        self.showInfo = showInfo
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Picker("Ribbon tab", selection: $tab) {
                ForEach(Tab.allCases, id: \.self) { Text($0.rawValue).tag($0) }
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            .fixedSize()
            .accessibilityIdentifier("ribbon.tabs")

            HStack(alignment: .top, spacing: 12) {
                switch tab {
                case .file:
                    group("Document") {
                        ForEach([CommandID.new, .open, .save, .saveAs], id: \.self) { button($0) }
                    }
                    Divider()
                    group("About this file") {
                        Button(action: showInfo) {
                            VStack(spacing: 4) {
                                Image(systemName: "info.circle").font(.system(size: 17)).frame(height: 22)
                                Text("Info").font(.caption)
                            }
                            .padding(.horizontal, 8)
                            .frame(minWidth: CommandButton.target, minHeight: CommandButton.target)
                            .contentShape(.rect)
                        }
                        .buttonStyle(.borderless)
                        .foregroundStyle(.primary)
                        .accessibilityIdentifier("file.info")
                    }
                case .home:
                    group("History") {
                        button(.undo).disabled(!editor.canUndo)
                        button(.redo).disabled(!editor.canRedo)
                    }
                    Divider()
                    group("Font") {
                        ForEach(CommandID.formats, id: \.self) { button($0) }
                    }
                }
            }
            .fixedSize(horizontal: false, vertical: true)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(.bar)
        .overlay(alignment: .bottom) { Divider() }
    }

    private func button(_ id: CommandID) -> some View {
        CommandButton(id, registry: registry, style: .labelled, isOn: id.format.map(editor.format.contains) ?? false) { perform(id) }
    }

    private func group(_ title: String, @ViewBuilder content: () -> some View) -> some View {
        VStack(spacing: 2) {
            HStack(spacing: 4) { content() }
            Text(title).font(.caption2).foregroundStyle(.secondary)
        }
        .accessibilityElement(children: .contain)
        .accessibilityLabel(title)
    }
}

/// Non-modal notice shown while a document holds content this version can't show.
public struct FidelityBanner: View {
    let report: FidelityReport
    let showDetails: () -> Void
    let dismiss: () -> Void

    public init(report: FidelityReport, showDetails: @escaping () -> Void, dismiss: @escaping () -> Void) {
        self.report = report
        self.showDetails = showDetails
        self.dismiss = dismiss
    }

    public var body: some View {
        HStack(spacing: 12) {
            Image(systemName: "exclamationmark.triangle").accessibilityHidden(true)
            Text(report.bannerText)
                .fixedSize(horizontal: false, vertical: true)
                .frame(maxWidth: .infinity, alignment: .leading)
            Button("Details", action: showDetails).accessibilityIdentifier("banner.details")
            Button(action: dismiss) { Image(systemName: "xmark") }
                .buttonStyle(.borderless)
                .accessibilityLabel("Dismiss")
        }
        .font(.callout)
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
        .background(.yellow.opacity(0.22), ignoresSafeAreaEdges: [])
        .overlay(alignment: .bottom) { Divider() }
        .accessibilityElement(children: .contain)
        .accessibilityIdentifier("fidelity.banner")
    }
}

/// The Info page: what the engine reports about this file.
public struct InfoView: View {
    let name: String
    let report: FidelityReport
    let done: () -> Void

    public init(name: String, report: FidelityReport, done: @escaping () -> Void) {
        self.name = name
        self.report = report
        self.done = done
    }

    /// Every way the engine handles this kind of content, usually one.
    private func handling(of name: String) -> String {
        var seen: Set<String> = []
        return report.unsupported.filter { $0.name == name }.map(\.handlingDescription)
            .filter { seen.insert($0).inserted }.joined(separator: ". ")
    }

    public var body: some View {
        NavigationStack {
            Form {
                Section {
                    LabeledContent("Name", value: name)
                    LabeledContent("Format", value: report.format.uppercased())
                    LabeledContent("Saving", value: report.contentLoss ? "Removes the parts listed below" : "Keeps everything in the file")
                }
                Section("Not fully supported") {
                    if report.unsupported.isEmpty { Text("Nothing found").foregroundStyle(.secondary) }
                    ForEach(report.contentNames, id: \.self) { name in
                        VStack(alignment: .leading, spacing: 2) {
                            Text(name)
                            Text(handling(of: name)).font(.callout).foregroundStyle(.secondary)
                        }
                        .accessibilityElement(children: .combine)
                    }
                }
                Section {
                    DisclosureGroup("Technical details") {
                        LabeledContent("Fidelity level", value: report.level)
                        ForEach(Array(report.unsupported.enumerated()), id: \.offset) { _, item in
                            Text("\(item.construct) × \(item.count), \(item.handling), \(item.location)")
                        }
                        ForEach(report.preservedParts, id: \.self) { Text("\($0), kept unchanged") }
                    }
                    .accessibilityIdentifier("info.technical")
                }
            }
            .formStyle(.grouped)
            .navigationTitle("Info")
            .toolbar {
                ToolbarItem(placement: .confirmationAction) { Button("Done", action: done).accessibilityIdentifier("info.done") }
            }
        }
        .accessibilityIdentifier("info")
    }
}

public extension FidelityReport {
    /// Body text of the warning shown before a save that would lose content.
    var lossWarning: String {
        let lost = names(of: { $0.handling == "dropped-on-edit" })
        return "This version can’t write everything in the original file. The saved copy may be missing: "
            + (lost.isEmpty ? "some of its content" : lost.joined(separator: ", ")) + "."
    }
}
