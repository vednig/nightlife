import NightlifeKit
import XCTest
@testable import NightWordMobile

/// Runs inside the iOS app, on the real scroll view, where the width asked of the core can be read.
@MainActor
final class MobileHostedTests: XCTestCase {
    private var window: UIWindow!
    private var scroll: MobileCanvasScrollView!
    private var editor: EditorController!

    private func show(_ mode: PageMode, _ size: CGSize) throws {
        let url = try XCTUnwrap(Bundle(for: Self.self).url(forResource: "long", withExtension: "docx", subdirectory: "Fixtures"))
        editor = try EditorController(document: Core().openDocx(Data(contentsOf: url)))
        scroll = MobileCanvasScrollView(editor: editor, mode: mode)
        let scene = try XCTUnwrap(UIApplication.shared.connectedScenes.first as? UIWindowScene)
        window = UIWindow(windowScene: scene)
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

    func testPageViewOnAWideScreen() throws {
        try show(.page, CGSize(width: 834, height: 1000))
        XCTAssertEqual(width, 612_000)
        XCTAssertEqual(scroll.canvas.scale, 1)
        XCTAssertEqual(scroll.contentSize.width, 834)
    }
}
