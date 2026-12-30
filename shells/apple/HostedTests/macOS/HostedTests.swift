import AppKit
import NightlifeKit
import XCTest
@testable import NightWord

/// Drives the running app from inside: key and mouse events go through `NSApp.sendEvent`, so menus,
/// key equivalents, the input context and the canvas all take part. The open and save panels run in
/// another process and are not driven here; documents are opened and saved through NSDocument.
@MainActor
final class HostedTests: XCTestCase {
    private var folder: URL!

    override func setUpWithError() throws {
        continueAfterFailure = false
        folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        // macOS lets a launched-by-tool app come forward only when something else opens it, so ask
        // scripts/test-app.sh to do that.
        if !NSApp.isActive {
            FileHandle.standardError.write(Data("ACTIVATE\n".utf8))
            wait("the app is active") { NSApp.isActive }
        }
    }

    override func tearDownWithError() throws {
        for document in NSDocumentController.shared.documents {
            document.updateChangeCount(.changeCleared)
            document.windowControllers.forEach { if let sheet = $0.window?.attachedSheet { $0.window?.endSheet(sheet) } }
            document.close()
        }
        try? FileManager.default.removeItem(at: folder)
    }

    // MARK: Helpers

    private func wait(_ what: String, _ limit: TimeInterval = 5, until condition: () -> Bool) {
        let deadline = Date(timeIntervalSinceNow: limit)
        while !condition(), Date() < deadline { pause(0.02) }
        XCTAssertTrue(condition(), what)
    }

    /// Lets AppKit work. Hardware input is discarded, so someone using the Mac can't disturb a test;
    /// the tests' own events bypass the queue.
    private func pause(_ seconds: TimeInterval) {
        let deadline = Date(timeIntervalSinceNow: seconds)
        while let event = NSApp.nextEvent(matching: .any, until: deadline, inMode: .default, dequeue: true) {
            switch event.type {
            case .appKitDefined, .systemDefined, .applicationDefined, .periodic: NSApp.sendEvent(event)
            default: break
            }
        }
    }

    private func fixture(_ name: String) throws -> URL {
        let source = try XCTUnwrap(Bundle(for: Self.self).url(forResource: "Fixtures/\(name)", withExtension: nil))
        let copy = folder.appendingPathComponent(name)
        try FileManager.default.copyItem(at: source, to: copy)
        return copy
    }

    private func open(_ url: URL) throws -> WordDocument {
        var result: Result<NSDocument, Error>?
        NSDocumentController.shared.openDocument(withContentsOf: url, display: true) { document, _, error in
            result = document.map(Result.success) ?? .failure(error ?? CocoaError(.fileReadUnknown))
        }
        wait("open finished") { result != nil }
        let document = try XCTUnwrap(result).get()
        return try ready(XCTUnwrap(document as? WordDocument))
    }

    private func newDocument() throws -> WordDocument {
        let before = NSDocumentController.shared.documents.count
        try press("n", .command)
        wait("⌘N made a document") { NSDocumentController.shared.documents.count == before + 1 }
        return try ready(XCTUnwrap(NSDocumentController.shared.documents.last as? WordDocument))
    }

    private func ready(_ document: WordDocument) throws -> WordDocument {
        let window = try window(document)
        window.makeKeyAndOrderFront(nil)
        wait("canvas is focused") { window.firstResponder is CanvasView && window.isKeyWindow }
        MenuModel.shared.update()
        pause(0.1)
        return document
    }

    private func window(_ document: NSDocument) throws -> NSWindow { try XCTUnwrap(document.windowControllers.first?.window) }
    private func canvas(_ document: NSDocument) throws -> CanvasView { try XCTUnwrap(window(document).firstResponder as? CanvasView) }

    private static let special: [String: (Int, UInt16)] = [
        "left": (NSLeftArrowFunctionKey, 123), "right": (NSRightArrowFunctionKey, 124),
        "down": (NSDownArrowFunctionKey, 125), "up": (NSUpArrowFunctionKey, 126),
        "delete": (0x7F, 51), "forwardDelete": (NSDeleteFunctionKey, 117), "return": (0x0D, 36),
    ]
    private static let codes: [Character: UInt16] = ["a": 0, "s": 1, "z": 6, "b": 11, "w": 13, "o": 31, "u": 32, "i": 34, "n": 45]

    private func press(_ key: String, _ modifiers: NSEvent.ModifierFlags = []) throws {
        var flags = modifiers, characters = key, code = key.first.flatMap { Self.codes[$0] } ?? 0
        if let (scalar, special) = Self.special[key] {
            characters = String(UnicodeScalar(scalar)!)
            code = special
            if scalar >= 0xF700 { flags.formUnion([.function, .numericPad]) }
        }
        for type in [NSEvent.EventType.keyDown, .keyUp] {
            NSApp.sendEvent(try XCTUnwrap(NSEvent.keyEvent(
                with: type, location: .zero, modifierFlags: flags, timestamp: ProcessInfo.processInfo.systemUptime,
                windowNumber: NSApp.keyWindow?.windowNumber ?? 0, context: nil,
                characters: modifiers.contains(.shift) ? characters.uppercased() : characters,
                charactersIgnoringModifiers: characters, isARepeat: false, keyCode: code)))
        }
        pause(0.03)
    }

    private func mouse(_ type: NSEvent.EventType, _ canvas: CanvasView, _ position: TextPosition, clicks: Int = 1, flags: NSEvent.ModifierFlags = []) throws {
        let range = NSRange(location: try editor(canvas).inputOffset(of: position), length: 0)
        let screen = canvas.firstRect(forCharacterRange: range, actualRange: nil)
        let window = try XCTUnwrap(canvas.window)
        let point = window.convertPoint(fromScreen: NSPoint(x: screen.minX + 0.5, y: screen.midY))
        NSApp.sendEvent(try XCTUnwrap(NSEvent.mouseEvent(
            with: type, location: point, modifierFlags: flags, timestamp: ProcessInfo.processInfo.systemUptime,
            windowNumber: window.windowNumber, context: nil, eventNumber: 0, clickCount: clicks, pressure: 1)))
    }

    private func editor(_ canvas: CanvasView) throws -> EditorController {
        try XCTUnwrap((canvas.window?.windowController?.document as? WordDocument)?.editor)
    }

    private func text(_ document: WordDocument) throws -> [String] {
        try (0..<document.editor.document.paragraphCount()).map { try document.editor.document.paragraphText($0) }
    }

    /// Asks scripts/test-app.sh, which reads this log, to run `screencapture` on the window.
    private func snap(_ name: String, _ document: NSDocument) throws {
        pause(0.4)
        FileHandle.standardError.write(Data("SNAP \(name) \(try window(document).windowNumber)\n".utf8))
        pause(0.9)
    }

    private func save(_ document: WordDocument, to url: URL, _ operation: NSDocument.SaveOperationType) throws {
        var done = false, failure: Error?
        document.save(to: url, ofType: "org.openxmlformats.wordprocessingml.document", for: operation) { failure = $0; done = true }
        wait("save finished") { done }
        if let failure { throw failure }
    }

    /// Everything written on the sheet.
    private func sheetText(_ window: NSWindow) throws -> String {
        let views = sequence(state: [try XCTUnwrap(window.attachedSheet?.contentView)]) { (rest: inout [NSView]) -> NSView? in
            guard let view = rest.popLast() else { return nil }
            rest += view.subviews
            return view
        }
        return views.compactMap { ($0 as? NSTextField)?.stringValue }.joined(separator: "\n")
    }

    // MARK: Tests

    func testMenuCommandsFollowTheFrontDocument() throws {
        let document = try newDocument()
        XCTAssertTrue(NSApp.mainWindow === (try window(document)), "main window")
        XCTAssertTrue(MenuModel.shared.document === document, "menu model")
        try press("a")
        try press("a", .command)
        try press("b", .command)
        XCTAssertEqual(document.editor.format, [.bold], "works although no menu has been opened")
        // Opening a menu asks its delegate to refresh it.
        let bar = try XCTUnwrap(NSApp.mainMenu)
        func item(_ menu: String, _ title: String) throws -> NSMenuItem {
            let submenu = try XCTUnwrap(bar.item(withTitle: menu)?.submenu)
            submenu.delegate?.menuNeedsUpdate?(submenu)
            pause(0.1)
            return try XCTUnwrap(submenu.items.first { $0.title == title }, title)
        }
        XCTAssertTrue(try item("File", "Save").isEnabled)
        XCTAssertTrue(try item("Edit", "Undo").isEnabled)
        XCTAssertFalse(try item("Edit", "Redo").isEnabled)
        XCTAssertEqual(try item("Format", "Bold").state, .on)
        XCTAssertEqual(try item("Format", "Italic").state, .off)
    }

    func testOpenTypeBoldUndoSaveAsReopen() throws {
        let document = try open(fixture("sample.docx"))
        print("NOTE core is the test double: \(Engine.isTestDouble)")
        XCTAssertEqual(try text(document)[0], "Night sky evenings")
        XCTAssertEqual(try window(document).representedURL?.lastPathComponent, "sample.docx")
        try snap("01-opened", document)

        try press("down", .command)
        try press("return")
        for character in "bring tea" { try press(String(character)) }
        XCTAssertEqual(try text(document).last, "bring tea")
        XCTAssertTrue(document.isDocumentEdited)
        XCTAssertTrue(try window(document).isDocumentEdited)

        try press("left", [.option, .shift])
        XCTAssertEqual(document.editor.selectedText, "tea")
        try press("b", .command)
        XCTAssertEqual(document.editor.format, [.bold])
        try snap("02-typed-bold", document)
        try press("z", .command)
        XCTAssertEqual(document.editor.format, [])
        try press("z", [.command, .shift])
        XCTAssertEqual(document.editor.format, [.bold])

        let saved = folder.appendingPathComponent("edited.docx")
        try save(document, to: saved, .saveAsOperation)
        XCTAssertFalse(document.isDocumentEdited)
        XCTAssertEqual(document.fileURL?.lastPathComponent, "edited.docx")
        document.close()

        let again = try open(saved)
        XCTAssertEqual(try text(again).last, "bring tea")
        try press("down", .command)
        try press("left", [.option, .shift])
        XCTAssertEqual(again.editor.format, [.bold])
        try snap("03-reopened", again)
    }

    func testSaveCommandWritesInPlace() throws {
        let url = try fixture("sample.docx"), before = try Data(contentsOf: url)
        let document = try open(url)
        try press("x")
        try press("s", .command)
        wait("⌘S saved") { !document.isDocumentEdited }
        XCTAssertNotEqual(try Data(contentsOf: url), before)
        XCTAssertFalse(try document.editor.document.isDirty(), "the engine was told the file is written")
        XCTAssertTrue(NSDocumentController.shared.recentDocumentURLs.contains { $0.lastPathComponent == "sample.docx" })
        XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: folder.path), ["sample.docx"], "no temporary file left behind")
    }

    func testFailedSaveStaysEdited() throws {
        let document = try open(fixture("sample.docx"))
        try press("x")
        let missing = folder.appendingPathComponent("no such folder/edited.docx")
        XCTAssertThrowsError(try save(document, to: missing, .saveAsOperation))
        XCTAssertTrue(document.isDocumentEdited)
        XCTAssertTrue(try document.editor.document.isDirty(), "nothing was written, so the engine must still be dirty")
        XCTAssertEqual(document.fileURL?.lastPathComponent, "sample.docx")
        // The engine failing to make the bytes, without a trap, is no different.
        guard let failing = dlsym(UnsafeMutableRawPointer(bitPattern: -2), "nightlife_FAKE_failing_saves")?.assumingMemoryBound(to: Int32.self) else { return }
        let editor = try XCTUnwrap(document.editor), before = try text(document)
        failing.pointee = 1
        XCTAssertThrowsError(try save(document, to: XCTUnwrap(document.fileURL), .saveOperation))
        XCTAssertTrue(document.editor === editor && document.isDocumentEdited)
        try press("y")
        XCTAssertNotEqual(try text(document), before, "still editable")
        try save(document, to: XCTUnwrap(document.fileURL), .saveOperation)
        XCTAssertFalse(document.isDocumentEdited)
    }

    func testEditingKeys() throws {
        let document = try newDocument()
        for key in ["a", "b", "return", "c", "d"] { try press(key) }
        XCTAssertEqual(try text(document), ["ab", "cd"])
        try press("left"); try press("left"); try press("delete")
        XCTAssertEqual(try text(document), ["abcd"])
        try press("forwardDelete")
        XCTAssertEqual(try text(document), ["abd"])
        try press("left", .shift); try press("left", .shift)
        try press("i", .command)
        try press("u", .command)
        XCTAssertEqual(document.editor.format, [.italic, .underline])
        try press("a", .command)
        XCTAssertEqual(document.editor.selectedText, "abd")
        XCTAssertEqual(document.editor.format, [])
        for _ in 0..<20 where document.editor.canUndo { try press("z", .command) }
        XCTAssertEqual(try text(document), [""])
        XCTAssertFalse(document.isDocumentEdited, "undoing every edit makes the document clean again")
    }

    func testClosingAnEditedDocumentAsks() throws {
        let document = try newDocument()
        try press("x")
        try press("w", .command)
        let window = try window(document)
        wait("close prompt") { window.attachedSheet != nil }
        try snap("04-close-prompt", document)
        XCTAssertTrue(NSDocumentController.shared.documents.contains(document))
    }

    func testFidelityBannerDetailsAndLossWarning() throws {
        let url = try fixture("table.docx"), before = try Data(contentsOf: url)
        let document = try open(url)
        XCTAssertTrue(document.editor.report.unsupported.contains { $0.construct == "w:tbl" })
        let placeholders = document.editor.displayList.placeholders
        XCTAssertEqual(placeholders.count, 1, "the table must be visible")
        XCTAssertEqual((try canvas(document).accessibilityChildren() as? [NSAccessibilityElement])?.map { $0.accessibilityLabel() }, placeholders.map(\.label))
        try snap("05-fidelity-banner", document)
        document.showInfo()
        let window = try window(document)
        wait("Info sheet") { window.attachedSheet != nil }
        try snap("06-fidelity-details", document)
        (window.windowController as? DocumentWindowController)?.state.showsInfo = false
        wait("Info closed") { window.attachedSheet == nil }

        guard document.editor.report.contentLoss else { return print("NOTE this core reports content_loss=false; warning path not exercised") }
        try press("x")
        try press("s", .command)
        wait("loss warning") { window.attachedSheet != nil }
        try snap("07-loss-warning", document)
        window.endSheet(try XCTUnwrap(window.attachedSheet), returnCode: .alertFirstButtonReturn)
        pause(0.3)
        XCTAssertEqual(try Data(contentsOf: url), before, "Cancel leaves the file alone")
        XCTAssertTrue(document.isDocumentEdited)
    }

    func testCorruptFileFailsWithAReadableMessage() throws {
        XCTAssertThrowsError(try open(fixture("corrupt.docx"))) { error in
            let shown = [error.localizedDescription, (error as NSError).localizedFailureReason ?? "", (error as NSError).localizedRecoverySuggestion ?? ""]
            print("CORRUPT", shown)
            XCTAssertTrue(shown[0].contains("damaged"), "says what is wrong")
            for text in shown { XCTAssertFalse(text.contains("ZIP") || text.contains("Error"), text) }
            // The panel the app shows, as a sheet so that the test can go on.
            do {
                let document = try newDocument(), window = try window(document)
                document.presentError(error, modalFor: window, delegate: nil, didPresent: nil, contextInfo: nil)
                wait("error sheet") { window.attachedSheet != nil }
                try snap("15-error", document)
                window.endSheet(try XCTUnwrap(window.attachedSheet))
            } catch { XCTFail("\(error)") }
        }
    }

    /// The core refuses edits in a paragraph this long.
    func testRefusedEditShowsAMessageAndKeepsTheDocument() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        let document = try open(fixture("huge-paragraph.docx")), window = try window(document), editor = try XCTUnwrap(document.editor)
        try press("x")
        wait("the message") { window.attachedSheet != nil }
        try snap("18-refused-edit", document)
        window.endSheet(try XCTUnwrap(window.attachedSheet))
        XCTAssertTrue(document.editor === editor)
        XCTAssertFalse(document.isDocumentEdited)
        XCTAssertEqual(try text(document).map(\.utf8.count), [3_500_000, 9])
        try press("down", .command)
        try press("!")
        XCTAssertEqual(try text(document)[1], "After it.!")
        XCTAssertNil(window.attachedSheet)
    }

    /// The real core refuses the commit that joins the first two paragraphs of this file (contract v1.4).
    func testRefusedCommitShowsAMessageAndKeepsTheDocument() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        let document = try open(fixture("refused-commit.docx")), window = try window(document), editor = try XCTUnwrap(document.editor)
        let before = try text(document), start = TextPosition(para: 1, byte: 0)
        try press("down", .command)
        editor.select(anchor: start, head: start)
        try press("b", .command)
        XCTAssertEqual(editor.format, [.bold])
        try press("delete")
        wait("the message") { window.attachedSheet != nil }
        let shown = try sheetText(window)
        XCTAssertTrue(shown.contains("This change can't be saved correctly, so it was not made. Nothing was changed."), shown)
        try snap("19-refused-commit", document)
        window.endSheet(try XCTUnwrap(window.attachedSheet))
        XCTAssertTrue(document.editor === editor)
        XCTAssertEqual(try text(document), before)
        XCTAssertFalse(document.isDocumentEdited)
        XCTAssertEqual(editor.head, start)
        XCTAssertEqual(editor.format, [.bold], "the pending format is kept")
        try press("x")
        XCTAssertEqual(try text(document), [before[0], "x" + before[1], before[2]])
        XCTAssertNil(window.attachedSheet)
    }

    /// The core refuses edits in text that is bound to data or locked (contract v1.5).
    func testReadOnlyControlShowsAMessageAndKeepsTheDocument() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        let document = try open(fixture("content-controls.docx")), window = try window(document), editor = try XCTUnwrap(document.editor)
        let before = try text(document), inside = TextPosition(para: 0, byte: 11)
        editor.select(anchor: inside, head: inside)
        try press("b", .command)
        for key in ["x", "delete", "return"] {
            try press(key)
            wait("the message for \(key)") { window.attachedSheet != nil }
            let shown = try sheetText(window)
            XCTAssertTrue(shown.contains("This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed."), shown)
            if key == "x" { try snap("20-read-only-control", document) }
            window.endSheet(try XCTUnwrap(window.attachedSheet))
            XCTAssertEqual(try text(document), before, key)
            XCTAssertFalse(document.isDocumentEdited, key)
            XCTAssertEqual(editor.head, inside, key)
            XCTAssertFalse(editor.hasSelection, key)
            XCTAssertEqual(editor.format, [.bold], "\(key): the pending format is kept")
        }
        try press("down", .command)
        try press("!")
        XCTAssertEqual(try text(document).last, before.last! + "!")
        XCTAssertNil(window.attachedSheet)
        document.showInfo()
        wait("Info sheet") { window.attachedSheet != nil }
        try snap("21-read-only-details", document)
        (window.windowController as? DocumentWindowController)?.state.showsInfo = false
        wait("Info closed") { window.attachedSheet == nil }
    }

    /// A paragraph the core can't edit is a labelled box, also for assistive apps (contract v1.5).
    func testOpaqueParagraphIsShown() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        let document = try open(fixture("crowded-paragraph.docx"))
        XCTAssertEqual(try text(document), ["before", "after"])
        XCTAssertEqual((try canvas(document).accessibilityChildren() as? [NSAccessibilityElement])?.map { $0.accessibilityLabel() }, ["Paragraph — not editable in this version"])
        try snap("22-opaque-paragraph", document)
    }

    /// The real core loses something here only once two paragraphs are joined, so the warning can't depend on the file as opened.
    func testSaveAfterAJoinThatLosesContentWarns() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        let url = try fixture("tracked-ends.docx"), original = try Data(contentsOf: url)
        let document = try open(url), window = try window(document), start = TextPosition(para: 2, byte: 0)
        document.editor.select(anchor: start, head: start)
        try press("delete")
        XCTAssertEqual(try text(document)[1], "added linedeleted break")
        try press("s", .command)
        wait("loss warning") { window.attachedSheet != nil }
        XCTAssertTrue(try sheetText(window).contains("may be missing: Tracked changes."))
        try snap("07-loss-warning", document)
        window.endSheet(try XCTUnwrap(window.attachedSheet), returnCode: .alertFirstButtonReturn)
        pause(0.3)
        XCTAssertEqual(try Data(contentsOf: url), original, "Cancel leaves the file alone")
        XCTAssertTrue(document.isDocumentEdited)
        try press("s", .command)
        wait("loss warning again") { window.attachedSheet != nil }
        window.endSheet(try XCTUnwrap(window.attachedSheet), returnCode: .alertSecondButtonReturn)
        wait("saved") { !document.isDocumentEdited }
        XCTAssertNotEqual(try Data(contentsOf: url), original, "Save Anyway saves")
    }

    /// The word being composed stays on screen, its message appears once, and a save doesn't leave the word out.
    func testRefusedCompositionStaysAndStopsASave() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        let document = try open(fixture("huge-paragraph.docx")), window = try window(document), canvas = try canvas(document)
        let none = NSRange(location: NSNotFound, length: 0)
        canvas.setMarkedText("にほ", selectedRange: NSRange(location: 2, length: 0), replacementRange: none)
        canvas.insertText("日本", replacementRange: none)
        wait("the message") { window.attachedSheet != nil }
        window.endSheet(try XCTUnwrap(window.attachedSheet))
        window.makeFirstResponder(nil)
        pause(0.5)
        XCTAssertNil(window.attachedSheet, "losing the focus must not bring the message up again")
        XCTAssertEqual(document.editor?.marked?.text, "日本")
        XCTAssertThrowsError(try document.data(ofType: "org.openxmlformats.wordprocessingml.document")) {
            XCTAssertEqual(($0 as? CocoaError)?.code, .userCancelled)
        }
        wait("the message for the save") { window.attachedSheet != nil }
        window.endSheet(try XCTUnwrap(window.attachedSheet))
        XCTAssertEqual(document.editor?.marked?.text, "日本")
        XCTAssertFalse(document.isDocumentEdited)
    }

    func testMenuBarMirrorsTheRegistry() throws {
        _ = try newDocument()
        let registry = try XCTUnwrap(Engine.registry), bar = try XCTUnwrap(NSApp.mainMenu)
        func items(_ menu: NSMenu) -> [NSMenuItem] {
            menu.update()
            return menu.items.flatMap { [$0] + ($0.submenu.map(items) ?? []) }
        }
        let all = items(bar)
        XCTAssertTrue(Set(["File", "Edit", "Format", "Window", "Help"]).isSubset(of: Set(bar.items.map(\.title))), "\(bar.items.map(\.title))")
        for id in CommandID.allCases {
            let shortcut = try XCTUnwrap(registry.shortcut(id)), label = registry.label(id)
            let item = try XCTUnwrap(all.first { $0.title == label || $0.title == label + "…" }, label)
            XCTAssertEqual(item.keyEquivalent.lowercased(), String(shortcut.key), label)
            XCTAssertEqual(item.keyEquivalentModifierMask.contains(.shift) || item.keyEquivalent != item.keyEquivalent.lowercased(), shortcut.shift, label)
        }
        let chords = all.filter { !$0.keyEquivalent.isEmpty && !$0.isAlternate }.map { "\($0.keyEquivalentModifierMask.rawValue) \($0.keyEquivalent)" }
        let repeated = Dictionary(grouping: chords, by: { $0 }).filter { $0.value.count > 1 }.keys
        XCTAssertTrue(repeated.isEmpty, "conflicting shortcuts: \(repeated)")
        print("MENUS", all.map { "\($0.title)[\($0.keyEquivalent)]" }.joined(separator: " | "))
    }

    func testMouseSelection() throws {
        let document = try open(fixture("sample.docx")), canvas = try canvas(document), editor = try editor(canvas)
        let first = TextPosition(para: 0, byte: 6), last = TextPosition(para: 0, byte: 9)
        // The window queue supplies mouse-up; AppKit's own tracking loops are not involved here.
        try mouse(.leftMouseDown, canvas, first); try mouse(.leftMouseUp, canvas, first)
        XCTAssertEqual(editor.head, first)
        try mouse(.leftMouseDown, canvas, last, flags: .shift); try mouse(.leftMouseUp, canvas, last)
        XCTAssertEqual(editor.selectedText, "sky")
        try mouse(.leftMouseDown, canvas, first); try mouse(.leftMouseDragged, canvas, TextPosition(para: 0, byte: 18)); try mouse(.leftMouseUp, canvas, last)
        XCTAssertEqual(editor.selectedText, "sky evenings")
        try mouse(.leftMouseDown, canvas, first, clicks: 2); try mouse(.leftMouseUp, canvas, first, clicks: 2)
        XCTAssertEqual(editor.selectedText, "sky")
        try mouse(.leftMouseDown, canvas, first, clicks: 3); try mouse(.leftMouseUp, canvas, first, clicks: 3)
        XCTAssertEqual(editor.selectedText, "Night sky evenings")
        try snap("08-selection", document)
    }

    func testInputMethodComposition() throws {
        let document = try newDocument(), canvas = try canvas(document)
        let none = NSRange(location: NSNotFound, length: 0)
        canvas.insertText("ab", replacementRange: none)
        try press("left")
        canvas.setMarkedText("にほんご", selectedRange: NSRange(location: 4, length: 0), replacementRange: none)
        XCTAssertTrue(canvas.hasMarkedText())
        XCTAssertEqual(canvas.markedRange(), NSRange(location: 1, length: 4))
        XCTAssertEqual(canvas.selectedRange(), NSRange(location: 5, length: 0))
        XCTAssertEqual(canvas.attributedSubstring(forProposedRange: canvas.markedRange(), actualRange: nil)?.string, "にほんご")
        XCTAssertGreaterThan(canvas.firstRect(forCharacterRange: canvas.markedRange(), actualRange: nil).height, 0)
        XCTAssertEqual(try text(document), ["ab"])
        try snap("09-ime-composition", document)
        canvas.insertText("日本語", replacementRange: none)
        XCTAssertFalse(canvas.hasMarkedText())
        XCTAssertEqual(try text(document), ["a日本語b"])
        // Press-and-hold accents replace the letter already typed.
        canvas.insertText("á", replacementRange: NSRange(location: 0, length: 1))
        XCTAssertEqual(try text(document), ["á日本語b"])
    }

    func testAccessibility() throws {
        let document = try open(fixture("sample.docx")), canvas = try canvas(document)
        XCTAssertTrue(canvas.isAccessibilityElement())
        XCTAssertEqual(canvas.accessibilityRole(), .textArea)
        XCTAssertEqual(canvas.accessibilityValue() as? String, try text(document).joined(separator: "\n"))
        XCTAssertTrue(canvas.isAccessibilityFocused())
        canvas.setAccessibilitySelectedTextRange(NSRange(location: 6, length: 3))
        XCTAssertEqual(canvas.accessibilitySelectedText(), "sky")
        XCTAssertEqual(canvas.accessibilitySelectedTextRange(), NSRange(location: 6, length: 3))
        XCTAssertEqual(canvas.accessibilityInsertionPointLineNumber(), 0)
        let second = canvas.accessibilityRange(forLine: 1)
        XCTAssertEqual(canvas.accessibilityLine(for: second.location), 1)
        XCTAssertTrue(try XCTUnwrap(canvas.accessibilityString(for: second)).hasPrefix("The observatory"))
        XCTAssertGreaterThan(canvas.accessibilityFrame(for: NSRange(location: 6, length: 3)).width, 5)
        XCTAssertGreaterThan(canvas.accessibilityVisibleCharacterRange().length, 0)
    }

    func testToolbarFormatControl() throws {
        let document = try newDocument()
        try press("a")
        try press("a", .command)
        let group = try XCTUnwrap(window(document).toolbar?.items.compactMap { $0 as? NSToolbarItemGroup }.first)
        XCTAssertEqual(group.subitems.map(\.label), ["Bold", "Italic", "Underline"])
        group.setSelected(true, at: 1)
        XCTAssertTrue(NSApp.sendAction(try XCTUnwrap(group.action), to: group.target, from: group))
        XCTAssertEqual(document.editor.format, [.italic])
        try press("b", .command)
        XCTAssertTrue(group.isSelected(at: 0), "the control follows the document")
    }

    func testPasteboard() throws {
        let document = try open(fixture("sample.docx")), canvas = try canvas(document)
        canvas.pasteboard = NSPasteboard(name: .init("NightWordHostedTests"))
        document.editor.select(inputRange: NSRange(location: 0, length: 6))
        canvas.cut(nil)
        XCTAssertEqual(try text(document)[0], "sky evenings")
        try press("down", .command)
        canvas.paste(nil)
        XCTAssertEqual(try text(document).last, "Café, naïve, 5 €Night ")
    }

    func testAppearancesAndResize() throws {
        let document = try open(fixture("sample.docx")), window = try window(document)
        let wide = document.editor.lineCount
        XCTAssertEqual(try canvas(document).visibleRect.minY, 0, accuracy: 1, "opens at the top")
        // The page only: the system's own Increase Contrast setting is not switched by a test.
        let canvas = try canvas(document)
        for (name, appearance, contrast) in [("10-light", NSAppearance.Name.aqua, false), ("11-dark", .darkAqua, false),
                                             ("12-contrast-page-light", .aqua, true), ("13-contrast-page-dark", .darkAqua, true)] {
            window.appearance = NSAppearance(named: appearance)
            canvas.highContrastForTesting = contrast
            try snap(name, document)
        }
        canvas.highContrastForTesting = nil
        window.appearance = nil
        window.setContentSize(NSSize(width: 460, height: 600))
        let scroll = try XCTUnwrap(canvas.enclosingScrollView)
        wait("page shown smaller") { scroll.magnification < 0.9 }
        XCTAssertEqual(document.editor.lineCount, wide, "lines break as on the document's own page")
        XCTAssertEqual(canvas.frame.width, scroll.contentView.bounds.width, accuracy: 1, "the whole page fits")
        XCTAssertEqual(canvas.visibleRect.minY, 0, accuracy: 1, "still at the top")
        try snap("14-narrow", document)
    }

    /// With contract v1.2 only the lines near the screen are loaded.
    func testLongDocumentScrolls() throws {
        let document = try open(fixture("long.docx")), canvas = try canvas(document), editor = document.editor!
        func inkInEachThird(_ note: String) throws {
            let visible = canvas.visibleRect, image = try XCTUnwrap(canvas.bitmapImageRepForCachingDisplay(in: visible))
            canvas.cacheDisplay(in: visible, to: image)
            let background = try XCTUnwrap(image.colorAt(x: image.pixelsWide / 2, y: 1)?.usingColorSpace(.sRGB))
            for third in 0..<3 {
                var ink = 0
                for y in stride(from: third * image.pixelsHigh / 3, to: (third + 1) * image.pixelsHigh / 3, by: 3) {
                    for x in stride(from: image.pixelsWide / 3, to: image.pixelsWide * 2 / 3, by: 2) {
                        if let color = image.colorAt(x: x, y: y)?.usingColorSpace(.sRGB),
                           abs(color.brightnessComponent - background.brightnessComponent) > 0.4 { ink += 1 }
                    }
                }
                XCTAssertGreaterThan(ink, 50, "\(note): third \(third) of the window is blank")
            }
            XCTAssertLessThan(editor.displayList.lines.count, 200, note)
        }
        XCTAssertEqual(canvas.frame.height, CGFloat(editor.displayList.sheetHeight) / 1000 + 48, "scroll size")
        // Text only, away from the gap between two pages.
        let page = CGFloat(editor.displayList.page.h) / 1000
        for index in [0, 3, 40] {
            let height = canvas.visibleRect.height
            canvas.scroll(NSPoint(x: 0, y: 24 + CGFloat(index) * page + 72))
            pause(0.2)
            if height < page - 150 { try inkInEachThird("page \(index)") }
        }
        try snap("16-long-document", document)
        try press("down", .command)
        try press("x")
        XCTAssertTrue(canvas.visibleRect.contains(canvas.convert(canvas.window!.convertFromScreen(canvas.firstRect(forCharacterRange: canvas.selectedRange(), actualRange: nil)), from: nil).origin), "the caret is in view at the end")
        try press("up", .command)
        XCTAssertEqual(canvas.visibleRect.minY, 0, accuracy: 100)
        try press("a", .command)
        try snap("17-long-selection", document)
    }

    /// Prints, rather than asserts, the time from key event to finished drawing.
    func testReportsKeystrokeToPaint() throws {
        for (name, count) in [("sample.docx", 20), ("long.docx", 5)] {
            let document = try open(fixture(name)), canvas = try canvas(document)
            canvas.displayIfNeeded()
            let time = ContinuousClock().measure {
                for _ in 0..<count {
                    canvas.insertText("x", replacementRange: NSRange(location: NSNotFound, length: 0))
                    canvas.displayIfNeeded()
                }
            }
            print("TIMING keystroke-to-paint \(name) lines=\(document.editor.lineCount) \(time / count)")
        }
    }
}
