import XCTest

/// Drives the app and the system file picker. scripts/test-ios.sh first puts the fixtures in the app's own
/// Documents folder, which Files shows as "NightWord". editing.docx is a copy of sample.docx for the test
/// that saves in place; nothing else may write to a fixture.
final class MobileEditFlowTests: XCTestCase {
    private var app: XCUIApplication!
    private var canvas: XCUIElement { app.descendants(matching: .any)["document.canvas"].firstMatch }
    private var text: String { canvas.value as? String ?? "" }

    override func setUpWithError() throws {
        continueAfterFailure = false
        app = XCUIApplication()
        app.launchArguments = ["-NLDiscardDraft"]
        app.launch()
        XCTAssertTrue(canvas.waitForExistence(timeout: 20))
    }

    private func attach(_ name: String) {
        let shot = XCTAttachment(screenshot: XCUIScreen.main.screenshot())
        shot.name = name
        shot.lifetime = .keepAlways
        add(shot)
    }

    private func file(_ item: String) {
        app.buttons["file.menu"].firstMatch.tap()
        let button = app.buttons[item].firstMatch
        XCTAssertTrue(button.waitForExistence(timeout: 5), item)
        button.tap()
    }

    /// Taps the canvas until it has focus. VoiceOver's label is what finds it.
    private func focus() {
        // Near the top, but never off screen: a long document's canvas is tens of thousands of points tall.
        canvas.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: canvas.frame.width / 2, dy: min(canvas.frame.height * 0.05, 200))).tap()
        _ = app.keyboards.firstMatch.waitForExistence(timeout: 5)
        // First use shows the keyboard's own tip about sliding to type.
        let tip = app.buttons["Continue"].firstMatch
        if tip.exists { tip.tap() }
    }

    private func pickFromFiles(_ name: String) {
        let cell = app.cells.containing(NSPredicate(format: "label CONTAINS %@ OR identifier CONTAINS %@", name, name)).firstMatch
        if !cell.waitForExistence(timeout: 6) {
            for step in ["Browse", "On My iPhone", "On My iPad", "NightWord"] {
                let target = app.descendants(matching: .any).matching(NSPredicate(format: "label == %@ OR label BEGINSWITH %@", step, step + ",")).firstMatch
                if target.waitForExistence(timeout: 2), target.isHittable { target.tap() }
                if cell.waitForExistence(timeout: 1) { break }
            }
        }
        // At the largest text size the picker shows two files at a time, and its tab bar covers the middle of the next
        // ones, which isHittable doesn't notice. So the top of the file is scrolled into view and tapped.
        for _ in 0..<4 where !cell.exists || cell.frame.minY > app.frame.height * 0.75 { app.swipeUp(); sleep(1) }
        if !cell.exists { attach("picker-without-\(name)") }
        XCTAssertTrue(cell.exists, name)
        cell.coordinate(withNormalizedOffset: CGVector(dx: 0.5, dy: 0)).withOffset(CGVector(dx: 0, dy: min(cell.frame.height / 2, 60))).tap()
    }

    func testTypeBoldUndoRedo() {
        focus()
        app.typeText("Hello night")
        XCTAssertEqual(text, "Hello night")
        app.buttons["format.bold"].firstMatch.tap()
        XCTAssertTrue(app.buttons["format.bold"].firstMatch.isSelected)
        app.typeText(" sky")
        XCTAssertEqual(text, "Hello night sky")
        attach("01-typed-bold")
        // Suggestions must be about the word just typed, not an earlier state of the text.
        let bar = app.keyboards.otherElements["TypingPredictions"].exists ? app.keyboards.otherElements["TypingPredictions"] : app.otherElements["TypingPredictions"]
        print("NOTE suggestions:", bar.exists ? bar.descendants(matching: .any).allElementsBoundByIndex.map(\.label) : ["no bar"])
        for _ in 0..<4 { app.buttons["edit.undo"].firstMatch.tap() }
        XCTAssertEqual(text, "Hello night")
        app.buttons["edit.redo"].firstMatch.tap()
        XCTAssertEqual(text, "Hello night ")
    }

    func testOpenEditSaveReopen() {
        file("menu.file.open")
        pickFromFiles("editing")
        let opened = NSPredicate { _, _ in self.text.hasPrefix("Night sky evenings") }
        wait(for: [expectation(for: opened, evaluatedWith: nil)], timeout: 10)
        attach("02-opened")
        focus()
        let word = "Zq"
        app.typeText(word)
        XCTAssertTrue(text.contains(word))
        let edited = text
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch.exists)
        file("menu.file.save")
        let clean = NSPredicate(format: "exists == false")
        wait(for: [expectation(for: clean, evaluatedWith: app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch)], timeout: 5)

        app.terminate()
        app.launch()
        XCTAssertTrue(canvas.waitForExistence(timeout: 20))
        XCTAssertEqual(text, "")
        file("menu.file.open")
        pickFromFiles("editing")
        wait(for: [expectation(for: NSPredicate { _, _ in self.text == edited }, evaluatedWith: nil)], timeout: 10)
        attach("03-reopened")
    }

    /// iOS may end a backgrounded app without asking, so unsaved text must come back.
    func testUnsavedTextSurvivesTermination() {
        focus()
        app.typeText("not saved yet")
        XCUIDevice.shared.press(.home)
        XCTAssertTrue(app.wait(for: .runningBackground, timeout: 10) || app.state == .runningBackgroundSuspended)
        sleep(1)
        app.terminate()
        app.launchArguments = []
        app.launch()
        XCTAssertTrue(canvas.waitForExistence(timeout: 20))
        XCTAssertEqual(text, "not saved yet")
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch.exists)
        attach("14-recovered-draft")
    }

    func testBannerAndDetails() {
        file("menu.file.open")
        pickFromFiles("table")
        XCTAssertTrue(app.buttons["banner.details"].waitForExistence(timeout: 10))
        attach("04-banner")
        let table = app.images.matching(NSPredicate(format: "label BEGINSWITH 'Table ('")).firstMatch
        XCTAssertTrue(table.exists, "the table's placeholder is in the accessibility tree")
        XCTAssertGreaterThan(table.frame.width, 100)
        app.buttons["banner.details"].tap()
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH 'Tables'")).firstMatch.waitForExistence(timeout: 5))
        let element = app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'w:tbl'")).firstMatch
        XCTAssertFalse(element.exists, "element names stay behind Technical details")
        attach("05-details")
        app.buttons["Technical details"].firstMatch.tap()
        XCTAssertTrue(element.waitForExistence(timeout: 5))
    }

    /// Only the test double reports content loss for table.docx, so a real core skips this.
    func testContentLossWarning() throws {
        file("menu.file.open")
        pickFromFiles("table")
        let warned = app.staticTexts["Saving will remove parts of this document."].waitForExistence(timeout: 10)
        try XCTSkipUnless(warned, "this core loses nothing from table.docx")
        focus()
        app.typeText("x")
        let edited = app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch
        XCTAssertTrue(edited.waitForExistence(timeout: 5))
        file("menu.file.save")
        let alert = app.alerts["Saving will remove content from this document"]
        XCTAssertTrue(alert.waitForExistence(timeout: 5))
        attach("15-loss-warning")
        alert.buttons["Cancel"].tap()
        XCTAssertTrue(edited.exists, "Cancel saves nothing")
        file("menu.file.save")
        alert.buttons["Save Anyway"].tap()
        wait(for: [expectation(for: NSPredicate(format: "exists == false"), evaluatedWith: edited)], timeout: 5)
    }

    func testDoubleTapSelectsTheWord() { doubleTapSky(at: 34) }

    /// The nearest caret stop here is the word's end, which is also where the space begins.
    func testDoubleTapOnTheEndOfAWord() { doubleTapSky(at: 40) }

    /// "sky" runs from 26.8 to 41.0 points into the line, by the core's advances.
    private func doubleTapSky(at x: CGFloat) {
        focus()
        app.typeText("Night sky evenings")
        // Reflow starts at the text, without margins; Page view, on an iPad, has the page in the middle.
        let phone = app.frame.width < 500, gutter: CGFloat = phone ? 8 : 24, scale: CGFloat = phone ? 4 / 3 : 1
        let left = phone ? gutter : (canvas.frame.width - 612) / 2 + 72
        canvas.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: left + x * scale, dy: gutter + (phone ? 7 : 72 + 7) * scale)).doubleTap()
        sleep(1)
        attach("16-double-tap-\(Int(x))")
        app.typeText("moon")
        XCTAssertEqual(text, "Night moon evenings")
    }

    /// Only the lines near the screen are loaded, so scrolling must bring in both text and highlight.
    func testSelectionInALongDocumentSurvivesScrolling() {
        file("menu.file.open")
        pickFromFiles("long")
        wait(for: [expectation(for: NSPredicate { _, _ in self.text.hasPrefix("0. The") }, evaluatedWith: nil)], timeout: 15)
        focus()
        let spot = canvas.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: canvas.frame.width / 2, dy: 260)) // not where focus() tapped
        let all = app.descendants(matching: .any).matching(NSPredicate(format: "label == 'Select All'")).firstMatch
        spot.tap()
        sleep(1)
        XCTAssertFalse(all.exists, "the first tap only moves the caret")
        spot.tap()
        if !all.waitForExistence(timeout: 5) { attach("no-select-all") }
        XCTAssertTrue(all.exists)
        all.tap()
        for _ in 0..<3 { app.swipeUp(velocity: .fast) }
        sleep(2)
        attach("17-long-selection")
    }

    /// UIKit opens the menu itself only when the finger lifts within about 0.07 s, and a person's often doesn't.
    func testTapOnTheCaretOpensTheEditMenuHoweverLongTheTouch() {
        file("menu.file.open")
        pickFromFiles("long")
        wait(for: [expectation(for: NSPredicate { _, _ in self.text.hasPrefix("0. The") }, evaluatedWith: nil)], timeout: 15)
        focus()
        let all = app.descendants(matching: .any).matching(NSPredicate(format: "label == 'Select All'"))
        for (index, touch) in [0.02, 0.15, 0.02, 0.15].enumerated() {
            let spot = canvas.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: canvas.frame.width / 3, dy: 130 + CGFloat(index) * 38))
            spot.tap()
            sleep(1)
            XCTAssertFalse(all.firstMatch.exists, "the first tap only moves the caret")
            spot.press(forDuration: touch)
            XCTAssertTrue(all.firstMatch.waitForExistence(timeout: 3), "touch of \(touch) s")
            sleep(1)
            if index == 1 { attach("24-edit-menu") }
            XCTAssertEqual(app.descendants(matching: .menuItem).matching(NSPredicate(format: "label == 'Select All'")).count, 1, "one menu")
            spot.press(forDuration: touch)
            sleep(1)
            XCTAssertFalse(all.firstMatch.exists, "a further tap closes it, after a touch of \(touch) s")
        }
    }

    func testPinchChangesThePageSizeOnly() {
        file("menu.file.open")
        pickFromFiles("sample")
        wait(for: [expectation(for: NSPredicate { _, _ in self.text.hasPrefix("Night sky") }, evaluatedWith: nil)], timeout: 10)
        if mode.label != "View: Page" { mode.tap() }
        XCTAssertEqual(mode.label, "View: Page")
        let before = canvas.frame
        sleep(1) // the button cross-fades
        attach("18-before-pinch")
        // Not the whole app: fingers starting on its bars would miss the page.
        let page = app.scrollViews.containing(.any, identifier: "document.canvas").firstMatch
        page.pinch(withScale: 2, velocity: 2)
        sleep(1)
        page.swipeDown() // back to the text
        attach("19-zoomed-in")
        XCTAssertGreaterThan(canvas.frame.height / before.height, 1.3)
        let gutter: CGFloat = app.frame.width < 500 ? 8 : 24
        XCTAssertEqual((canvas.frame.width - 2 * gutter) / (canvas.frame.height - 2 * gutter), 612 / 792, accuracy: 0.01, "still a Letter page: lines did not re-break")
        page.pinch(withScale: 0.1, velocity: -4)
        sleep(1)
        XCTAssertLessThanOrEqual(canvas.frame.width, app.frame.width + 1, "at the smallest the whole page fits")
        attach("20-zoomed-out")
    }

    private var mode: XCUIElement { app.buttons["view.mode"].firstMatch }

    /// DR-0006: phones start in Reflow, iPads in Page view, the view is named, and one tap changes it.
    func testViewModes() {
        file("menu.file.open")
        pickFromFiles("sample")
        wait(for: [expectation(for: NSPredicate { _, _ in self.text.hasPrefix("Night sky") }, evaluatedWith: nil)], timeout: 10)
        let phone = app.frame.width < 500, opened = text
        XCTAssertEqual(opened, Self.sample, "the fixture as it is in the file")
        XCTAssertEqual(mode.label, phone ? "View: Reflow" : "View: Page")
        attach("21-view-default")
        if phone { XCTAssertEqual(canvas.frame.width, app.frame.width, accuracy: 1, "nothing to pan to sideways") }
        mode.tap()
        XCTAssertEqual(mode.label, phone ? "View: Page" : "View: Reflow")
        sleep(1) // the button cross-fades
        XCTAssertEqual(text, Self.sample)
        attach("22-view-other")
        mode.tap()
        XCTAssertEqual(mode.label, phone ? "View: Reflow" : "View: Page")
        XCTAssertEqual(text, opened)
        XCTAssertFalse(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch.exists, "the view is not a change")
        guard phone else { return }
        app.pinch(withScale: 1.8, velocity: 2)
        sleep(1)
        XCTAssertEqual(canvas.frame.width, app.frame.width, accuracy: 1, "zoomed text wraps to the screen again")
        attach("23-reflow-zoomed")
    }

    private static let sample = """
        Night sky evenings
        The observatory opens at dusk on the first Friday of each month. Visitors climb the spiral stair to the dome, where a volunteer points the telescope at whatever the season offers. Dress warmly, because the dome is not heated.
        Bring warm clothes, a red torch and a notebook.

        Café, naïve, 5 €
        """

    private func openSample(textSize: String) {
        app.terminate()
        app.launchArguments = ["-NLDiscardDraft", "-UIPreferredContentSizeCategoryName", textSize]
        app.launch()
        XCTAssertTrue(canvas.waitForExistence(timeout: 20))
        file("menu.file.open")
        pickFromFiles("sample")
        let deadline = Date(timeIntervalSinceNow: 10)
        while text != Self.sample, Date() < deadline { usleep(300_000) }
        if text != Self.sample { attach("sample-not-open") }
        XCTAssertEqual(text, Self.sample)
        sleep(1)
    }

    /// The document's text follows the user's text size, and Page view is still one tap away.
    func testAccessibilityTextSize() {
        let phone = app.frame.width < 500
        openSample(textSize: "UICTContentSizeCategoryL")
        if !phone { mode.tap(); sleep(1) }
        XCTAssertEqual(mode.label, "View: Reflow")
        let usual = canvas.frame.height
        openSample(textSize: "UICTContentSizeCategoryAccessibilityXXXL")
        attach("13-accessibility-text-size")
        if !phone { mode.tap(); sleep(1); attach("13-accessibility-text-size-reflow") }
        XCTAssertEqual(mode.label, "View: Reflow")
        XCTAssertGreaterThan(canvas.frame.height, usual * 2.5)
        XCTAssertEqual(canvas.frame.width, app.frame.width, accuracy: 1, "nothing to pan to sideways")
        XCTAssertTrue(mode.isHittable)
        mode.tap()
        XCTAssertEqual(mode.label, "View: Page")
    }

    /// APL-03: one control each for Undo and Redo, and the registry's shortcuts still work.
    func testUndoAndRedoHaveOneControlAndAShortcut() {
        focus()
        app.typeText("ab")
        for (id, label) in [("edit.undo", "Undo"), ("edit.redo", "Redo")] {
            XCTAssertEqual(app.buttons.matching(identifier: id).count, 1)
            XCTAssertEqual(app.navigationBars.buttons.matching(NSPredicate(format: "label == %@", label)).count, 0)
        }
        attach("25-one-undo")
        // The simulator drops chords sent before its hardware keyboard has sent a plain key.
        app.typeKey(.rightArrow, modifierFlags: [])
        sleep(1)
        for (flags, expected) in [(XCUIElement.KeyModifierFlags.command, "a"), ([.command, .shift], "ab")] {
            app.typeKey("z", modifierFlags: flags)
            sleep(2) // long enough for a second step, if two controls took the chord
            XCTAssertEqual(text, expected)
        }
    }

    func testUnsavedChangesPrompt() {
        focus()
        app.typeText("x")
        file("menu.file.new")
        XCTAssertTrue(app.buttons["Discard Changes"].waitForExistence(timeout: 5))
        attach("06-unsaved")
        app.buttons["Discard Changes"].tap()
        wait(for: [expectation(for: NSPredicate { _, _ in self.text == "" }, evaluatedWith: nil)], timeout: 5)
    }

    func testSaveAsWritesANewFile() {
        focus()
        app.typeText("new file")
        file("menu.file.save_as")
        // The system labels the export button Move: the app hands over a temporary file.
        let move = app.buttons["Move"].firstMatch
        XCTAssertTrue(move.waitForExistence(timeout: 15))
        sleep(2)
        attach("07-save-as")
        if !move.isEnabled { // Files opened at the list of places instead of in a folder
            app.descendants(matching: .any).matching(NSPredicate(format: "label BEGINSWITH 'On My'")).firstMatch.tap()
        }
        move.tap()
        let replace = app.buttons["Replace"].firstMatch
        if replace.waitForExistence(timeout: 2) { replace.tap() }
        let named = app.staticTexts.matching(NSPredicate(format: "label BEGINSWITH 'Untitled' AND NOT label CONTAINS 'Edited'")).firstMatch
        XCTAssertTrue(named.waitForExistence(timeout: 10))
        attach("09-saved-as")
    }

    /// The real core refuses the commit that joins the first two paragraphs of this file (contract v1.4).
    func testRefusedCommit() {
        file("menu.file.open")
        pickFromFiles("refused-commit")
        let opened = "Join the next line to this one.\nThe core refuses that, and changes nothing.\nEvery other edit works."
        wait(for: [expectation(for: NSPredicate { _, _ in self.text == opened }, evaluatedWith: nil)], timeout: 10)
        if mode.label != "View: Reflow" { mode.tap() }
        XCTAssertEqual(mode.label, "View: Reflow")
        sleep(1)
        let gutter: CGFloat = app.frame.width < 500 ? 8 : 24
        canvas.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: gutter + 2, dy: gutter + 27)).tap() // before "The"
        _ = app.keyboards.firstMatch.waitForExistence(timeout: 5)
        let tip = app.buttons["Continue"].firstMatch
        if tip.exists { tip.tap() }
        let bold = app.buttons["format.bold"].firstMatch
        bold.tap()
        XCTAssertTrue(bold.isSelected)
        app.typeText(XCUIKeyboardKey.delete.rawValue)
        XCTAssertTrue(app.alerts.firstMatch.waitForExistence(timeout: 5))
        XCTAssertTrue(app.alerts.staticTexts["This change can't be saved correctly, so it was not made. Nothing was changed."].exists, app.alerts.firstMatch.debugDescription)
        sleep(1)
        attach("26-refused-commit")
        app.alerts.buttons.firstMatch.tap()
        XCTAssertTrue(app.alerts.firstMatch.waitForNonExistence(timeout: 5))
        XCTAssertEqual(text, opened)
        XCTAssertFalse(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch.exists)
        XCTAssertTrue(bold.isSelected, "the pending format is kept")
        app.typeText("x")
        XCTAssertEqual(text, opened.replacingOccurrences(of: "\nThe", with: "\nxThe"), "the caret stayed, and other edits work")
        XCTAssertFalse(app.alerts.firstMatch.exists)
    }

    /// Opens a fixture in Reflow, where the lines are 18 points tall and start at the gutter, and taps into one.
    private func open(_ name: String, startingWith start: String, tapLine line: CGFloat, at x: CGFloat) {
        file("menu.file.open")
        pickFromFiles(name)
        wait(for: [expectation(for: NSPredicate { _, _ in self.text.hasPrefix(start) }, evaluatedWith: nil)], timeout: 10)
        if mode.label != "View: Reflow" { mode.tap() }
        sleep(1)
        let gutter: CGFloat = app.frame.width < 500 ? 8 : 24
        canvas.coordinate(withNormalizedOffset: .zero).withOffset(CGVector(dx: gutter + x, dy: gutter + (line + 0.5) * 17.9)).tap()
        _ = app.keyboards.firstMatch.waitForExistence(timeout: 5)
        let tip = app.buttons["Continue"].firstMatch
        if tip.exists { tip.tap() }
    }

    /// Text in a locked content control can't be changed (contract v1.5).
    func testReadOnlyControl() {
        open("content-controls", startingWith: "Report: Old Title.", tapLine: 2, at: 60) // the end of "Approved"
        let opened = text, bold = app.buttons["format.bold"].firstMatch
        bold.tap()
        for (key, shot) in [("x", "27-read-only-control"), (XCUIKeyboardKey.delete.rawValue, "28-read-only-backspace")] {
            app.typeText(key)
            XCTAssertTrue(app.alerts.firstMatch.waitForExistence(timeout: 5))
            XCTAssertTrue(app.alerts.staticTexts["This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed."].exists, app.alerts.firstMatch.debugDescription)
            sleep(1)
            attach(shot)
            app.alerts.buttons.firstMatch.tap()
            XCTAssertTrue(app.alerts.firstMatch.waitForNonExistence(timeout: 5))
            XCTAssertEqual(text, opened)
            XCTAssertTrue(bold.isSelected, "the pending format is kept")
        }
    }

    /// The box for a paragraph the core can't edit is there for assistive apps too (contract v1.5).
    func testOpaqueParagraph() {
        file("menu.file.open")
        pickFromFiles("crowded-paragraph")
        wait(for: [expectation(for: NSPredicate { _, _ in self.text == "before\nafter" }, evaluatedWith: nil)], timeout: 10)
        XCTAssertTrue(app.descendants(matching: .any)["Paragraph — not editable in this version"].firstMatch.waitForExistence(timeout: 5))
        attach("29-opaque-paragraph")
    }

    /// Joining these paragraphs gives up a tracked change, so the real core reports a loss from then on (contract v1.5).
    func testLossAfterAJoin() {
        open("tracked-ends", startingWith: "a\nadded line\ndeleted break", tapLine: 2, at: 2)
        app.typeText(XCUIKeyboardKey.delete.rawValue)
        XCTAssertTrue(text.hasPrefix("a\nadded linedeleted break"), text)
        file("menu.file.save")
        let alert = app.alerts["Saving will remove content from this document"]
        XCTAssertTrue(alert.waitForExistence(timeout: 5))
        attach("30-loss-after-a-join")
        alert.buttons["Cancel"].tap() // this file is a fixture
        XCTAssertTrue(app.staticTexts.matching(NSPredicate(format: "label CONTAINS 'Edited'")).firstMatch.exists, "Cancel saves nothing")
    }

    func testCorruptFile() {
        file("menu.file.open")
        pickFromFiles("corrupt")
        XCTAssertTrue(app.alerts["This document can’t be opened."].waitForExistence(timeout: 10))
        XCTAssertTrue(app.alerts.staticTexts.matching(NSPredicate(format: "label CONTAINS 'damaged'")).firstMatch.exists)
        attach("08-corrupt")
        app.alerts.buttons.firstMatch.tap()
        XCTAssertTrue(canvas.exists)
    }
}
