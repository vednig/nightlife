import CNightlifeCore
import XCTest
@testable import NightlifeKit

/// The shell only asks for ranges; the whole layout is what they are checked against.
@MainActor private extension Document {
    func layout() throws -> DisplayList { try DisplayList(json: core.bytes { nl_doc_layout(core.ctx, handle, 0, $0) }) }
}

/// Runs against whichever core `scripts/test-kit.sh` links. Nothing here depends on the double.
@MainActor
final class KitTests: XCTestCase {
    static let core = try! Core()
    var core: Core { Self.core }

    static func fixture(_ name: String) throws -> Data {
        let apple = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        return try Data(contentsOf: apple.appendingPathComponent("UITests/Fixtures/\(name)"))
    }

    func open(_ name: String) throws -> EditorController { try EditorController(document: core.openDocx(Self.fixture(name))) }

    func text(_ editor: EditorController) throws -> [String] {
        try (0..<editor.document.paragraphCount()).map { try editor.document.paragraphText($0) }
    }

    /// Text people see names no other company's product.
    static func checkNames(_ error: NightlifeError) {
        for text in [error.errorDescription!, error.failureReason!] {
            XCTAssertNil(text.range(of: #"\b(Word|Office|Excel|PowerPoint|Microsoft|365)\b"#, options: .regularExpression), text)
        }
    }

    func testHandshakeAndRegistry() throws {
        XCTAssertEqual(Core.abiVersion >> 16, 1)
        let registry = try core.commands()
        for id in CommandID.allCases {
            XCTAssertNotNil(registry[id], id.rawValue)
            XCTAssertNotNil(registry.shortcut(id), id.rawValue)
        }
        XCTAssertEqual(registry.shortcut(.saveAs)?.display, "⇧⌘S")
        XCTAssertNil(Shortcut("-"))
        XCTAssertNil(Shortcut("F12"))
    }

    func testCorruptFileIsAFormatErrorWithAMessage() throws {
        XCTAssertThrowsError(try core.openDocx(Self.fixture("corrupt.docx"))) { error in
            guard case NightlifeError.format(let message) = error else { return XCTFail("\(error)") }
            XCTAssertFalse(message.isEmpty)
        }
        XCTAssertThrowsError(try core.openDocx(Data()))
    }

    func testClosedDocumentHandleIsRejected() throws {
        let document = try core.newDocument()
        try document.close()
        XCTAssertThrowsError(try document.paragraphCount()) { error in
            guard case NightlifeError.invalidHandle = error else { return XCTFail("\(error)") }
        }
    }

    func testFailedTransactionIsAborted() throws {
        let document = try core.newDocument()
        XCTAssertThrowsError(try document.transaction { txn in
            try txn.insert("kept?", paragraph: 0, byteOffset: 0)
            try txn.insert("x", paragraph: 0, byteOffset: 999)
        })
        XCTAssertEqual(try document.paragraphText(0), "")
        // A leaked transaction would make this begin fail.
        try document.transaction { try $0.insert("ok", paragraph: 0, byteOffset: 0) }
        XCTAssertEqual(try document.paragraphText(0), "ok")
    }

    func testOpenEditFormatSaveReopen() throws {
        let editor = try open("sample.docx")
        XCTAssertEqual(try text(editor)[0], "Night sky evenings")
        editor.move(.documentEnd)
        editor.insert("\nBring tea")
        editor.move(.wordLeft, extend: true)
        XCTAssertEqual(editor.selectedText, "tea")
        editor.toggle(.bold)
        XCTAssertTrue(editor.format.contains(.bold))

        let again = try EditorController(document: core.openDocx(editor.document.saveDocx()))
        XCTAssertEqual(try text(again), try text(editor))
        again.move(.documentEnd)
        again.move(.wordLeft, extend: true)
        XCTAssertEqual(again.selectedText, "tea")
        XCTAssertEqual(again.format, [.bold])
        again.select(anchor: TextPosition(para: 2, byte: 6), head: TextPosition(para: 2, byte: 18))
        XCTAssertEqual(again.selectedText, "warm clothes")
        XCTAssertEqual(again.format, [.bold])
    }

    func testUndoRedoRestoreText() throws {
        let editor = try EditorController(document: core.newDocument())
        XCTAssertFalse(editor.canUndo)
        editor.insert("one")
        editor.insert("\n")
        editor.insert("two")
        XCTAssertEqual(try text(editor), ["one", "two"])
        XCTAssertTrue(editor.undo())
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), ["one"])
        XCTAssertTrue(editor.redo())
        XCTAssertTrue(editor.redo())
        XCTAssertEqual(try text(editor), ["one", "two"])
        XCTAssertFalse(editor.redo())
        XCTAssertFalse(editor.canRedo)
    }

    func testDeleteAcrossParagraphsJoins() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("alpha\nbeta\ngamma")
        editor.select(anchor: TextPosition(para: 0, byte: 2), head: TextPosition(para: 2, byte: 3))
        editor.deleteBackward()
        XCTAssertEqual(try text(editor), ["alma"])
        XCTAssertEqual(editor.head, TextPosition(para: 0, byte: 2))
        editor.insert("\n")
        XCTAssertEqual(try text(editor), ["al", "ma"])
        editor.deleteBackward()
        XCTAssertEqual(try text(editor), ["alma"])
        editor.move(.left)
        editor.insert("\n")
        editor.move(.left)
        editor.deleteForward()
        XCTAssertEqual(try text(editor), ["alma"])
    }

    func testPastedControlCharactersAndSoftBreaks() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("a\u{01}b\r\nc\u{2028}d\te")
        XCTAssertEqual(try text(editor), ["ab", "c\u{0B}d\te"])
        editor.move(.lineStart)
        XCTAssertEqual(editor.head, TextPosition(para: 1, byte: 2), "the soft break starts a new line")
    }

    func testBackspaceRemovesAWholeCharacter() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("a👨‍👩‍👧e\u{301}")
        editor.deleteBackward()
        XCTAssertEqual(try text(editor), ["a👨‍👩‍👧"])
        editor.deleteBackward()
        XCTAssertEqual(try text(editor), ["a"])
    }

    func testStaysDirtyUntilMarkedSaved() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("x")
        _ = try editor.document.saveDocx()
        XCTAssertTrue(try editor.document.isDirty(), "making the bytes is not saving the file")
        try editor.document.markSaved()
        XCTAssertFalse(try editor.document.isDirty())
        editor.insert("y")
        XCTAssertTrue(try editor.document.isDirty())
    }

    func testWordMovementAndSelection() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("one, two!\nthree")
        func at(_ para: Int, _ byte: Int) -> TextPosition { TextPosition(para: para, byte: byte) }
        // Forward to the ends of words and back to their starts; spaces and punctuation are passed over.
        var p = at(0, 0), stops = [p]
        while p != editor.documentEnd { p = editor.destination(.wordRight, from: p); stops.append(p) }
        XCTAssertEqual(stops, [at(0, 0), at(0, 3), at(0, 8), at(0, 9), at(1, 0), at(1, 5)])
        var back = [p]
        while p != at(0, 0) { p = editor.destination(.wordLeft, from: p); back.append(p) }
        XCTAssertEqual(back, [at(1, 5), at(1, 0), at(0, 9), at(0, 5), at(0, 0)])

        editor.selectWord(at: at(0, 1)); XCTAssertEqual(editor.selectedText, "one")
        editor.selectWord(at: at(1, 5)); XCTAssertEqual(editor.selectedText, "three", "at the paragraph's end")
        // Double-click anywhere on a word, including the right half of its last letter.
        for (first, last, word) in [(0, 3, "one"), (5, 8, "two")] {
            let from = editor.caretRect(at(0, first)), to = editor.caretRect(at(0, last))
            for x in stride(from: from.minX + 0.2, to: to.minX - 0.1, by: 0.5) {
                editor.selectWord(at: CGPoint(x: x, y: from.midY))
                XCTAssertEqual(editor.selectedText, word, "\(x)")
            }
        }
    }

    func testClicksNeverLandInsideACharacter() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("a👨‍👩‍👧e\u{301}b")
        let edges: Set<Int> = [0, 1, 19, 22, 23]
        let line = editor.displayList.lines[0]
        let width = line.runs.reduce(0) { $0 + $1.w }
        var hit: Set<Int> = []
        for x in stride(from: 0, through: width + 5000, by: 250) {
            hit.insert(editor.position(at: CGPoint(x: Double(line.runs[0].x + x) / 1000, y: Double(line.y + 1000) / 1000)).byte)
        }
        XCTAssertEqual(hit, edges)
        XCTAssertEqual(editor.characterRange(atInputOffset: 3), NSRange(location: 1, length: 8))
        XCTAssertEqual(editor.characterRange(atInputOffset: 9), NSRange(location: 9, length: 2))
    }

    func testPlaceholders() throws {
        func list(_ blocks: String) throws -> DisplayList {
            try DisplayList(json: Data(#"{"v":1,"page":{"w":612000,"h":792000,"margin":72000},"pages":1,"lines":[]\#(blocks)}"#.utf8))
        }
        XCTAssertEqual(try list("").placeholders, [])
        let page = try list(#","blocks":[{"kind":"table","para_after":3,"y":120000,"h":24000,"label":"Table (3×2)"}]"#)
        XCTAssertEqual(page.placeholders.map(\.label), ["Table (3×2)"])
        XCTAssertEqual(page.rect(of: page.placeholders[0]), CGRect(x: 72, y: 120, width: 468, height: 24))

        // The box has to be visible: count dark pixels inside and outside it.
        let context = CGContext(data: nil, width: 612, height: 792, bitsPerComponent: 8, bytesPerRow: 612, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!
        context.translateBy(x: 0, y: 792); context.scaleBy(x: 1, y: -1)
        let renderer = PageRenderer(displayList: page, theme: .current(dark: false, highContrast: false))
        renderer.drawSheet(in: context, focused: false)
        renderer.drawPlaceholders(in: context, dirty: CGRect(x: 0, y: 0, width: 612, height: 792))
        let pixels = context.data!.assumingMemoryBound(to: UInt8.self)
        func dark(_ rows: Range<Int>) -> Int { rows.reduce(0) { sum, y in sum + (72..<540).filter { pixels[y * 612 + $0] < 128 }.count } }
        XCTAssertGreaterThan(dark(120..<144), 300)
        XCTAssertEqual(dark(0..<119) + dark(146..<700), 0)
    }

    func testBannerText() throws {
        func text(_ handling: [String], loss: Bool = false) throws -> String {
            let items = handling.map { #"{"construct":"c","count":1,"handling":"\#($0)","location":"l"}"# }.joined(separator: ",")
            return try FidelityReport(json: Data(#"{"format":"docx","level":"F1","preserved_parts":[],"unsupported":[\#(items)],"content_loss":\#(loss)}"#.utf8)).bannerText
        }
        XCTAssertEqual(try text(["placeholder-rendered"]), "Some content appears as a placeholder and is kept when you save.")
        XCTAssertEqual(try text(["placeholder-rendered", "not-rendered"]), "Some content appears as a placeholder and is kept when you save. Some isn’t shown.")
        XCTAssertEqual(try text(["not-rendered"]), "Some of this document isn’t shown.")
        XCTAssertEqual(try text(["placeholder-rendered"], loss: true), "Saving will remove parts of this document.")
        XCTAssertEqual(try text([]), "Some of this document isn’t shown.")
    }

    func testTypingFormatWithCollapsedCaret() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("plain ")
        editor.toggle(.bold)
        editor.toggle(.underline)
        editor.insert("loud")
        editor.select(anchor: TextPosition(para: 0, byte: 6), head: TextPosition(para: 0, byte: 10))
        XCTAssertEqual(editor.format, [.bold, .underline])
        editor.select(anchor: TextPosition(para: 0, byte: 0), head: TextPosition(para: 0, byte: 10))
        XCTAssertEqual(editor.format, [])
        editor.move(.documentEnd)
        editor.insert("\n")
        editor.insert("next")
        editor.move(.wordLeft, extend: true)
        XCTAssertEqual(editor.format, [.bold, .underline])
    }

    func testHitTestingInvertsCaretGeometry() throws {
        let editor = try open("sample.docx")
        XCTAssertGreaterThan(editor.displayList.lines.count, 5, "the long paragraph wraps")
        for line in editor.displayList.lines {
            for run in line.runs {
                XCTAssertEqual(run.advances.count, run.text.unicodeScalars.count)
                XCTAssertEqual(run.advances.reduce(0, +), run.w)
                for stop in run.caretStops {
                    let position = TextPosition(para: line.para, byte: stop.byte)
                    let rect = editor.caretRect(position)
                    XCTAssertEqual(editor.position(at: CGPoint(x: rect.minX, y: rect.midY)), position)
                }
            }
        }
    }

    func testVerticalMovementKeepsTheColumn() throws {
        let editor = try open("sample.docx")
        let start = editor.position(at: CGPoint(x: 300, y: editor.caretRect(TextPosition(para: 1, byte: 0)).midY))
        editor.select(anchor: start, head: start)
        let x = editor.caretRect(start).minX
        editor.move(.down)
        XCTAssertEqual(editor.head.para, 1)
        XCTAssertGreaterThan(editor.head, start)
        editor.move(.up)
        XCTAssertEqual(editor.caretRect(editor.head).minX, x, accuracy: 0.01)
        editor.move(.lineEnd)
        XCTAssertEqual(editor.lineIndex(of: editor.head), editor.lineIndex(of: start))
        editor.move(.lineStart, extend: true)
        XCTAssertTrue(editor.hasSelection)
    }

    /// Carlito has composed letters but no combining marks.
    func testDecomposedTextLooksLikeComposedText() throws {
        func page(_ text: String) throws -> (pixels: Data, ends: [CGFloat]) {
            let editor = try EditorController(document: core.newDocument())
            editor.insert(text)
            var p = TextPosition(para: 0, byte: 0), ends: [CGFloat] = [editor.caretRect(p).minX]
            while p != editor.documentEnd { p = editor.destination(.right, from: p); ends.append(editor.caretRect(p).minX) }
            let context = CGContext(data: nil, width: 612, height: 200, bitsPerComponent: 8, bytesPerRow: 612, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!
            context.translateBy(x: 0, y: 200); context.scaleBy(x: 1, y: -1)
            let renderer = PageRenderer(displayList: editor.displayList, theme: .current(dark: false, highContrast: false))
            renderer.drawSheet(in: context, focused: false)
            renderer.drawText(in: context, dirty: CGRect(x: 0, y: 0, width: 612, height: 200))
            return (Data(bytes: context.data!, count: 612 * 200), ends)
        }
        // The double measures scalars one by one, and an i is narrower than an ï.
        let isDouble = ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] == "fake"
        let composed = "Café Ångström señor" + (isDouble ? "" : " naïve"), decomposed = composed.decomposedStringWithCanonicalMapping
        XCTAssertNotEqual(Array(composed.utf8), Array(decomposed.utf8))
        let a = try page(composed), b = try page(decomposed)
        XCTAssertEqual(a.pixels, b.pixels)
        XCTAssertNotEqual(a.pixels, try page("Cafe Angstrom naive senor").pixels)
        XCTAssertEqual(a.ends, b.ends, "caret stops")
    }

    func testCompositionStaysOutOfTheDocumentUntilCommitted() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("ab")
        editor.move(.left)
        editor.setMarked("にほ", selection: NSRange(location: 2, length: 0))
        XCTAssertEqual(try text(editor), ["ab"])
        XCTAssertEqual(editor.inputText as String, "aにほb")
        XCTAssertEqual(editor.markedRange, NSRange(location: 1, length: 2))
        XCTAssertEqual(editor.inputSelection, NSRange(location: 3, length: 0))
        editor.insert("日本")
        XCTAssertEqual(try text(editor), ["a日本b"])
        XCTAssertNil(editor.marked)
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), ["ab"])
        editor.setMarked("x", selection: NSRange(location: 1, length: 0))
        editor.setMarked("", selection: NSRange(location: 0, length: 0))
        XCTAssertEqual(try text(editor), ["ab"])
    }

    func testUTF16MappingRoundTrips() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("é😀x\n\nぬ")
        for offset in [0, 1, 3, 4, 5, 6, 7] {
            XCTAssertEqual(editor.inputOffset(of: editor.position(atInputOffset: offset)), offset)
        }
        editor.insert("!", replacingInputRange: NSRange(location: 1, length: 2))
        XCTAssertEqual(try text(editor), ["é!x", "", "ぬ"])
    }

    func testReportForATable() throws {
        let editor = try open("table.docx")
        XCTAssertTrue(editor.report.unsupported.contains { $0.construct == "w:tbl" })
        let plain = try open("sample.docx").report
        XCTAssertFalse(plain.unsupported.contains { $0.construct == "w:tbl" })
        XCTAssertFalse(plain.contentLoss)
    }

    /// Every file in $NL_CORPUS_DIR either opens, survives an edit and reopens with the same text, or
    /// fails with a typed error. Names starting with 9 are the damaged and unsupported ones.
    func testCorpus() throws {
        guard let path = ProcessInfo.processInfo.environment["NL_CORPUS_DIR"] else { throw XCTSkip("NL_CORPUS_DIR is not set") }
        for name in try FileManager.default.contentsOfDirectory(atPath: path).sorted() {
            let data = try Data(contentsOf: URL(fileURLWithPath: path).appendingPathComponent(name))
            do {
                let editor = try EditorController(document: core.openDocx(data))
                let report = editor.report
                print("NOTE corpus \(name): opened, loss=\(report.contentLoss), unsupported=\(report.unsupported.map(\.construct))")
                XCTAssertFalse(name.hasPrefix("9"), name)
                editor.insert("Z")
                let again = try EditorController(document: core.openDocx(editor.document.saveDocx()))
                XCTAssertEqual(try text(again), try text(editor), name)
                XCTAssertTrue(try text(again)[0].hasPrefix("Z"), name)
            } catch let error as NightlifeError {
                print("NOTE corpus \(name): \(error)")
                Self.checkNames(error)
                XCTAssertTrue(name.hasPrefix("9"), "\(name): \(error)")
            }
        }
    }

    func testPagesStack() throws {
        let editor = try open("long.docx")
        let list = try editor.document.layout()
        XCTAssertGreaterThan(list.pages, 50)
        XCTAssertEqual(list.sheetHeight, list.pages * list.page.h)
        XCTAssertEqual(editor.displayList.sheetHeight, list.sheetHeight)
        XCTAssertLessThan(list.lines.last!.y + list.lines.last!.h, list.sheetHeight)
    }

    /// Whatever part of the layout is loaded, geometry must answer as if all of it were.
    func testWindowedLayoutAnswersLikeTheFullLayout() throws {
        let editor = try open("long.docx")
        let full = try editor.document.layout().lines
        func check(_ index: Int, _ note: String) {
            let line = full[index], position = TextPosition(para: line.para, byte: line.byteStart + 1)
            let rect = editor.caretRect(position)
            XCTAssertEqual(rect.minY, CGFloat(line.y) / 1000, "\(note), line \(index)")
            XCTAssertEqual(editor.position(at: CGPoint(x: rect.minX, y: rect.midY)), position, "\(note), line \(index)")
        }
        for top in [1_500_000, 0, full.last!.y / 2, full.last!.y - 100_000] {
            editor.show(top..<top + 700_000)
            XCTAssertLessThan(editor.displayList.lines.count, 150)
            XCTAssertTrue(editor.displayList.lines.allSatisfy { $0.y + $0.h > top - 350_000 && $0.y < top + 1_050_000 }, "one viewport of overscan at most")
            XCTAssertEqual(editor.displayList.lines.filter { $0.y >= top && $0.y < top + 700_000 }, full.filter { $0.y >= top && $0.y < top + 700_000 })
            for index in stride(from: 0, to: full.count, by: 97) + [0, 1, full.count - 1] { check(index, "top \(top)") }
        }
        // Down and up through the edges of the window and of pages, one line at a time.
        editor.show(0..<700_000)
        editor.select(anchor: TextPosition(para: 0, byte: 0), head: TextPosition(para: 0, byte: 0))
        for line in full[1...200] { editor.move(.down); XCTAssertEqual(editor.head, line.start) }
        for line in full[0...199].reversed() { editor.move(.up); XCTAssertEqual(editor.head, line.start) }
        XCTAssertEqual(editor.lineCount, full.count)
        XCTAssertEqual(editor.lineIndex(of: full[1234].start), 1234)
        // Select All draws only what is near the screen, without its ends.
        editor.selectAll()
        XCTAssertEqual(editor.format, [])
        editor.show(3_000_000..<3_700_000)
        let pieces = editor.pieces(from: editor.selectionStart, to: editor.selectionEnd)
        XCTAssertEqual(pieces.count, editor.displayList.lines.count)
        XCTAssertFalse(pieces.contains { $0.hasStart || $0.hasEnd })
    }

    func testFormatOfASelectionBeyondTheWindow() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert(Array(repeating: "line", count: 300).joined(separator: "\n"))
        editor.selectAll()
        editor.toggle(.bold)
        XCTAssertEqual(editor.format, [.bold])
        editor.select(anchor: TextPosition(para: 290, byte: 0), head: TextPosition(para: 290, byte: 4))
        editor.toggle(.bold)
        editor.selectAll()
        XCTAssertEqual(editor.format, [], "one plain word far below the window")
    }

    func testIncrementalTextMatchesTheCore() throws {
        let editor = try open("long.docx")
        func same(_ note: String) throws { XCTAssertEqual(editor.inputText as String, try text(editor).joined(separator: "\n"), note) }
        editor.select(anchor: TextPosition(para: 500, byte: 3), head: TextPosition(para: 503, byte: 2))
        editor.insert("é\n\n😀"); try same("replace")
        editor.deleteBackward(); editor.deleteBackward(); try same("join")
        editor.insert("\n"); try same("split")
        XCTAssertTrue(editor.undo()); try same("undo")
        XCTAssertTrue(editor.redo()); try same("redo")
        editor.setMarked("にほ", selection: NSRange(location: 2, length: 0))
        let at = editor.markedRange!.location
        XCTAssertEqual(editor.inputText(in: NSRange(location: at - 1, length: 4)), editor.inputText.substring(with: NSRange(location: at - 1, length: 4)))
    }

    /// Reflow (DR-0006): lines break to the room given, and typing never changes the width asked of the core.
    func testReflowWidthStaysConstantWhileTyping() throws {
        let editor = try open("long.docx")
        let changes = dlsym(UnsafeMutableRawPointer(bitPattern: -2), "nightlife_FAKE_width_changes")?.assumingMemoryBound(to: Int32.self)
        for room in [280_000, 560_000, 280_000] {
            editor.setTextWidth(room)
            XCTAssertEqual(Double(editor.displayList.page.textWidth), Double(room), accuracy: 500)
            for line in editor.displayList.lines {
                guard let last = line.runs.last else { continue }
                // A space at the end of a line may hang over.
                XCTAssertLessThanOrEqual(last.x + last.w - (last.text.last == " " ? last.advances.last! : 0), editor.displayList.page.margin + room + 500)
            }
        }
        let width = editor.displayList.page.w, before = changes?.pointee
        editor.select(anchor: TextPosition(para: 40, byte: 5), head: TextPosition(para: 40, byte: 5))
        for key in ["a", " ", "\n", "é"] {
            editor.insert(key); XCTAssertEqual(editor.displayList.page.w, width)
            editor.move(.down); editor.move(.documentEnd); editor.show(1_000_000..<1_700_000)
            XCTAssertEqual(editor.displayList.page.w, width)
        }
        editor.deleteBackward(); editor.undo(); editor.redo(); editor.toggle(.bold)
        _ = editor.lineCount
        editor.setTextWidth(280_000)
        XCTAssertEqual(editor.displayList.page.w, width)
        if let changes, let before { XCTAssertEqual(changes.pointee, before, "no other width was asked for in between") }
        editor.setTextWidth(nil)
        XCTAssertEqual(editor.displayList.page.w, 612_000)
    }

    /// Bold, Italic or Underline at a caret waits for the next text, also on an empty line. Moving the caret drops it.
    func testPendingFormatOnAnEmptyLine() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.toggle(.bold)
        editor.toggle(.italic)
        XCTAssertEqual(editor.format, [.bold, .italic])
        XCTAssertFalse(try editor.document.isDirty(), "nothing is sent until text is typed")
        editor.insert("a")
        editor.insert("b\n")
        XCTAssertEqual(editor.format, [.bold, .italic], "after Enter")
        editor.toggle(.bold)
        editor.insert("c")
        XCTAssertEqual(editor.format, [.italic])
        editor.toggle(.underline)
        editor.move(.left)
        editor.move(.right)
        XCTAssertEqual(editor.format, [.italic], "moving away drops it")
        editor.toggle(.underline)
        editor.setMarked("に", selection: NSRange(location: 1, length: 0))
        editor.insert("日")
        XCTAssertEqual(editor.format, [.italic, .underline], "composed text takes it too")

        let again = try EditorController(document: core.openDocx(editor.document.saveDocx()))
        XCTAssertEqual(try text(again), ["ab", "c日"])
        for (para, from, to, format) in [(0, 0, 2, [.bold, .italic]), (1, 0, 1, .italic), (1, 1, 4, [.italic, .underline])] as [(Int, Int, Int, TextFormat)] {
            again.select(anchor: TextPosition(para: para, byte: from), head: TextPosition(para: para, byte: to))
            XCTAssertEqual(again.format, format, again.selectedText)
        }
    }

    /// The real core refuses the commit that joins the first two paragraphs of this file (contract v1.4).
    func testRealCoreRefusesACommit() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        XCTAssertEqual(Core.abiVersion, UInt32(NL_ABI_MAJOR) << 16 | UInt32(NL_ABI_MINOR), "library and header are of one version")
        let reason = "This change can't be saved correctly, so it was not made. Nothing was changed."
        func lastError() throws -> String { String(decoding: try core.bytes { nl_ctx_last_error(core.ctx, $0) }, as: UTF8.self) }
        let editor = try open("refused-commit.docx"), document = editor.document
        let before = try text(editor), saved = try document.saveDocx()
        XCTAssertEqual(before.count, 3)
        XCTAssertEqual(before[0].utf8.count, 31)

        var txn: UInt64 = 0
        XCTAssertThrowsError(try document.transaction { txn = $0.handle; try $0.delete(paragraph: 0, byteOffset: 31, byteCount: 1) }) {
            guard case NightlifeError.unsupported(reason) = $0 else { return XCTFail("\($0)") }
        }
        // An abort here would fail and leave its own message, as this one does.
        XCTAssertEqual(try lastError(), reason, "the shell did not abort")
        XCTAssertEqual(nl_txn_abort(core.ctx, txn), NL_E_TXN_STATE)
        XCTAssertNotEqual(try lastError(), reason, "an abort would have been noticed")

        var errors: [Error] = [], redraws = 0
        editor.onError = { errors.append($0) }
        editor.onTextDidChange = { redraws += 1 }
        let start = TextPosition(para: 1, byte: 0)
        editor.select(anchor: start, head: start)
        editor.toggle(.bold)
        XCTAssertEqual(editor.format, [.bold])
        redraws = 0
        editor.deleteBackward()
        XCTAssertEqual(errors.count, 1)
        XCTAssertEqual((errors.first as? EditRefused)?.failureReason, reason)
        XCTAssertGreaterThan(redraws, 0)
        XCTAssertEqual(try text(editor), before)
        XCTAssertEqual(try document.saveDocx(), saved)
        XCTAssertFalse(try document.isDirty())
        XCTAssertFalse(editor.canUndo)
        XCTAssertEqual(editor.head, start)
        XCTAssertFalse(editor.hasSelection)
        XCTAssertEqual(editor.format, [.bold], "the pending format is kept")

        editor.insert("x") // every other edit works, and the kept format applies
        XCTAssertEqual(errors.count, 1)
        XCTAssertEqual(try text(editor), [before[0], "x" + before[1], before[2]])
        editor.move(.left, extend: true)
        XCTAssertEqual(editor.format, [.bold])
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), before)
    }

    private static let locked = "This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed."

    /// Contract v1.5: text in a bound or locked content control can't be changed. The transaction stays open, so the
    /// shell has to abort it. content-controls.docx is file 22 of the core's corpus.
    func testReadOnlyContentControls() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        let editor = try open("content-controls.docx"), document = editor.document
        let before = try text(editor), saved = try document.saveDocx()
        XCTAssertEqual(before, ["Report: Old Title.", "Customer Example Ltd pays.", "Approved wording and free text",
                                "Name: Click here to enter a name", "The control stays, its text is free"])

        // The contract itself: refused, still open, and still holding what it held.
        try document.transaction { txn in
            try txn.insert("My ", paragraph: 0, byteOffset: 0)
            XCTAssertThrowsError(try txn.insert("x", paragraph: 0, byteOffset: 15)) {
                guard case NightlifeError.unsupported(Self.locked) = $0 else { return XCTFail("\($0)") }
            }
        }
        XCTAssertEqual(try document.paragraphText(0), "My Report: Old Title.")
        XCTAssertTrue(try document.undo())

        var errors: [Error] = [], redraws = 0
        editor.onError = { errors.append($0) }
        editor.onTextDidChange = { redraws += 1 }
        func at(_ para: Int, _ byte: Int) -> TextPosition { TextPosition(para: para, byte: byte) }
        func select(_ from: TextPosition, _ to: TextPosition) { editor.select(anchor: from, head: to) }
        let bound = (at(0, 8), at(0, 17)), inside = at(0, 11), lockedText = at(2, 4)
        let edits: [(String, TextPosition, TextPosition, () -> Void)] = [
            ("type in bound text", inside, inside, { editor.insert("x") }),
            ("type in locked text", lockedText, lockedText, { editor.insert("x") }),
            ("Enter", inside, inside, { editor.insert("\n") }),
            ("Backspace", inside, inside, { editor.deleteBackward() }),
            ("forward delete", inside, inside, { editor.deleteForward() }),
            ("delete it all", bound.0, bound.1, { editor.deleteSelection() }),
            ("type over a part and free text", at(0, 2), inside, { editor.insert("x") }),
            ("bold", bound.0, bound.1, { editor.toggle(.bold) }),
            // The free text of the first paragraph is formatted before the second one is refused.
            ("bold over two paragraphs", at(1, 21), lockedText, { editor.toggle(.bold) }),
        ]
        for (name, anchor, head, edit) in edits {
            select(anchor, head)
            let format = editor.format
            errors = []; redraws = 0
            edit()
            XCTAssertEqual(errors.map { ($0 as? EditRefused)?.failureReason }, [Self.locked], name)
            XCTAssertGreaterThan(redraws, 0, name)
            XCTAssertEqual(try text(editor), before, name)
            XCTAssertEqual(editor.anchor, anchor, name)
            XCTAssertEqual(editor.head, head, name)
            XCTAssertEqual(editor.format, format, name)
            XCTAssertFalse(try document.isDirty(), name)
            XCTAssertEqual(try document.saveDocx(), saved, "\(name): nothing is left of it, and no transaction is open")
        }

        select(inside, inside)
        editor.toggle(.bold)
        errors = []
        editor.insert("x")
        XCTAssertEqual(errors.count, 1)
        XCTAssertEqual(editor.format, [.bold], "the pending format is kept")

        // At either edge typing goes beside the control, and other controls can be edited.
        errors = []
        for (place, typed) in [(bound.1, "R"), (bound.0, "L")] { select(place, place); editor.insert(typed) }
        select(at(3, 6), at(3, 32)); editor.insert("Kim")
        select(at(4, 0), at(4, 3)); editor.insert("This")
        XCTAssertEqual(errors.count, 0)
        XCTAssertEqual(try text(editor), ["Report: LOld TitleR.", before[1], before[2], "Name: Kim", "This control stays, its text is free"])
        XCTAssertEqual(try text(EditorController(document: core.openDocx(document.saveDocx()))), try text(editor))

        let report = editor.report
        XCTAssertEqual(report.bannerText, "Some of this document isn’t shown. Some text can’t be changed here.")
        let readOnly = try XCTUnwrap(report.unsupported.first { $0.construct == "w:sdt-read-only" })
        XCTAssertEqual(readOnly.count, 3)
        XCTAssertEqual(readOnly.name, "Locked or linked text")
        XCTAssertEqual(readOnly.handlingDescription, "Shown, but can’t be changed here")
    }

    /// Contract v1.5: a paragraph the core can't edit is a box between the others. crowded-paragraph.docx is file 26 of
    /// the core's corpus.
    func testOpaqueParagraphIsDrawnAsABox() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        let editor = try open("crowded-paragraph.docx")
        XCTAssertEqual(try text(editor), ["before", "after"])
        func check() throws {
            let list = editor.displayList, box = try XCTUnwrap(list.placeholders.first), frame = list.rect(of: box)
            XCTAssertEqual(list.placeholders.count, 1)
            XCTAssertEqual(box.label, "Paragraph — not editable in this version")
            XCTAssertGreaterThanOrEqual(box.y, list.lines[0].y + list.lines[0].h)
            XCTAssertLessThanOrEqual(box.y + box.h, list.lines[1].y)
            let size = CGSize(width: CGFloat(list.page.w) / 1000, height: CGFloat(list.page.h) / 1000), width = Int(size.width)
            let context = CGContext(data: nil, width: width, height: Int(size.height), bitsPerComponent: 8, bytesPerRow: width, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: 0)!
            context.translateBy(x: 0, y: size.height); context.scaleBy(x: 1, y: -1)
            let renderer = PageRenderer(displayList: list, theme: .current(dark: false, highContrast: false))
            renderer.drawSheet(in: context, focused: false)
            renderer.drawPlaceholders(in: context, dirty: CGRect(origin: .zero, size: size))
            let pixels = context.data!.assumingMemoryBound(to: UInt8.self), rows = Int(frame.minY) + 3..<Int(frame.maxY) - 3
            let label = rows.reduce(0) { sum, y in sum + (Int(frame.minX) + 3..<Int(frame.maxX) - 3).filter { pixels[y * width + $0] < 128 }.count }
            XCTAssertGreaterThan(label, 100, "the label is drawn in the box")
        }
        try check()
        editor.move(.documentEnd)
        editor.insert("!")
        editor.select(anchor: TextPosition(para: 0, byte: 6), head: TextPosition(para: 0, byte: 6))
        editor.insert("\nmore")
        XCTAssertEqual(try text(editor), ["before", "more", "after!"])
        let again = try EditorController(document: core.openDocx(editor.document.saveDocx()))
        XCTAssertEqual(try text(again), try text(editor))
        XCTAssertEqual(again.displayList.placeholders.map(\.label), ["Paragraph — not editable in this version"])
        XCTAssertEqual(again.report.contentNames.first, "Paragraphs")
        XCTAssertEqual(again.report.bannerText, "Some content appears as a placeholder and is kept when you save.")
    }

    /// Contract v1.5: a join can give up records of an earlier format. The report says so from then on, and the warning
    /// before a save names only what is lost. tracked-ends.docx is file 25 of the core's corpus.
    func testAJoinThatLosesContentIsReported() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        let editor = try open("tracked-ends.docx"), before = try text(editor), start = TextPosition(para: 2, byte: 0)
        XCTAssertFalse(editor.report.contentLoss)
        editor.select(anchor: start, head: start)
        editor.deleteBackward()
        XCTAssertEqual(try text(editor), ["a", "added linedeleted break", "moved here", "c"])
        XCTAssertTrue(editor.report.contentLoss)
        XCTAssertEqual(editor.report.bannerText, "Saving will remove parts of this document.")
        XCTAssertTrue(editor.report.lossWarning.hasSuffix("may be missing: Tracked changes."), editor.report.lossWarning)
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), before)
        XCTAssertFalse(editor.report.contentLoss, "undone, so nothing is lost")
    }

    /// Contract: a refused commit is already undone and closed, so no abort follows. The double refuses any
    /// edit on request, and counts aborts.
    func testRefusedCommitIsNotAborted() throws {
        func counter(_ name: String) -> UnsafeMutablePointer<Int32>? {
            dlsym(UnsafeMutableRawPointer(bitPattern: -2), name)?.assumingMemoryBound(to: Int32.self)
        }
        guard let refusals = counter("nightlife_FAKE_refused_commits"), let aborts = counter("nightlife_FAKE_aborts") else {
            throw XCTSkip("needs a core that refuses on request")
        }
        let editor = try EditorController(document: core.newDocument())
        editor.insert("keep this")
        var errors: [Error] = [], redraws = 0
        editor.onError = { errors.append($0) }
        editor.onTextDidChange = { redraws += 1 }
        let selection = (TextPosition(para: 0, byte: 5), TextPosition(para: 0, byte: 9)), before = aborts.pointee
        for edit in [{ editor.insert("x") }, { editor.insert("x\n") }, { editor.deleteBackward() }, { editor.toggle(.bold) }] as [() -> Void] {
            errors = []; redraws = 0
            editor.select(anchor: selection.0, head: selection.1)
            refusals.pointee = 1
            edit()
            XCTAssertEqual((errors.first as? EditRefused)?.failureReason, "This change can't be saved correctly, so it was not made. Nothing was changed.")
            XCTAssertEqual(errors.count, 1)
            XCTAssertGreaterThan(redraws, 0)
            XCTAssertEqual(try text(editor), ["keep this"])
            XCTAssertEqual(editor.selectedText, "this")
            XCTAssertEqual(editor.format, [])
        }
        editor.move(.documentEnd)
        editor.toggle(.bold)
        refusals.pointee = 1
        editor.insert("!")
        XCTAssertEqual(editor.format, [.bold], "the pending format is kept too")
        XCTAssertEqual(aborts.pointee, before)
        editor.insert("!")
        XCTAssertEqual(try text(editor), ["keep this!"])
        editor.move(.left, extend: true)
        XCTAssertEqual(editor.format, [.bold])
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), ["keep this"])
    }

    /// Reflow leaves out the pages' top and bottom margins, at the start and at every page break; Page keeps them.
    func testReflowRunsOnOverPageBreaks() throws {
        let editor = try open("long.docx")
        editor.setTextWidth(283_000)
        editor.show(0..<5_000_000)
        let list = editor.displayList, flow = SheetFlow(list, continuous: true), page = SheetFlow(list, continuous: false)
        XCTAssertEqual(list.lines[0].y, 72_000, "the core's lines include the margin")
        XCTAssertGreaterThan(Set(list.lines.map { $0.y / list.page.h }).count, 5, "several pages")
        print("NOTE last loaded line is shown at \(flow.shown(CGFloat(list.lines.last!.y) / 1000)) of \(flow.height)")
        XCTAssertEqual(flow.shown(72), 0)
        XCTAssertEqual(page.shown(72), 72)
        XCTAssertEqual(page.height, CGFloat(list.sheetHeight) / 1000)
        XCTAssertEqual(flow.height, CGFloat(list.pages * 648), accuracy: 0.001)
        for (line, next) in zip(list.lines, list.lines.dropFirst()) {
            let y = CGFloat(line.y) / 1000, h = CGFloat(line.h) / 1000
            XCTAssertEqual(flow.sheet(flow.shown(y)), y, accuracy: 0.001)
            XCTAssertEqual(flow.sheet(flow.shown(y + h / 2)), y + h / 2, accuracy: 0.001)
            let gap = flow.shown(CGFloat(next.y) / 1000) - flow.shown(y) - h
            XCTAssertTrue(gap > -0.01 && gap < h, "gap of \(gap) after line at \(y)")
            // What is drawn is where a touch looks for it.
            let shown = flow.shown(y)
            let piece = try XCTUnwrap(flow.pieces(0...flow.height).first { $0.shown.contains(shown + h / 2) }, "\(shown)")
            XCTAssertEqual(y - piece.offset, shown, accuracy: 0.001)
        }
        let pieces = flow.pieces(-10...2_000)
        XCTAssertEqual(pieces.count, 4)
        XCTAssertEqual(pieces.first?.shown.lowerBound, -10)
        XCTAssertEqual(pieces.last?.shown.upperBound, 2_000)
        for (a, b) in zip(pieces, pieces.dropFirst()) { XCTAssertEqual(a.shown.upperBound, b.shown.lowerBound) }
        XCTAssertEqual(page.pieces(-10...2_000).count, 1)
    }

    /// The largest accessibility text size leaves about 90 points for a line on a phone.
    func testLinesWrapAtTheLargestTextSize() throws {
        let editor = try open("sample.docx")
        editor.move(.documentEnd)
        editor.insert("\nDonaudampfschifffahrtsgesellschaftskapitän")
        editor.setTextWidth(90_000)
        editor.show(0..<5_000_000)
        let list = editor.displayList, end = list.page.margin + list.page.textWidth
        XCTAssertEqual(list.page.textWidth, 90_000, accuracy: 500)
        XCTAssertGreaterThan(list.lines.count, 20)
        for line in list.lines {
            guard let run = line.runs.last else { continue }
            let hanging = run.text.last == " " ? run.advances.last! : 0
            XCTAssertLessThanOrEqual(run.x + run.w - hanging, end + 1, run.text)
        }
    }

    /// The core refuses an edit that would make the document too large, and the document stays as it was.
    func testRefusedEditKeepsTheDocument() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        let editor = try EditorController(document: core.newDocument())
        var errors: [Error] = []
        editor.onError = { errors.append($0) }
        editor.insert("keep")
        editor.insert(String(repeating: "word ", count: 900_000))
        XCTAssertEqual(try text(editor), ["keep"])
        let error = try XCTUnwrap(errors.first as? LocalizedError)
        XCTAssertEqual(errors.count, 1)
        print("NOTE refused: \(error.errorDescription!) | \(error.failureReason!)")
        XCTAssertEqual(error.errorDescription, "NightWord couldn’t make that change.")
        XCTAssertTrue(error.failureReason!.contains("Nothing was changed."), "the core's own sentence")
        XCTAssertNil(core.trap)
        editor.insert("!")
        XCTAssertEqual(try text(editor), ["keep!"])
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), ["keep"], "the refused edit is not an undo step")
        XCTAssertEqual(errors.count, 1)
    }

    /// Typing and formatting in a paragraph over the core's limit are refused; deleting from it is not.
    func testRefusedEditsInAHugeParagraph() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        let editor = try open("huge-paragraph.docx")
        var errors: [Error] = []
        editor.onError = { errors.append($0) }
        let word = (TextPosition(para: 0, byte: 5), TextPosition(para: 0, byte: 9))
        let edits: [(String, () -> Void)] = [
            ("insert", { editor.select(anchor: word.0, head: word.0); editor.insert("x") }),
            ("format", { editor.select(anchor: word.0, head: word.1); editor.toggle(.bold) }),
        ]
        for (name, edit) in edits {
            errors = []
            edit()
            XCTAssertEqual(errors.count, 1, name)
            XCTAssertTrue(errors.first is EditRefused, "\(name): \(errors)")
            XCTAssertEqual(try editor.document.paragraphText(0).utf8.count, 3_500_000, name)
            XCTAssertFalse(try editor.document.isDirty(), name)
        }
        print("NOTE huge paragraph: \((errors.first as? EditRefused)?.failureReason ?? "-")")
        errors = []
        editor.select(anchor: word.0, head: word.1)
        editor.deleteBackward()
        XCTAssertEqual(try editor.document.paragraphText(0).utf8.count, 3_499_996)
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try editor.document.paragraphText(0).utf8.count, 3_500_000)
        editor.move(.documentEnd)
        editor.insert("!")
        XCTAssertEqual(try editor.document.paragraphText(1), "After it.!")
        XCTAssertEqual(errors.count, 0)
    }

    /// A word being composed isn't lost when the core won't take it, however the composition ends.
    func testRefusedEditKeepsTheComposition() throws {
        guard ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] != "fake" else { throw XCTSkip("the double has no limits") }
        let editor = try open("huge-paragraph.docx")
        var errors = 0
        editor.onError = { _ in errors += 1 }
        let caret = TextPosition(para: 0, byte: 5)
        editor.select(anchor: caret, head: caret)
        editor.setMarked("にほ", selection: NSRange(location: 2, length: 0))
        editor.insert("日本")
        XCTAssertEqual(editor.marked?.text, "日本")
        XCTAssertEqual(errors, 1)
        XCTAssertFalse(editor.commitMarked(retry: false))
        XCTAssertEqual(errors, 1, "the alert taking the focus doesn't bring up another")
        let ways: [(String, () -> Void)] = [
            ("move", { editor.move(.documentEnd) }), ("select", { editor.selectAll() }), ("bold", { editor.toggle(.bold) }),
            ("undo", { editor.undo() }), ("replace", { editor.insert("日本", replacingInputRange: editor.markedRange!) }),
        ]
        for (index, way) in ways.enumerated() {
            way.1()
            XCTAssertEqual(editor.marked?.text, "日本", way.0)
            XCTAssertEqual(editor.head, caret, way.0)
            XCTAssertEqual(errors, index + 2, way.0)
        }
        XCTAssertFalse(try editor.document.isDirty())
        editor.deleteBackward()
        XCTAssertNil(editor.marked)
        editor.move(.documentEnd)
        editor.setMarked("に", selection: NSRange(location: 1, length: 0))
        XCTAssertTrue(editor.commitMarked())
        XCTAssertEqual(try editor.document.paragraphText(1), "After it.に")
        XCTAssertEqual(errors, ways.count + 1)
    }

    /// Contract: one nl_txn_delete_text for the whole range, each paragraph break counted as one byte.
    func testDeletingAcrossParagraphsIsOneCall() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("añb\n\ncd\nefg")
        editor.select(anchor: TextPosition(para: 3, byte: 1), head: TextPosition(para: 0, byte: 1))
        let count = dlsym(UnsafeMutableRawPointer(bitPattern: -2), "nightlife_FAKE_deletes")?.assumingMemoryBound(to: Int32.self)
        let before = count?.pointee
        editor.deleteBackward()
        XCTAssertEqual(try text(editor), ["afg"])
        XCTAssertEqual(editor.head, TextPosition(para: 0, byte: 1))
        if let count, let before { XCTAssertEqual(count.pointee, before + 1) }
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(try text(editor), ["añb", "", "cd", "efg"], "one undo step")
    }

    /// Traps each core call of an edit in turn. Afterwards only the free of the context may reach the core.
    func testNothingIsSentAfterATrap() throws {
        typealias Arm = @convention(c) (Int32) -> Void
        typealias Count = @convention(c) () -> Int32
        let global = UnsafeMutableRawPointer(bitPattern: -2) // RTLD_DEFAULT
        guard let arm = dlsym(global, "nightlife_FAKE_trap_in").map({ unsafeBitCast($0, to: Arm.self) }),
              let after = dlsym(global, "nightlife_FAKE_calls_after_trap").map({ unsafeBitCast($0, to: Count.self) }),
              let freed = dlsym(global, "nightlife_FAKE_lost_contexts_freed").map({ unsafeBitCast($0, to: Count.self) })
        else { throw XCTSkip("only the test double can trap on request") }
        defer { arm(0) }
        RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.05)) // documents earlier tests left to close
        var calls: Int32 = 0
        while true {
            calls += 1
            arm(0)
            let core = try Core()
            var editor: EditorController? = try EditorController(document: core.newDocument())
            var errors: [Error] = []
            editor!.onError = { errors.append($0) }
            arm(calls)
            editor!.insert("a\nb")
            _ = editor!.move(.left)
            _ = try? core.openDocx(Data([1])) // fails, so the engine's message is read as well
            _ = try? editor!.document.saveDocx()
            if after() < 0 { break } // more calls than the edit makes
            editor!.show(0..<100)
            for _ in 0..<3 { _ = editor!.caretRect(TextPosition(para: 0, byte: 0)) }
            editor = nil // closes the document, on the next turn of the main queue
            RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.002))
            XCTAssertEqual(after(), 0, "call \(calls) trapped")
            XCTAssertNotNil(core.trap)
            // Only that context is lost: closing the document and opening another works.
            let next = try EditorController(document: Core().newDocument())
            next.insert("ok")
            XCTAssertEqual(try text(next), ["ok"])
            for error in errors { guard case NightlifeError.trap = error else { XCTFail("\(error)"); continue } }
        }
        arm(0)
        RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.05))
        XCTAssertEqual(freed(), calls - 1, "each lost context is released once")
        print("NOTE trapped at each of \(calls - 1) calls")
        XCTAssertGreaterThan(calls, 20)
    }

    /// NL_E_INTERNAL without a trap leaves the context valid, so the document must be left alone.
    func testAnInternalErrorIsNotATrap() throws {
        guard let failing = dlsym(UnsafeMutableRawPointer(bitPattern: -2), "nightlife_FAKE_failing_saves")?.assumingMemoryBound(to: Int32.self)
        else { throw XCTSkip("only the test double can fail a save on request") }
        let core = try Core(), editor = try EditorController(document: core.newDocument())
        var errors: [Error] = []
        editor.onError = { errors.append($0) }
        editor.insert("abc")
        failing.pointee = 1
        XCTAssertThrowsError(try editor.document.saveDocx()) { error in
            guard case NightlifeError.internal = error else { return XCTFail("\(error)") }
            XCTAssertEqual((error as? LocalizedError)?.failureReason, "The document could not be saved. Nothing was written.")
        }
        XCTAssertNil(core.trap)
        XCTAssertTrue(try editor.document.isDirty())
        editor.insert("d")
        XCTAssertEqual(try text(editor), ["abcd"])
        XCTAssertTrue(editor.undo())
        XCTAssertEqual(errors.count, 0)
        let again = try core.openDocx(editor.document.saveDocx())
        XCTAssertEqual(try again.paragraphText(0), "abc")
    }

    /// The engine writes sentences for people about files it can't read and its own failures. Its other
    /// messages, codes and element names are for the log and the technical details only.
    func testMessagesAreForPeople() throws {
        let internals = "damaged ZIP package: Error.Malformed"
        for name in ["corrupt.docx", "sample.docx"] {
            do { _ = try core.openDocx(name == "corrupt.docx" ? Self.fixture(name) : Self.fixture(name).prefix(900)) } catch let error as NightlifeError {
                XCTAssertEqual(error.failureReason, error.message, "the core's own sentence")
                Self.checkNames(error)
                print("NOTE \(name): \(error.errorDescription!) | \(error.failureReason!)")
            }
        }
        for status in Int32(1)...12 where ![NL_E_FORMAT, NL_E_UNSUPPORTED, NL_E_INTERNAL].contains(status) {
            let error = NightlifeError(status: status, message: internals)
            Self.checkNames(error)
            for text in [error.errorDescription, error.failureReason, (error as NSError).localizedDescription] {
                let text = try XCTUnwrap(text)
                XCTAssertTrue(text.hasSuffix("."), text)
                for word in ["Error", "Malformed", "ZIP", "engine", "status", "handle", "offset", "Word."] { XCTAssertFalse(text.contains(word), text) }
            }
        }
        let table = try open("table.docx").report
        XCTAssertEqual(table.contentNames, ["Tables"])
        XCTAssertFalse(table.lossWarning.contains("w:"))
    }

    /// A soft break at the end of a paragraph opens an empty line, and the caret belongs there.
    func testCaretAfterATrailingSoftBreak() throws {
        let editor = try EditorController(document: core.newDocument())
        editor.insert("abc\u{0B}")
        let top = editor.caretRect(TextPosition(para: 0, byte: 0)).minY, end = editor.caretRect(editor.documentEnd).minY
        print("NOTE trailing soft break: caret moves down \(end - top)")
        XCTAssertEqual(editor.caretRect(TextPosition(para: 0, byte: 2)).minY, top)
    }

    func testFontsRegister() { XCTAssertEqual(FontBook.missing, []) }

    func testFocusRingContrast() {
        func luminance(_ c: CGColor) -> Double {
            let k = c.components!.prefix(3).map { v -> Double in v <= 0.03928 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4) }
            return 0.2126 * k[0] + 0.7152 * k[1] + 0.0722 * k[2]
        }
        func ratio(_ a: CGColor, _ b: CGColor) -> Double {
            let (x, y) = (luminance(a), luminance(b))
            return (max(x, y) + 0.05) / (min(x, y) + 0.05)
        }
        for dark in [false, true] {
            for contrast in [false, true] {
                let t = PageTheme.current(dark: dark, highContrast: contrast)
                XCTAssertGreaterThanOrEqual(ratio(t.accent, t.canvas), 3)
                XCTAssertGreaterThanOrEqual(ratio(t.text, t.sheet), 7)
                XCTAssertGreaterThanOrEqual(ratio(t.text, t.selection), 4.5)
            }
        }
    }

    /// Not a budget gate: prints the G1 cost of one keystroke in a long document.
    func testReportsKeystrokeCostInALongDocument() throws {
        print("NOTE abi=\(String(Core.abiVersion, radix: 16))")
        let clock = ContinuousClock()
        var editor: EditorController!
        let opened = try clock.measure { editor = try open("long.docx") }
        let typed = clock.measure { for _ in 0..<5 { editor.insert("x") } }
        print("TIMING core=\(ProcessInfo.processInfo.environment["NL_CORE_UNDER_TEST"] ?? "?") lines=\(editor.lineCount) open+layout=\(opened) keystroke=\(typed / 5)")
        XCTAssertGreaterThan(editor.lineCount, 1000)
    }
}
