import CNightlifeCore
@testable import NightlifeKit
import XCTest
@testable import NightWordMobile

/// Runs inside the iOS app, on the real scroll view, where the width asked of the core can be read.
@MainActor
final class MobileHostedTests: XCTestCase {
    private var window: UIWindow!
    private var scroll: MobileCanvasScrollView!
    private var editor: EditorController!

    private func show(_ mode: PageMode, _ size: CGSize, file: String = "long", text: UIContentSizeCategory = .large) throws {
        let url = try XCTUnwrap(Bundle(for: Self.self).url(forResource: file, withExtension: "docx", subdirectory: "Fixtures"))
        editor = try EditorController(document: Core().openDocx(Data(contentsOf: url)))
        scroll = MobileCanvasScrollView(editor: editor, mode: mode)
        let scene = try XCTUnwrap(UIApplication.shared.connectedScenes.first as? UIWindowScene)
        window = UIWindow(windowScene: scene)
        window.traitOverrides.preferredContentSizeCategory = text // whatever the simulator is set to
        window.rootViewController = UIViewController()
        window.rootViewController!.view.addSubview(scroll)
        window.isHidden = false
        resize(size)
    }

    override func tearDown() {
        window?.isHidden = true
        window = nil
    }

    private func resize(_ size: CGSize) { scroll.frame = CGRect(origin: .zero, size: size); layOut() }

    private func layOut() {
        scroll.setNeedsLayout()
        for _ in 0..<3 { scroll.layoutIfNeeded() }
    }

    private var width: Int { editor.displayList.page.w }

    /// The right end of the longest line on screen; a space at the end of a line may hang over.
    private var textEnd: CGFloat {
        editor.displayList.lines.compactMap { line in
            line.runs.last.map { CGFloat($0.x + $0.w - ($0.text.last == " " ? $0.advances.last! : 0)) / 1000 }
        }.map { scroll.canvas.onPage(CGRect(x: $0, y: 0, width: 0, height: 0)).minX }.max() ?? 0
    }

    /// Puts the version of the core inside the app in the log, and finds a library that doesn't fit its header.
    func testCoreMatchesItsHeader() {
        print("NOTE core ABI \(Core.abiVersion >> 16).\(Core.abiVersion & 0xffff), built for \(NL_ABI_MAJOR).\(NL_ABI_MINOR)")
        XCTAssertEqual(Core.abiVersion, UInt32(NL_ABI_MAJOR) << 16 | UInt32(NL_ABI_MINOR))
    }

    func testReflowFitsTheScreenAndTypingKeepsTheWidth() throws {
        try show(.reflow, CGSize(width: 393, height: 700))
        XCTAssertNotEqual(width, 612_000)
        XCTAssertEqual(scroll.contentSize.width, 393, "nothing to pan to sideways")
        XCTAssertLessThanOrEqual(textEnd, 393 - 8 + 1)
        XCTAssertGreaterThan(textEnd, 393 * 0.8, "lines use the screen")
        XCTAssertEqual(scroll.canvas.scale, 4 / 3, accuracy: 0.001)

        let before = width, widths = NSMutableSet()
        XCTAssertTrue(scroll.canvas.becomeFirstResponder())
        for key in "Typing a long line that has to wrap, more than once, on a narrow screen.\nAnd a new paragraph. é" {
            scroll.canvas.insertText(String(key))
            layOut()
            widths.add(width)
        }
        for _ in 0..<30 { scroll.canvas.deleteBackward(); layOut(); widths.add(width) }
        resize(CGSize(width: 393, height: 380)) // the keyboard arrives
        widths.add(width)
        scroll.contentOffset.y = 20_000
        layOut()
        widths.add(width)
        XCTAssertEqual(widths, [before])
    }

    func testOnlyRotationZoomEndAndViewChangeTheWidth() throws {
        try show(.reflow, CGSize(width: 393, height: 700))
        let portrait = width
        resize(CGSize(width: 852, height: 340))
        XCTAssertGreaterThan(width, portrait)
        XCTAssertLessThanOrEqual(textEnd, 852 - 24 + 1)
        resize(CGSize(width: 393, height: 700))
        XCTAssertEqual(width, portrait)

        // A line in the middle stays at the top through a zoom.
        scroll.contentOffset.y = 30_000
        layOut()
        let top = scroll.canvas.text(at: scroll.bounds.origin).position
        for _ in 0..<5 { scroll.zoom(by: 1.1, around: CGPoint(x: 100, y: scroll.bounds.minY)); layOut() }
        XCTAssertEqual(width, portrait, "not while the fingers move")
        scroll.zoomEnded()
        layOut()
        XCTAssertLessThan(width, portrait, "larger text, shorter lines")
        XCTAssertLessThanOrEqual(textEnd, 393 - 8 + 1)
        XCTAssertEqual(scroll.canvas.text(at: CGPoint(x: 8, y: scroll.bounds.minY + 1)).position.para, top.para)

        scroll.mode = .page
        layOut()
        XCTAssertEqual(width, 612_000)
        XCTAssertEqual(scroll.canvas.text(at: CGPoint(x: scroll.bounds.minX + 8, y: scroll.bounds.minY + 1)).position.para, top.para)
        for _ in 0..<5 { scroll.zoom(by: 1.2, around: CGPoint(x: 100, y: scroll.bounds.minY)) }
        scroll.zoomEnded()
        layOut()
        XCTAssertEqual(width, 612_000, "Page view only magnifies")
        scroll.mode = .reflow
        layOut()
        XCTAssertEqual(width, portrait, "back at the usual size")
    }

    /// Changes the text size while the document is open. Nothing here tells the canvas directly. `atOnce` lays out
    /// before the next frame, when the scroll view has the new setting and the canvas inside it may not yet.
    private func choose(_ category: UIContentSizeCategory, atOnce: Bool) {
        window.traitOverrides.preferredContentSizeCategory = category
        if atOnce { window.updateTraitsIfNeeded(); return layOut() }
        let limit = Date(timeIntervalSinceNow: 2)
        while scroll.traitCollection.preferredContentSizeCategory != category, Date() < limit { RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.02)) }
        XCTAssertEqual(scroll.traitCollection.preferredContentSizeCategory, category)
        RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.05))
        layOut()
    }

    /// The real core refuses the commit that joins the first two paragraphs of this file (contract v1.4).
    func testRefusedCommit() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        try show(.reflow, CGSize(width: 393, height: 700), file: "refused-commit")
        let document = editor.document, core = document.core
        let reason = "This change can't be saved correctly, so it was not made. Nothing was changed."
        func lastError() throws -> String { String(decoding: try core.bytes { nl_ctx_last_error(core.ctx, $0) }, as: UTF8.self) }
        func text() throws -> [String] { try (0..<document.paragraphCount()).map { try document.paragraphText($0) } }
        let before = try text(), saved = try document.saveDocx()
        XCTAssertThrowsError(try document.transaction { try $0.delete(paragraph: 0, byteOffset: 31, byteCount: 1) }) {
            guard case NightlifeError.unsupported(reason) = $0 else { return XCTFail("\($0)") }
        }
        XCTAssertEqual(try lastError(), reason, "an abort would have left its own error")

        var errors: [Error] = []
        editor.onError = { errors.append($0) }
        XCTAssertTrue(scroll.canvas.becomeFirstResponder())
        let start = TextPosition(para: 1, byte: 0)
        editor.select(anchor: start, head: start)
        editor.toggle(.bold)
        let canvas = scroll.canvas, caret = canvas.selectedTextRange!.start
        let lineBreak = canvas.textRange(from: canvas.position(from: caret, offset: -1)!, to: caret)
        canvas.selectedTextRange = lineBreak // the system does this for Backspace, just before
        canvas.deleteBackward()
        layOut()
        XCTAssertEqual(errors.map { ($0 as? EditRefused)?.failureReason }, [reason])
        XCTAssertEqual(try text(), before)
        XCTAssertEqual(try document.saveDocx(), saved)
        XCTAssertFalse(try document.isDirty())
        XCTAssertFalse(editor.hasSelection, "the user selected nothing")
        XCTAssertEqual(editor.head, start)
        XCTAssertEqual(editor.format, [.bold], "the pending format is kept")

        canvas.selectedTextRange = lineBreak // the user does this, some time before
        RunLoop.main.run(until: Date(timeIntervalSinceNow: 0.05))
        canvas.deleteBackward()
        XCTAssertEqual(errors.count, 2)
        XCTAssertEqual(editor.selectedText, "\n", "the user's own selection stays")
        editor.select(anchor: start, head: start)
        editor.toggle(.bold)
        scroll.canvas.insertText("x")
        XCTAssertEqual(try text(), [before[0], "x" + before[1], before[2]])
        XCTAssertEqual(errors.count, 2)
    }

    /// Text that is bound to data or locked can't be changed (contract v1.5), nor by the way the system does a Backspace.
    func testReadOnlyControl() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        try show(.reflow, CGSize(width: 393, height: 700), file: "content-controls")
        let canvas = scroll.canvas, document = editor.document, inside = TextPosition(para: 0, byte: 11)
        let reason = "This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed."
        var errors: [Error] = []
        editor.onError = { errors.append($0) }
        XCTAssertTrue(canvas.becomeFirstResponder())
        editor.select(anchor: inside, head: inside)
        editor.toggle(.bold)
        let caret = canvas.selectedTextRange!.start
        let edits: [() -> Void] = [{ canvas.insertText("x") }, {
            canvas.selectedTextRange = canvas.textRange(from: canvas.position(from: caret, offset: -1)!, to: caret)
            canvas.deleteBackward()
        }]
        for edit in edits {
            errors = []
            edit()
            layOut()
            XCTAssertEqual(errors.map { ($0 as? EditRefused)?.failureReason }, [reason])
            XCTAssertEqual(try document.paragraphText(0), "Report: Old Title.")
            XCTAssertFalse(try document.isDirty())
            XCTAssertFalse(editor.hasSelection)
            XCTAssertEqual(editor.head, inside)
            XCTAssertEqual(editor.format, [.bold], "the pending format is kept")
        }
    }

    /// A paragraph the core can't edit is a labelled box between the others in both views (contract v1.5).
    func testOpaqueParagraph() throws {
        try XCTSkipIf(Engine.isTestDouble, "the double has no limits")
        try show(.reflow, CGSize(width: 393, height: 700), file: "crowded-paragraph")
        for mode in [PageMode.reflow, .page] {
            scroll.mode = mode
            layOut()
            let box = try XCTUnwrap(scroll.canvas.placeholders.first)
            XCTAssertEqual(box.label, "Paragraph — not editable in this version")
            XCTAssertGreaterThanOrEqual(box.frame.minY, scroll.canvas.frame(of: TextPosition(para: 0, byte: 0)).maxY - 1)
            XCTAssertLessThanOrEqual(box.frame.maxY, scroll.canvas.frame(of: TextPosition(para: 1, byte: 0)).minY + 1)
            XCTAssertEqual(scroll.accessibilityElements?.count, 2, "the page and the box")
        }
    }

    /// How tall the first line near the top of the screen is, and how wide its first letter.
    private var glyph: CGSize {
        let line = editor.displayList.lines[0]
        return scroll.canvas.onPage(CGRect(x: 0, y: CGFloat(line.y) / 1000, width: CGFloat(line.runs[0].advances[0]) / 1000, height: CGFloat(line.h) / 1000)).size
    }

    /// APL-01: the document's text follows the system's text size and still fits the screen.
    func testTextSizeSettingEnlargesTheDocument() throws { try enlarge(atOnce: false) }

    func testTextSizeSettingAppliesAtOnce() throws { try enlarge(atOnce: true) }

    private func enlarge(atOnce: Bool) throws {
        let screen = CGSize(width: 393, height: 700)
        try show(.reflow, screen)
        let usual = glyph, usualWidth = width
        var last = usual
        for category in [UIContentSizeCategory.extraExtraExtraLarge, .accessibilityMedium, .accessibilityExtraExtraExtraLarge] {
            choose(category, atOnce: atOnce)
            XCTAssertGreaterThan(glyph.height, last.height * 1.1, category.rawValue)
            XCTAssertGreaterThan(glyph.width, last.width * 1.1, category.rawValue)
            XCTAssertLessThan(width, usualWidth, "larger text, shorter lines")
            XCTAssertLessThanOrEqual(textEnd, 393 - 8 + 1, category.rawValue)
            XCTAssertEqual(scroll.contentSize.width, 393, "nothing to pan to sideways")
            last = glyph
        }
        print("NOTE text size: line height \(usual.height) -> \(last.height) points, core width \(usualWidth) -> \(width)")
        XCTAssertGreaterThan(last.height, usual.height * 2.5)

        let before = width, widths = NSMutableSet()
        XCTAssertTrue(scroll.canvas.becomeFirstResponder())
        let end = scroll.canvas.endOfDocument
        scroll.canvas.selectedTextRange = scroll.canvas.textRange(from: end, to: end)
        for key in "Typing at the largest size.\nMore" { scroll.canvas.insertText(String(key)); layOut(); widths.add(width) }
        scroll.canvas.deleteBackward(); layOut(); widths.add(width)
        XCTAssertEqual(widths, [before], "typing never changes the width")
        XCTAssertEqual(scroll.canvas.caretRect(for: scroll.canvas.endOfDocument).width, 2)

        scroll.mode = .page
        layOut()
        XCTAssertEqual(width, 612_000, "Page view stays available, with the document's own lines")
        scroll.mode = .reflow
        layOut()
        XCTAssertEqual(width, before)
        choose(.large, atOnce: atOnce)
        XCTAssertEqual(width, usualWidth)
        if !atOnce { XCTAssertGreaterThan(scroll.contentOffset.y, 0, "still where the user was typing") } // scrolling there takes a frame
        scroll.contentOffset = .zero // to measure the first line again
        layOut()
        XCTAssertEqual(glyph, usual)
    }

    /// Page view keeps the document's lines, so it grows only until they fill the screen.
    func testTextSizeSettingInPageView() throws {
        try show(.page, CGSize(width: 834, height: 1000), text: .accessibilityExtraExtraExtraLarge)
        XCTAssertEqual(width, 612_000)
        XCTAssertEqual(scroll.canvas.scale, (834 - 48) / 468, accuracy: 0.001)
        XCTAssertGreaterThanOrEqual(scroll.canvas.onPage(CGRect(x: 72, y: 72, width: 468, height: 1)).minX - scroll.contentOffset.x, 0)
        XCTAssertLessThanOrEqual(scroll.canvas.onPage(CGRect(x: 72, y: 72, width: 468, height: 1)).maxX - scroll.contentOffset.x, 834)
    }

    /// APL-02: no page margins in Reflow, at the start or at a page break, and touches find the text where it is.
    func testReflowHasNoPageMargins() throws {
        try show(.reflow, CGSize(width: 393, height: 700))
        let canvas = scroll.canvas
        XCTAssertEqual(editor.displayList.page.margins?.top, 72_000)
        func frame(_ para: Int) -> CGRect { canvas.frame(of: TextPosition(para: para, byte: 0)) }
        XCTAssertEqual(frame(0).minY, 8, accuracy: 0.01, "the first line begins at the gutter")
        for para in 0..<60 { // over three page breaks
            let box = frame(para), next = frame(para + 1)
            XCTAssertLessThan(next.minY - box.minY, box.height * 7, "no blank band after paragraph \(para)")
            XCTAssertEqual(canvas.text(at: CGPoint(x: box.minX + 1, y: box.midY)).position, TextPosition(para: para, byte: 0))
            let position = canvas.closestPosition(to: CGPoint(x: box.minX + 1, y: box.midY))!
            XCTAssertEqual(canvas.caretRect(for: position).minY, box.minY, accuracy: 0.01)
        }
        scroll.mode = .page
        layOut()
        XCTAssertEqual(frame(0).minY, 8 + 72 * canvas.scale, accuracy: 0.01, "Page view keeps the margin")
    }

    func testPageViewOnAWideScreen() throws {
        try show(.page, CGSize(width: 834, height: 1000))
        XCTAssertEqual(width, 612_000)
        XCTAssertEqual(scroll.canvas.scale, 1)
        XCTAssertEqual(scroll.contentSize.width, 834)
    }
}
