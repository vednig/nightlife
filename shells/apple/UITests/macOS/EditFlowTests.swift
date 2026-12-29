import XCTest

/// Drives the real app through its menus, panels and keyboard.
final class EditFlowTests: XCTestCase {
    private var app: XCUIApplication!
    private var folder: URL!
    private var canvas: XCUIElement { app.windows.firstMatch.textViews["document.canvas"] }

    override func setUpWithError() throws {
        continueAfterFailure = false
        // The runner is sandboxed; its own temporary folder is one it can both write and check.
        folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        app = XCUIApplication()
        app.launchArguments = ["-ApplePersistenceIgnoreState", "YES"]
        app.launch()
        XCTAssertTrue(canvas.waitForExistence(timeout: 10))
    }

    override func tearDown() {
        app.terminate()
        try? FileManager.default.removeItem(at: folder)
    }

    private func fixture(_ name: String) throws -> URL {
        let source = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().appendingPathComponent("Fixtures/\(name)")
        let copy = folder.appendingPathComponent(name)
        try Data(contentsOf: source).write(to: copy)
        return copy
    }

    private func attach(_ name: String) {
        let shot = XCTAttachment(screenshot: app.windows.firstMatch.screenshot())
        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }

    private func open(_ url: URL) {
        app.typeKey("o", modifierFlags: .command)
        XCTAssertTrue(app.dialogs.firstMatch.waitForExistence(timeout: 5))
        app.typeKey("g", modifierFlags: [.command, .shift])
        app.typeText(url.path + "\r")
        app.typeText("\r")
    }

    private var text: String { canvas.value as? String ?? "" }

    func testOpenTypeBoldUndoSaveAsReopen() throws {
        open(try fixture("sample.docx"))
        XCTAssertTrue(app.windows["sample.docx"].waitForExistence(timeout: 5))
        XCTAssertTrue(text.hasPrefix("Night sky evenings"))
        attach("1-opened")

        app.typeKey(.downArrow, modifierFlags: .command)
        app.typeText("\rBring tea")
        XCTAssertTrue(text.hasSuffix("\nBring tea"))
        app.typeKey(.leftArrow, modifierFlags: [.option, .shift])
        app.typeKey("b", modifierFlags: .command)
        XCTAssertTrue(app.buttons["format.bold"].firstMatch.isSelected)
        attach("2-bold")

        app.typeKey("z", modifierFlags: .command)
        XCTAssertFalse(app.buttons["format.bold"].firstMatch.isSelected)
        app.typeKey("z", modifierFlags: [.command, .shift])
        XCTAssertTrue(app.buttons["format.bold"].firstMatch.isSelected)

        let saved = folder.appendingPathComponent("edited.docx")
        app.typeKey("s", modifierFlags: [.command, .shift])
        XCTAssertTrue(app.sheets.firstMatch.waitForExistence(timeout: 5))
        app.typeKey("a", modifierFlags: .command)
        app.typeText("edited.docx")
        app.typeKey("g", modifierFlags: [.command, .shift])
        app.typeText(folder.path + "\r")
        app.typeText("\r")
        XCTAssertTrue(app.windows["edited.docx"].waitForExistence(timeout: 5))
        XCTAssertGreaterThan(try Data(contentsOf: saved).count, 0)

        app.typeKey("w", modifierFlags: .command)
        open(saved)
        XCTAssertTrue(app.windows["edited.docx"].waitForExistence(timeout: 5))
        XCTAssertTrue(text.hasSuffix("\nBring tea"))
        app.typeKey(.downArrow, modifierFlags: .command)
        app.typeKey(.leftArrow, modifierFlags: [.option, .shift])
        XCTAssertTrue(app.buttons["format.bold"].firstMatch.isSelected)
        attach("3-reopened")
    }

    func testClosingAnEditedDocumentAsks() {
        app.typeText("unsaved")
        app.typeKey("w", modifierFlags: .command)
        XCTAssertTrue(app.sheets.firstMatch.waitForExistence(timeout: 5))
        attach("4-close-prompt")
    }

    func testFidelityBannerAndDetails() throws {
        open(try fixture("table.docx"))
        XCTAssertTrue(app.buttons["banner.details"].waitForExistence(timeout: 5))
        attach("5-banner")
        app.buttons["banner.details"].click()
        XCTAssertTrue(app.staticTexts["w:tbl × 1"].waitForExistence(timeout: 5))
        attach("6-details")
    }

    func testCorruptFileShowsAnErrorAndKeepsRunning() throws {
        open(try fixture("corrupt.docx"))
        XCTAssertTrue(app.dialogs.staticTexts["The document can’t be read."].waitForExistence(timeout: 5)
            || app.dialogs.staticTexts.containing(NSPredicate(format: "value CONTAINS 'corrupt.docx'")).firstMatch.exists)
        attach("7-corrupt")
        XCTAssertEqual(app.state, .runningForeground)
    }
}
