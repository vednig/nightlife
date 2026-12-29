using Nightlife.Interop;
using NightWord.Editing;
using Xunit;

/// <summary>
/// Needs nl_doc_boundary, so contract 1.1. Skipped, visibly, on an older core.
/// </summary>
public sealed class CoreV11FactAttribute : FactAttribute
{
    public CoreV11FactAttribute()
    {
        var (major, minor) = NightlifeContext.CoreVersion;
        if (minor < 1) Skip = $"needs core 1.1, the core under test is {major}.{minor}";
    }
}

/// <summary>Needs nl_doc_layout_range, so contract 1.2. Skipped, visibly, on an older core.</summary>
public sealed class CoreV12FactAttribute : FactAttribute
{
    public CoreV12FactAttribute()
    {
        var (major, minor) = NightlifeContext.CoreVersion;
        if (minor < 2) Skip = $"needs core 1.2, the core under test is {major}.{minor}";
    }
}

/// <summary>
/// The editor as the user drives it. This file is compiled into both suites: it runs against the fake core and, once that
/// implements contract 1.1, against the real one.
/// </summary>
public class EditorTests
{
    private const BoundaryDirection Back = BoundaryDirection.Previous, Forward = BoundaryDirection.Next;

    private static DocumentHost Host(string text)
    {
        var host = new DocumentHost();
        if (text.Length > 0) host.Session.Insert(text);
        return host;
    }

    private static string[] Paragraphs(DocumentHost host) =>
        [.. Enumerable.Range(0, (int)host.Session.Document.ParagraphCount).Select(i => host.Session.Document.ParagraphText((ulong)i))];

    // ---- WIN-03: the critic's three probes, and the same through the mouse and vertical movement ----

    [CoreV11Fact]
    public void ShiftLeftAcrossAParagraphBreakSelectsOnlyTheBreak()
    {
        using var host = Host("abcdefgh\nXYZ");
        var s = host.Session;
        s.MoveTo(new(1, 0));
        s.MoveHorizontally(Back, extend: true);
        Assert.Equal(new TextRange(new(0, 8), new(1, 0)), s.Selection);
        Assert.Equal("\n", s.SelectedText());
        s.Erase(Back);
        Assert.Equal(["abcdefghXYZ"], Paragraphs(host));
        Assert.Equal(new TextPosition(0, 8), s.Caret);
    }

    [CoreV11Fact]
    public void EnterReplacesExactlyTheSelectionAcrossParagraphs()
    {
        using var host = Host("abcdefgh\nXYZ");
        var s = host.Session;
        s.MoveTo(new(1, 1));
        s.MoveHorizontally(Back, true);
        s.MoveHorizontally(Back, true);
        Assert.Equal("\nX", s.SelectedText());
        s.Insert("\n");
        Assert.Equal(["abcdefgh", "YZ"], Paragraphs(host));
        Assert.Equal(new TextPosition(1, 0), s.Caret);
    }

    [CoreV11Fact]
    public void ShiftRightIntoAShorterParagraphThenDelete()
    {
        using var host = Host("abcdefgh\nXYZ");
        var s = host.Session;
        s.MoveTo(new(0, 7));
        for (var i = 0; i < 3; i++) s.MoveHorizontally(Forward, true);
        Assert.Equal("h\nX", s.SelectedText());
        s.Erase(Forward);
        Assert.Equal(["abcdefgYZ"], Paragraphs(host));
    }

    [CoreV11Fact]
    public void ShiftDownAndShiftClickSelectAcrossParagraphs()
    {
        using var host = Host("abcdefgh\nXYZ\nlast one");
        var s = host.Session;
        s.MoveTo(new(0, 2));
        s.MoveVertically(2, extend: true);
        Assert.Equal(0ul, s.Selection.Start.Paragraph);
        Assert.Equal(2ul, s.Selection.End.Paragraph);
        var end = s.Geometry.CaretAt(new(1, 3));
        s.MoveTo(new(0, 2));
        s.Point(end.X, end.Y + 1, extend: true);
        Assert.Equal("cdefgh\nXYZ", s.SelectedText());
        s.Insert("-");
        Assert.Equal(["ab-", "last one"], Paragraphs(host));
        Assert.True(s.Undo());
        Assert.Equal(["abcdefgh", "XYZ", "last one"], Paragraphs(host));
    }

    // ---- WIN-04: a stale caret after undo ----

    [CoreV11Fact]
    public void TypingAfterUndoWorks()
    {
        using var host = Host("hello");
        var s = host.Session;
        Assert.True(s.Undo());
        Assert.Equal(new TextPosition(0, 0), s.Caret);
        s.Insert("\n");
        s.Insert("again");
        Assert.Equal(["", "again"], Paragraphs(host));
        Assert.True(s.Undo());
        Assert.True(s.Undo());
        Assert.False(s.Undo());
        Assert.True(s.Redo());
        Assert.Equal(["", ""], Paragraphs(host));
    }

    [CoreV11Fact]
    public void UndoOfASplitBringsTheCaretBackIntoTheText()
    {
        using var host = Host("one");
        var s = host.Session;
        s.Insert("\ntwo\nthree");
        Assert.Equal(2ul, s.Caret.Paragraph);
        s.Undo();
        Assert.Equal(new TextPosition(0, 3), s.Caret);
        s.Insert("!");
        Assert.Equal(["one!"], Paragraphs(host));
    }

    // ---- Editing keys ----

    [CoreV11Fact]
    public void BackspaceRemovesAWholeUserCharacter()
    {
        using var host = Host("xe\u0301");
        host.Session.Erase(Back);
        Assert.Equal(["x"], Paragraphs(host));
        host.Session.Erase(Back);
        host.Session.Erase(Back);
        Assert.Equal([""], Paragraphs(host));
    }

    [CoreV11Fact]
    public void BackspaceAndDeleteJoinParagraphs()
    {
        using var host = Host("one\ntwo\nthree");
        var s = host.Session;
        s.MoveTo(new(1, 0));
        s.Erase(Back);
        Assert.Equal(["onetwo", "three"], Paragraphs(host));
        s.MoveToDocumentEdge(end: false, extend: false);
        s.MoveToLineEdge(end: true, extend: false);
        s.Erase(Forward);
        Assert.Equal(["onetwothree"], Paragraphs(host));
        s.MoveToDocumentEdge(end: true, extend: false);
        s.Erase(Forward);
        Assert.Equal(["onetwothree"], Paragraphs(host));
    }

    [CoreV11Fact]
    public void WordMovementAndWordErase()
    {
        using var host = Host("one two");
        var s = host.Session;
        s.MoveHorizontally(Back, false, byWord: true);
        Assert.Equal(4ul, s.Caret.Offset);
        s.Erase(Forward, byWord: true);
        Assert.Equal(["one "], Paragraphs(host));
        s.SelectWord(new(0, 1));
        Assert.Equal("one", s.SelectedText());
    }

    [CoreV11Fact]
    public void ArrowsCollapseASelectionToItsEdge()
    {
        using var host = Host("abcdef");
        var s = host.Session;
        s.Select(new(0, 1), new(0, 4));
        s.MoveHorizontally(Back, false);
        Assert.Equal(new TextPosition(0, 1), s.Caret);
        s.Select(new(0, 4), new(0, 1));
        s.MoveHorizontally(Forward, false);
        Assert.Equal(new TextPosition(0, 4), s.Caret);
        Assert.True(s.Selection.IsEmpty);
    }

    [CoreV11Fact]
    public void HomeAndEndStayOnTheVisualLine()
    {
        using var host = Host(string.Join(' ', Enumerable.Repeat("wrapped", 40)));
        var s = host.Session;
        Assert.True(s.Geometry.LineCount > 2);
        s.MoveTo(default);
        s.MoveVertically(1, false);
        s.MoveToLineEdge(end: true, extend: false);
        Assert.Equal(s.Geometry.LineEnd(1), s.Caret);
        Assert.Equal(s.Geometry.Display.lines[1].y, s.Geometry.CaretAt(s.Caret, s.CaretUpstream).Y);
        s.MoveToLineEdge(end: false, extend: true);
        Assert.Equal(new TextRange(s.Geometry.LineStart(1), s.Geometry.LineEnd(1)), s.Selection);
    }

    [CoreV11Fact]
    public void VerticalMovementKeepsItsColumn()
    {
        using var host = Host("a long first line\nx\na long third line");
        var s = host.Session;
        s.MoveTo(new(0, 10));
        var x = s.Geometry.CaretAt(s.Caret).X;
        s.MoveVertically(1, false);
        Assert.Equal(new TextPosition(1, 1), s.Caret);
        s.MoveVertically(1, false);
        Assert.InRange(Math.Abs(s.Geometry.CaretAt(s.Caret).X - x), 0, 4000);
    }

    [CoreV11Fact]
    public void PastedTextIsCleanedAndSplit()
    {
        using var host = Host("a\r\nb\rc\u0000\u0007d\te");
        Assert.Equal(["a", "b", "cd\te"], Paragraphs(host));
        Assert.Equal(new TextPosition(2, 4), host.Session.Caret);
    }

    // ---- WIN-17: formatting toggles ----

    [CoreV11Fact]
    public void ToggleTwiceRestoresAndTracksTheSelection()
    {
        using var host = Host("plain text\nsecond");
        var s = host.Session;
        s.Select(new(0, 6), new(1, 3));
        s.ToggleFormat(TextFormat.Bold);
        Assert.True(s.HasFormat(TextFormat.Bold));
        Assert.False(s.HasFormat(TextFormat.Italic));
        Assert.Equal("text\nsec", s.SelectedText());
        s.Select(new(0, 0), new(0, 8));
        Assert.False(s.HasFormat(TextFormat.Bold)); // mixed
        s.Select(new(0, 6), new(1, 3));
        s.ToggleFormat(TextFormat.Bold);
        s.SelectAll();
        Assert.DoesNotContain(s.Geometry.Runs(s.Selection), r => r.b != 0);
    }

    [CoreV11Fact]
    public void ToggleWithoutASelectionAppliesToTypedText()
    {
        using var host = Host("a");
        var s = host.Session;
        s.ToggleFormat(TextFormat.Italic);
        Assert.True(s.HasFormat(TextFormat.Italic));
        s.Insert("b");
        s.Insert("c");
        s.ToggleFormat(TextFormat.Italic);
        s.Insert("d");
        s.Select(new(0, 1), new(0, 3));
        Assert.True(s.HasFormat(TextFormat.Italic));
        s.Select(new(0, 3), new(0, 4));
        Assert.False(s.HasFormat(TextFormat.Italic));
        s.MoveTo(new(0, 1));
        Assert.False(s.HasFormat(TextFormat.Italic));
    }

    // ---- WIN-11, WIN-14: geometry ----

    [CoreV11Fact]
    public void EveryCaretPositionSurvivesAClickOnIt()
    {
        using var host = Host("Grüße, 日本語 😀!\n\nline two");
        var s = host.Session;
        s.MoveTo(default);
        TextPosition last;
        do
        {
            var at = s.Caret;
            var caret = s.Geometry.CaretAt(at, s.CaretUpstream);
            s.Point(caret.X, caret.Y + caret.Height / 2, false);
            Assert.Equal(at, s.Caret);
            last = at;
            s.MoveHorizontally(Forward, false);
        } while (s.Caret != last);
    }

    [CoreV11Fact]
    public void PagesAreLaidOutOnceWithTheCoresMargins()
    {
        using var host = Host(string.Join('\n', Enumerable.Range(0, 120)));
        var g = host.Session.Geometry;
        Assert.Equal(612_000, g.Display.page.w);
        Assert.True(g.Display.pages >= 2);
        var view = new PageView(g.Display, zoom: 1);
        Assert.Equal(g.Display.pages, view.Sheets().Count());
        Assert.Equal(816, view.Sheets().First().Width, 3); // 8.5 in at 96 dpi
        Assert.Equal(PageView.Gap + 96, view.X(g.Display.lines[0].runs[0].x), 3); // the one-inch margin, once
        foreach (var line in g.Display.lines)
        {
            var r = view.Rect(new(line.runs[0].x, line.y, line.runs[0].w, line.h));
            Assert.Contains(view.Sheets(), s => r.Y >= s.Y && r.Y + r.Height <= s.Y + s.Height);
            Assert.True(r.Y + r.Height <= view.Height);
            Assert.InRange(view.ToLayout(r.X, r.Y + 1).Y, line.y, line.y + line.h);
        }
    }

    // ---- Drawing: marks the font lacks ----

    [CoreV11Fact]
    public void MarksAreComposedForDrawingAndNothingAfterThemMoves()
    {
        // Carlito has none of the common marks (U+0301, U+030C ...) but has U+0305 and the composed letters.
        static bool FontHas(System.Text.Rune r) => r.Value == 0x305 || (r.Value is < 0x300 or > 0x36F && r.Value < 0x3000);
        const string text = "ae\u0301x d\u030Cy q\u0301z o\u0305w \u65E5v";
        using var host = Host(text);
        var run = Assert.Single(host.Session.Geometry.Display.lines[0].runs);
        Assert.Equal(text, run.text); // the document keeps what was typed
        var pieces = DrawnText.Pieces(run, FontHas).ToArray();
        Assert.Equal(["a", "\u00E9", "x ", "\u010F", "y ", "q\u0301", "z ", "o\u0305", "w ", "\u65E5", "v"], pieces.Select(p => p.Text));
        // Every piece starts at the caret position of its first original character.
        int[] starts = [0, 1, 4, 6, 9, 11, 14, 16, 19, 21, 24];
        Assert.Equal(starts.Select(b => host.Session.Geometry.CaretAt(new(0, (ulong)b)).X), pieces.Select(p => p.X));
        Assert.Equal(("plain text", (long)run.x), Assert.Single(DrawnText.Pieces(run with { text = "plain text", advances = new int[10] }, FontHas)));
    }

    // ---- Contract v1.2: a session that lays out only the viewport behaves like one that lays out everything ----

    [CoreV12Fact]
    public void AWindowedLayoutChangesNothingButTheCost()
    {
        var random = new Random(12);
        var words = new[] { "a", "word", "e\u0301t\u00e9", "\ud83d\ude00", "longerword", "\t", "x\vy" };
        string Text(int count) => string.Join(' ', Enumerable.Range(0, count).Select(_ => words[random.Next(words.Length)]));
        var text = string.Join('\n', Enumerable.Range(0, 150).Select(i => i % 40 == 7 ? "[table]" : Text(random.Next(60))));

        using var context = new NightlifeContext();
        using var wholeDocument = context.NewDocument();
        using var partDocument = context.NewDocument();
        var whole = new EditorSession(wholeDocument, ranged: false);
        var part = new EditorSession(partDocument, ranged: true);
        void Both(Action<EditorSession> action) { action(whole); action(part); }
        Both(s => s.Insert(text));
        Both(s => s.MoveTo(default));

        for (var step = 0; step < 1500; step++)
        {
            var (extend, forward, word) = (random.Next(3) == 0, random.Next(2) == 0, random.Next(4) == 0);
            var direction = forward ? Forward : Back;
            var height = whole.Geometry.Display.pages * (long)whole.Geometry.Display.page.h;
            var (x, y, top) = (random.Next(612_000), random.NextInt64(height), random.NextInt64(height));
            var lines = random.Next(-3, 4);
            var typed = Text(random.Next(1, 4));
            if (random.Next(4) == 0) part.Show(top, top + random.Next(100_000, 700_000));
            // Mostly near the caret, as in real use; now and then somewhere else in the document.
            switch (random.Next(14))
            {
                case 0 or 1: Both(s => s.MoveHorizontally(direction, extend, word)); break;
                case 2 or 3: Both(s => s.MoveVertically(lines, extend)); break;
                case 4: Both(s => s.MoveVerticallyBy(forward ? 500_000 : -500_000, extend)); break;
                case 5: Both(s => s.MoveToLineEdge(forward, extend)); break;
                case 6: Both(s => s.Point(x, y, extend)); break;
                case 7 or 8: Both(s => s.Insert(typed)); break;
                case 9: Both(s => s.Insert("\n")); break;
                case 10: Both(s => s.Erase(direction, word)); break;
                case 11: Both(s => s.ToggleFormat(TextFormat.Bold)); break;
                case 12 when word: Both(s => s.MoveToDocumentEdge(forward, extend)); break;
                case 12: Both(s => s.SelectWord(s.Caret)); break;
                case 13 when forward: Both(s => s.Undo()); break;
                case 13: Both(s => s.Redo()); break;
            }
            Assert.Equal((whole.Anchor, whole.Caret, whole.CaretUpstream), (part.Anchor, part.Caret, part.CaretUpstream));
            Assert.Equal(whole.CaretRect, part.CaretRect);
            Assert.Equal(whole.HasFormat(TextFormat.Bold), part.HasFormat(TextFormat.Bold));
            // What gets drawn: lines, placeholders and selection inside the viewport.
            var bottom = top + 600_000;
            var (a, b) = (whole.Geometry, part.Covering(top, bottom));
            bool Visible(long at, long h) => at + h > top && at < bottom;
            Assert.Equal(a.Display.pages, b.Display.pages);
            Assert.Equal(a.Display.lines.Where(l => Visible(l.y, l.h)).Select(l => (l.para, l.y, l.runs.Length)),
                b.Display.lines.Where(l => Visible(l.y, l.h)).Select(l => (l.para, l.y, l.runs.Length)));
            Assert.Equal(a.Display.blocks!.Where(l => Visible(l.y, l.h)), b.Display.blocks!.Where(l => Visible(l.y, l.h)));
            Assert.Equal(a.Rectangles(whole.Selection).Where(r => Visible(r.Y, r.Height)), b.Rectangles(part.Selection).Where(r => Visible(r.Y, r.Height)));
        }
        Assert.Equal(wholeDocument.SaveDocx(), partDocument.SaveDocx());
    }

    [CoreV12Fact]
    public void AWindowThatEndsInAWrappedParagraphKnowsWhatItLacks()
    {
        using var host = Host(string.Join(' ', Enumerable.Repeat("wrapped", 200)));
        var whole = new EditorSession(host.Session.Document, ranged: false);
        for (var line = 0; line < whole.Geometry.LineCount; line++)
            foreach (var position in new[] { whole.Geometry.LineStart(line), whole.Geometry.LineEnd(line) })
                foreach (var upstream in new[] { false, true })
                    foreach (var end in whole.Geometry.Display.lines.Select(l => l.y + l.h))
                    {
                        var part = new EditorSession(host.Session.Document, ranged: true);
                        part.Show(end - 30_000, end - 15_000); // with its spare room it ends inside or after a line
                        whole.MoveTo(position, false, upstream);
                        part.MoveTo(position, false, upstream);
                        Assert.Equal(whole.CaretRect, part.CaretRect);
                    }
    }

    // ---- WIN-12: the text behind UI Automation ----

    private static AccessibleRange Range(DocumentHost host, int start, int end)
    {
        var text = new AccessibleText(host.Session);
        return new(() => text, start, end);
    }

    [CoreV11Fact]
    public void ABackwardSelectionIsANormalRange()
    {
        using var host = Host("héllo\nworld");
        var s = host.Session;
        s.MoveHorizontally(Back, true);
        s.MoveHorizontally(Back, true);
        var text = new AccessibleText(s);
        var range = new AccessibleRange(() => text, text.OffsetOf(s.Anchor), text.OffsetOf(s.Caret));
        Assert.Equal("ld", range.GetText(-1));
        Assert.Equal("l", range.GetText(1));
        for (var i = 0; i <= text.Length; i++) Assert.Equal(i, text.OffsetOf(text.PositionOf(i)));
    }

    [CoreV11Fact]
    public void RangesMoveByUnitsAndStopAtTheEnds()
    {
        using var host = Host("one two\nthree");
        var r = Range(host, 5, 5);
        r.Expand(AccessibleUnit.Word);
        Assert.Equal("two", r.GetText(-1));
        r.Expand(AccessibleUnit.Paragraph);
        Assert.Equal("one two\n", r.GetText(-1));
        Assert.Equal(1, r.Move(AccessibleUnit.Paragraph, 5));
        Assert.Equal("three", r.GetText(-1));
        Assert.Equal(0, r.Move(AccessibleUnit.Paragraph, 1));
        Assert.Equal(-1, r.Move(AccessibleUnit.Line, -9));
        Assert.Equal("one two\n", r.GetText(-1));
        r.Expand(AccessibleUnit.Document);
        Assert.Equal("one two\nthree", r.GetText(-1));
        Assert.Equal(0, r.MoveEndpoint(start: false, AccessibleUnit.Character, 1));
        Assert.Equal(-2, r.MoveEndpoint(start: false, AccessibleUnit.Character, -2));
        Assert.Equal("one two\nthr", r.GetText(-1));
        r.SetEndpoint(start: true, 13);
        Assert.Equal((13, 13), (r.Start, r.End));
        var caret = Range(host, 0, 0);
        Assert.Equal(3, caret.Move(AccessibleUnit.Character, 3));
        Assert.Equal((3, 3), (caret.Start, caret.End));
        Assert.Equal("two", Range(host, 0, 13).Find("TWO", false, true)?.GetText(-1));
    }

    [CoreV11Fact]
    public void RangesReportFormatAndRectangles()
    {
        using var host = Host("one two\nthree");
        var s = host.Session;
        s.Select(new(0, 4), new(0, 7));
        s.ToggleFormat(TextFormat.Bold);
        var r = Range(host, 5, 5);
        r.Expand(AccessibleUnit.Format);
        Assert.Equal("two", r.GetText(-1).TrimEnd('\n'));
        Assert.Equal(1, r.Attribute(s.Geometry, run => run.b, "mixed"));
        Assert.Equal("mixed", Range(host, 0, 7).Attribute(s.Geometry, run => run.b, "mixed"));
        var rects = s.Geometry.Rectangles(new(new(0, 4), new(1, 2))).ToArray();
        Assert.Equal(2, rects.Length);
        Assert.Equal(s.Geometry.CaretAt(new(0, 4)).X, rects[0].X);
        Assert.Equal(s.Geometry.CaretAt(new(1, 2)).X, rects[1].X + rects[1].Width);
        Assert.Empty(s.Geometry.Rectangles(new(new(0, 1), new(0, 1))));
    }

    // ---- WIN-19 and WIN-04: files ----

    [CoreV11Fact]
    public void AFailedSaveLeavesTheFileAndTheDirtyDocument() => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        var path = folder.File("Letter.docx");
        using var host = Host("first");
        await host.SaveAsync(path);
        Assert.False(host.HasUnsavedChanges);
        var saved = File.ReadAllBytes(path);
        host.Session.Insert(" second");
        await Assert.ThrowsAsync<IOException>(() => host.SaveAsync(path, (_, _) => throw new IOException("disk removed")));
        Assert.True(host.HasUnsavedChanges);
        Assert.Equal(saved, File.ReadAllBytes(path));
        Assert.Equal([path], Directory.GetFiles(folder.Path));
        await host.SaveAsync(path);
        Assert.False(host.HasUnsavedChanges);
        Assert.NotEqual(saved, File.ReadAllBytes(path));
        Assert.Equal([path], Directory.GetFiles(folder.Path));
    });

    [CoreV11Fact]
    public void EditsMadeDuringASaveStayUnsaved() => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = Host("first");
        using var writing = new ManualResetEventSlim();
        var save = host.SaveAsync(folder.File("a.docx"), (from, to) => { writing.Wait(); File.Move(from, to); });
        host.Session.Insert(" more");
        writing.Set();
        await save;
        Assert.True(host.HasUnsavedChanges);
    });

    /// <summary>
    /// The core marks its latest nl_doc_save_docx as saved. A recovery point taken while the file is being written is a later
    /// one, with edits that are not in the file.
    /// </summary>
    [CoreV11Fact]
    public void ARecoveryPointDuringASaveDoesNotHideUnsavedEdits() => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = Host("first");
        var path = Path.Combine(folder.Path, "a.docx");
        var save = host.SaveAsync(path);
        host.Session.Insert(" second");
        host.CaptureRecoveryPoint();
        await save;
        Assert.True(host.HasUnsavedChanges);
        await host.SaveAsync(path);
        Assert.False(host.HasUnsavedChanges);
    });

    [CoreV11Fact]
    public void ARecoveryPointDoesNotCountAsSaving()
    {
        using var host = Host("text");
        host.CaptureRecoveryPoint();
        Assert.True(host.HasUnsavedChanges);
    }
}

public sealed class TempFolder : IDisposable
{
    public string Path { get; } = Directory.CreateTempSubdirectory("nightword").FullName;
    public string File(string name) => System.IO.Path.Combine(Path, name);
    public void Dispose() => Directory.Delete(Path, true);
}
