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

/// <summary>Needs word starts and ends, so contract 1.3. Skipped, visibly, on an older core.</summary>
public sealed class CoreV13FactAttribute : FactAttribute
{
    public CoreV13FactAttribute()
    {
        var (major, minor) = NightlifeContext.CoreVersion;
        if (minor < 3) Skip = $"needs core 1.3, the core under test is {major}.{minor}";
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

    /// <summary>What the editor itself no longer asks for: the layout of everything, to compare with.</summary>
    internal static DisplayGeometry Whole(EditorSession session) => new(session.Document.Layout(EditorSession.DocumentWidth));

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
        var end = Whole(s).CaretAt(new(1, 3));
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

    // ---- Contract v1.3: word starts and ends, refused edits ----

    [CoreV13Fact]
    public void WordStartsAndEndsSkipSpacesAndPunctuation()
    {
        using var host = Host("one, two  (three).");
        ulong[] Stops(BoundaryKind kind, BoundaryDirection direction)
        {
            var stops = new List<ulong>();
            for (var at = direction == Forward ? 0ul : 18;; stops.Add(at))
            {
                var next = host.Session.Document.Boundary(0, at, kind, direction);
                if (next == at) return [.. stops];
                at = next;
            }
        }
        Assert.Equal([5, 11, 18], Stops(BoundaryKind.WordStart, Forward));
        Assert.Equal([11, 5, 0], Stops(BoundaryKind.WordStart, Back));
        Assert.Equal([3, 8, 16, 18], Stops(BoundaryKind.WordEnd, Forward));
        Assert.Equal([16, 8, 3, 0], Stops(BoundaryKind.WordEnd, Back));
    }

    [CoreV13Fact]
    public void ControlArrowsGoFromWordToWord()
    {
        using var host = Host("one, two  (three).\n four");
        var s = host.Session;
        TextPosition[] Walk(BoundaryDirection direction)
        {
            var stops = new List<TextPosition>();
            for (var last = s.Caret; ; last = s.Caret, stops.Add(last))
            {
                s.MoveHorizontally(direction, false, byWord: true);
                if (s.Caret == last) return [.. stops];
            }
        }
        s.MoveTo(default);
        Assert.Equal([new(0, 5), new(0, 11), new(0, 18), new(1, 0), new(1, 1), new(1, 5)], Walk(Forward));
        Assert.Equal([new(1, 1), new(1, 0), new(0, 18), new(0, 11), new(0, 5), new(0, 0)], Walk(Back));

        // Extending the selection and deleting go exactly as far.
        s.MoveHorizontally(Forward, true, byWord: true);
        Assert.Equal("one, ", s.SelectedText());
        s.MoveTo(new(0, 5));
        s.Erase(Forward, byWord: true);
        Assert.Equal(["one, three).", " four"], Paragraphs(host));
        s.Erase(Back, byWord: true);
        Assert.Equal(["three).", " four"], Paragraphs(host));
        // A double-click takes the word alone, or the spaces alone.
        s.SelectWord(new(1, 2));
        Assert.Equal("four", s.SelectedText());
        s.SelectWord(new(1, 0));
        Assert.Equal(" ", s.SelectedText());

        // A screen reader's words begin where Ctrl+Right stops.
        var text = new AccessibleText(s);
        var word = new AccessibleRange(() => text, 1, 1);
        word.Expand(AccessibleUnit.Word);
        Assert.Equal("three).", word.GetText(-1));
    }

    /// <summary>Runs an edit that the core refuses, and checks that the user keeps everything and gets the core's sentence.</summary>
    internal static void Refused(EditorSession s, TextPosition anchor, TextPosition caret, string message, Action edit)
    {
        s.Select(anchor, caret);
        RefusedHere(s, message, edit);
    }

    internal static void RefusedHere(EditorSession s, string message, Action edit)
    {
        string[] Texts() => [.. Enumerable.Range(0, (int)s.Document.ParagraphCount).Select(i => s.Document.ParagraphText((ulong)i))];
        object State() => (s.Anchor, s.Caret, s.CaretUpstream, s.CaretRect, s.Revision, s.Document.IsDirty,
            s.HasFormat(TextFormat.Bold), s.HasFormat(TextFormat.Italic), s.HasFormat(TextFormat.Underline));
        var (texts, state) = (Texts(), State());
        var redrawn = new List<EditorChange>();
        void OnChanged(EditorChange change) => redrawn.Add(change);
        s.Changed += OnChanged;
        var e = Assert.Throws<BridgeException>(edit);
        s.Changed -= OnChanged;
        Assert.Equal((NlStatus.Unsupported, false), (e.Status, e.ContextLost));
        Assert.StartsWith(message, e.Message);
        Assert.True(texts.SequenceEqual(Texts())); // not Assert.Equal: these can be megabytes
        Assert.Equal(state, State());
        Assert.Equal([EditorChange.Selection], redrawn);
    }

    /// <summary>
    /// For a document whose second paragraph is longer than one may be for typing, but not twice as long. Each refusal
    /// leaves everything as it was, also where a first part went through, and the user can carry on.
    /// </summary>
    internal static void RefusedEditsChangeNothing(DocumentHost host)
    {
        const string tooLong = "The paragraph is too long for that: typing and formatting work up to 3 MiB.";
        var s = host.Session;
        var (first, second) = (s.Document.ParagraphText(0), s.Document.ParagraphText(1));
        s.MoveTo(new(0, 0));
        s.Insert("x");
        s.Undo();

        Refused(s, new(1, 3), new(1, 3), tooLong, () => s.Insert("y"));
        // The deletion goes through before the letter is refused, the first paragraph takes the format before the second.
        Refused(s, new(1, 7), new(1, 2), tooLong, () => s.Insert("y"));
        Refused(s, new(0, 0), new(1, 4), tooLong, () => s.ToggleFormat(TextFormat.Bold));
        s.MoveTo(new(1, 3));
        s.ToggleFormat(TextFormat.Italic);
        RefusedHere(s, tooLong, () => s.Insert("y"));
        Assert.True(s.HasFormat(TextFormat.Italic)); // the pending format is still there

        // Undo and redo are as before.
        Assert.True(s.Redo());
        Assert.Equal("x" + first, s.Document.ParagraphText(0));
        Assert.True(s.Undo());
        Assert.False(host.HasUnsavedChanges);

        // Deleting and Enter work at any length; typing does once the paragraph is short enough.
        s.MoveTo(new(1, 3));
        s.Erase(Back);
        Assert.True(second.Remove(2, 1) == s.Document.ParagraphText(1));
        Assert.True(s.Undo());
        s.MoveTo(new(1, 3));
        s.Insert("\n");
        Assert.Equal(new TextPosition(2, 0), s.Caret);
        RefusedHere(s, tooLong, () => s.Insert("y"));
        Assert.True(s.Undo());
        var middle = second.Length / 2;
        s.MoveTo(new(1, (ulong)middle));
        s.Insert("\n");
        s.Insert("y");
        Assert.True(second[..middle] == s.Document.ParagraphText(1));
        Assert.True("y" + second[middle..] == s.Document.ParagraphText(2));
        Assert.Equal(first, s.Document.ParagraphText(0));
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
        Assert.True(Whole(s).LineCount > 2);
        s.MoveTo(default);
        s.MoveVertically(1, false);
        s.MoveToLineEdge(end: true, extend: false);
        Assert.Equal(Whole(s).LineEnd(1), s.Caret);
        Assert.Equal(Whole(s).Display.lines[1].y, Whole(s).CaretAt(s.Caret, s.CaretUpstream).Y);
        s.MoveToLineEdge(end: false, extend: true);
        Assert.Equal(new TextRange(Whole(s).LineStart(1), Whole(s).LineEnd(1)), s.Selection);
    }

    [CoreV11Fact]
    public void VerticalMovementKeepsItsColumn()
    {
        using var host = Host("a long first line\nx\na long third line");
        var s = host.Session;
        s.MoveTo(new(0, 10));
        var x = Whole(s).CaretAt(s.Caret).X;
        s.MoveVertically(1, false);
        Assert.Equal(new TextPosition(1, 1), s.Caret);
        s.MoveVertically(1, false);
        Assert.InRange(Math.Abs(Whole(s).CaretAt(s.Caret).X - x), 0, 4000);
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
        Assert.DoesNotContain(s.Runs(s.Selection), r => r.b != 0);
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

    /// <summary>What the user switches on at a caret is the shell's to hold; the core gets it with the text, as one undo step.</summary>
    [CoreV11Fact]
    public void APendingFormatGoesInWithTheNextText()
    {
        using var host = Host("");
        var s = host.Session;
        TextFormat Now() => new[] { TextFormat.Bold, TextFormat.Italic, TextFormat.Underline }.Where(s.HasFormat).Aggregate(TextFormat.None, (a, b) => a | b);
        var shown = new List<TextFormat>(); // what the ribbon shows after each change
        s.Changed += _ => shown.Add(Now());

        s.ToggleFormat(TextFormat.Bold);
        s.ToggleFormat(TextFormat.Italic);
        s.ToggleFormat(TextFormat.Bold);
        s.ToggleFormat(TextFormat.Underline);
        const TextFormat chosen = TextFormat.Italic | TextFormat.Underline;
        Assert.Equal((chosen, 0), (Now(), s.Revision));
        Assert.False(host.HasUnsavedChanges);
        Assert.False(s.Undo()); // nothing has reached the core yet

        shown.Clear();
        s.Insert("\n"); // it survives Enter on an empty line
        s.Insert("ab\ncd");
        s.Insert("e");
        Assert.Equal([chosen, chosen, chosen], shown);
        s.SelectAll();
        Assert.All(s.Runs(s.Selection), run => Assert.Equal(chosen, EditorSession.FormatOf(run)));
        Assert.Equal(["", "ab", "cde"], Paragraphs(host));

        // One step each: text and format go and come back together.
        Assert.True(s.Undo());
        Assert.True(s.Undo());
        Assert.Equal(["", ""], Paragraphs(host));
        Assert.True(s.Redo());
        s.SelectAll();
        Assert.Equal(chosen, Now());

        // Switching a format off in the middle of formatted text works the same way.
        s.MoveTo(new(1, 1));
        s.ToggleFormat(TextFormat.Italic);
        s.Insert("x");
        s.Select(new(1, 1), new(1, 2));
        Assert.Equal(TextFormat.Underline, Now());
        s.Select(new(1, 2), new(1, 3));
        Assert.Equal(chosen, Now());
        // Moving the caret, deleting and undoing drop what was not used.
        foreach (var action in new Action[] { () => s.MoveHorizontally(Back, false), () => s.Erase(Back), () => s.Undo() })
        {
            s.MoveTo(new(1, 3));
            s.ToggleFormat(TextFormat.Bold);
            Assert.True(s.HasFormat(TextFormat.Bold));
            action();
            Assert.False(s.HasFormat(TextFormat.Bold));
        }
    }

    [CoreV13Fact]
    public void AnEmptyLineShowsTheFormatThatTypingContinues()
    {
        using var host = Host("");
        var s = host.Session;
        s.ToggleFormat(TextFormat.Bold);
        s.Insert("a");
        s.Insert("\n");
        s.MoveTo(new(0, 0));
        s.MoveTo(new(1, 0)); // no pending format any more; this is the core's
        Assert.True(s.HasFormat(TextFormat.Bold));
        s.ToggleFormat(TextFormat.Bold);
        Assert.False(s.HasFormat(TextFormat.Bold));
        s.Insert("b");
        s.SelectAll();
        Assert.Equal([1, 0], s.Runs(s.Selection).Select(r => r.b));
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
            var caret = Whole(s).CaretAt(at, s.CaretUpstream);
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
        var g = Whole(host.Session);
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
        var run = Assert.Single(Whole(host.Session).Display.lines[0].runs);
        Assert.Equal(text, run.text); // the document keeps what was typed
        var pieces = DrawnText.Pieces(run, FontHas).ToArray();
        Assert.Equal(["a", "\u00E9", "x ", "\u010F", "y ", "q\u0301", "z ", "o\u0305", "w ", "\u65E5", "v"], pieces.Select(p => p.Text));
        // Every piece starts at the caret position of its first original character.
        int[] starts = [0, 1, 4, 6, 9, 11, 14, 16, 19, 21, 24];
        Assert.Equal(starts.Select(b => Whole(host.Session).CaretAt(new(0, (ulong)b)).X), pieces.Select(p => p.X));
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
            var height = whole.Covering(0, 1).Display.pages * (long)whole.Covering(0, 1).Display.page.h;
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
            var (a, b) = (whole.Covering(0, 1), part.Covering(top, bottom));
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
        for (var line = 0; line < whole.Covering(0, 1).LineCount; line++)
            foreach (var position in new[] { whole.Covering(0, 1).LineStart(line), whole.Covering(0, 1).LineEnd(line) })
                foreach (var upstream in new[] { false, true })
                    foreach (var end in whole.Covering(0, 1).Display.lines.Select(l => l.y + l.h))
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

    [CoreV12Fact]
    public void LinesPagesAndFormatsAreFoundWithoutTheWholeLayout()
    {
        var random = new Random(3);
        using var host = Host("\n\n" + string.Join('\n', Enumerable.Range(0, 260).Select(i =>
            i % 60 == 20 ? "[table]" : string.Join(' ', Enumerable.Repeat("w\u00f6rd", random.Next(40))))));
        var s = host.Session;
        for (var i = 0; i < 25; i++)
        {
            var paragraph = (ulong)random.Next(200);
            s.Select(new(paragraph, (ulong)random.Next(200)), new(paragraph + (ulong)random.Next(3), (ulong)random.Next(200)));
            if (!s.Selection.IsEmpty) s.ToggleFormat(TextFormat.Bold);
        }
        s.MoveTo(default);

        var text = new AccessibleText(s);
        var whole = Whole(s);
        Assert.True(whole.Display.pages > 3);
        var lines = Enumerable.Range(0, whole.LineCount).ToArray();
        int Start(int line) => text.OffsetOf(whole.LineStart(line));
        var runs = whole.Display.lines.SelectMany(l => l.runs.Where(r => r.text.Length > 0)
            .Select(r => (Start: text.OffsetOf(new((ulong)l.para, (ulong)r.byte_start)), r.b))).ToArray();
        var expected = new Dictionary<AccessibleUnit, int[]>
        {
            [AccessibleUnit.Line] = [.. lines.Select(Start).Distinct()],
            [AccessibleUnit.Page] = [.. lines.GroupBy(i => whole.PageOf(whole.Display.lines[i].y)).Select(page => Start(page.First()))],
            [AccessibleUnit.Format] = [0, .. runs.Zip(runs.Skip(1)).Where(p => p.First.b != p.Second.b).Select(p => p.Second.Start)],
            [AccessibleUnit.Paragraph] = [0, .. Enumerable.Range(0, text.Length).Where(i => text.Text[i] == '\n').Select(i => i + 1)],
            [AccessibleUnit.Document] = [0],
        };
        Assert.True(expected[AccessibleUnit.Format].Length > 10);
        foreach (var (unit, starts) in expected)
        {
            var offsets = starts.SelectMany(i => new[] { i - 1, i, i + 1 }).Concat(Enumerable.Range(0, 100).Select(_ => random.Next(text.Length)));
            foreach (var offset in offsets.Append(text.Length).Where(i => i >= 0 && i <= text.Length).Distinct().Order())
            {
                Assert.Equal((unit, offset, starts.Where(i => i > offset).FirstOrDefault(text.Length)), (unit, offset, text.Next(unit, offset)));
                Assert.Equal((unit, offset, starts.LastOrDefault(i => i < offset)), (unit, offset, text.Previous(unit, offset)));
            }
        }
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
        Assert.Equal(1, r.Attribute(s, run => run.b, "mixed"));
        Assert.Equal("mixed", Range(host, 0, 7).Attribute(s, run => run.b, "mixed"));
        var rects = Whole(s).Rectangles(new(new(0, 4), new(1, 2))).ToArray();
        Assert.Equal(2, rects.Length);
        Assert.Equal(Whole(s).CaretAt(new(0, 4)).X, rects[0].X);
        Assert.Equal(Whole(s).CaretAt(new(1, 2)).X, rects[1].X + rects[1].Width);
        Assert.Empty(Whole(s).Rectangles(new(new(0, 1), new(0, 1))));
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
