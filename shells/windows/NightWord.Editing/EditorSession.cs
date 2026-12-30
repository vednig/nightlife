using System.Text;
using Nightlife.Interop;

namespace NightWord.Editing;

public enum EditorChange { Selection, Text }

/// <summary>
/// Caret, selection and editing commands for one open document. Every change to the text is one bridge transaction, and
/// character and word boundaries come from nl_doc_boundary. The only state kept here is the selection and the display list.
/// </summary>
/// <remarks>
/// Laying out and parsing a long document takes longer than a frame (PERF-001), and the core refuses it for a very long one
/// (v1.3). With a v1.2 core the session therefore only ever asks for a few pages: those around the viewport, and for a line
/// elsewhere, such as a caret that is scrolled away, those around it, which it finds by bisection.
/// </remarks>
/// <param name="ranged">For tests; by default it depends on the core's version.</param>
public sealed class EditorSession(NightlifeDocument document, bool? ranged = null)
{
    /// <summary>Lay the document out at its own page width.</summary>
    public const uint DocumentWidth = 0;

    /// <summary>How much to lay out at a time away from the viewport: about a page.</summary>
    private const long Span = 800_000;

    private readonly bool _ranged = ranged ?? NightlifeContext.HasLayoutRange;
    // The whole layout (old cores only), the part around the viewport, and the part looked at last elsewhere.
    private DisplayGeometry? _whole, _part, _elsewhere;
    private (long From, long To) _viewport = (0, 1_000_000);
    private long? _goalX;
    // The pending format: what the user switched on or off at the caret, for the text typed next. The core does not know it.
    private TextFormat _typingMask, _typingValues;

    public NightlifeDocument Document { get; } = document;

    /// <summary>Where Ctrl+Left and Ctrl+Right stop: at the starts of words, as Windows apps do. Old cores know only every boundary.</summary>
    internal BoundaryKind WordStop { get; } = NightlifeContext.HasWordStops ? BoundaryKind.WordStart : BoundaryKind.Word;

    /// <summary>Tells the session what is on screen, in display-list coordinates.</summary>
    public DisplayGeometry Show(long from, long to)
    {
        _viewport = (from, to);
        return Covering(from, to);
    }

    /// <summary>A layout that has at least the lines and blocks in [from, to).</summary>
    public DisplayGeometry Covering(long from, long to)
    {
        if (!_ranged) return Whole;
        if (_part?.Covers(from, to) == true) return _part;
        // Half a viewport more on each side, so that scrolling a little needs no new layout.
        var spare = (to - from) / 2;
        return _part = Part(from - spare, to + spare);
    }

    private DisplayGeometry Whole => _whole ??= new(Document.Layout(DocumentWidth));

    private DisplayGeometry Part(long from, long to)
    {
        (from, to) = (Math.Max(0, from), Math.Max(0, to));
        return new(Document.LayoutRange(DocumentWidth, (ulong)from, (ulong)to), (from, to));
    }

    /// <summary>A layout that has every line that could show the position.</summary>
    public DisplayGeometry Around(TextPosition position)
    {
        if (Known(g => g.Contains(position)) is { } known) return known;
        // Somewhere between these heights. The part looked at grows when they get close, so in the end it has both sides
        // of a page break or of a tall placeholder, or the whole document.
        var (low, high, span) = (0L, Height, Span);
        while (true)
        {
            if (high - low <= span) span *= 2;
            var middle = low + (high - low) / 2;
            var part = Part(middle - span / 2, middle + span / 2);
            if (part.Contains(position)) return _elsewhere = part;
            if (part.LineCount == 0) span *= 2;
            else if (position <= part.LineStart(0)) high = Math.Min(high, part.Display.lines[0].y);
            else low = Math.Max(low, part.Display.lines[^1].y);
        }
    }

    /// <summary>A layout that has the line at a height, or the lines above and below it when there is none.</summary>
    private DisplayGeometry AtHeight(long y)
    {
        if (Known(g => g.ContainsY(y)) is { } known) return known;
        for (var span = Span; ; span *= 2)
            if (Part(y - span / 2, y + span / 2) is var part && part.ContainsY(y)) return _elsewhere = part;
    }

    private DisplayGeometry? Known(Func<DisplayGeometry, bool> suits)
    {
        if (!_ranged) return Whole;
        var part = _part ?? Covering(_viewport.From, _viewport.To);
        return suits(part) ? part : _elsewhere is not null && suits(_elsewhere) ? _elsewhere : null;
    }

    /// <summary>Total height of the document in display-list coordinates.</summary>
    private long Height => (_part ?? Covering(_viewport.From, _viewport.To)).Display.total_h!.Value;

    /// <summary>
    /// The line at a position and all that follow in a direction, to the document's edge, a few pages at a time.
    /// </summary>
    internal IEnumerable<(DisplayGeometry Geometry, int Line)> Lines(TextPosition from, BoundaryDirection direction = BoundaryDirection.Next, bool upstream = false)
    {
        var geometry = Around(from);
        var line = geometry.LineOf(from, upstream);
        while (true)
        {
            yield return (geometry, line);
            if (direction == BoundaryDirection.Next)
            {
                if (++line < geometry.LineCount) continue;
                if (geometry.EndsDocument) yield break;
                var y = geometry.Display.lines[^1].y + geometry.Display.lines[^1].h;
                for (var span = Span; ; span *= 2)
                {
                    geometry = Part(y, y + span);
                    line = Array.FindIndex(geometry.Display.lines, l => l.y >= y);
                    if (line >= 0) break;
                    if (geometry.EndsDocument) yield break;
                }
            }
            else
            {
                if (--line >= 0) continue;
                if (geometry.StartsDocument) yield break;
                var y = geometry.Display.lines[0].y;
                for (var span = Span; ; span *= 2)
                {
                    geometry = Part(y - span, y);
                    line = Array.FindLastIndex(geometry.Display.lines, l => l.y < y);
                    if (line >= 0) break;
                    if (geometry.StartsDocument) yield break;
                }
            }
        }
    }

    /// <summary>The runs that share at least one character with the range, in order.</summary>
    public IEnumerable<DisplayRun> Runs(TextRange range)
    {
        foreach (var (geometry, index) in Lines(range.Start))
        {
            if (geometry.LineStart(index) >= range.End) yield break;
            var line = geometry.Display.lines[index];
            foreach (var run in line.runs)
            {
                var start = new TextPosition((ulong)line.para, (ulong)run.byte_start);
                var end = start with { Offset = start.Offset + (ulong)Encoding.UTF8.GetByteCount(run.text) };
                if (start < end && start < range.End && end > range.Start) yield return run;
            }
        }
    }

    private DisplayGeometry AroundCaret => Around(Caret);
    public LayoutRect CaretRect => AroundCaret.CaretAt(Caret, CaretUpstream);

    /// <summary>The run whose look text typed at the caret takes on.</summary>
    public DisplayRun CaretRun => AroundCaret.RunAt(Caret);

    /// <summary>The moving end of the selection, and the end that stays put.</summary>
    public TextPosition Caret { get; private set; }
    public TextPosition Anchor { get; private set; }
    /// <summary>The caret shows at the end of a wrapped line, not at the start of the next.</summary>
    public bool CaretUpstream { get; private set; }

    public TextRange Selection => TextRange.Between(Anchor, Caret);

    /// <summary>Goes up with every change to the text.</summary>
    public int Revision { get; private set; }

    public event Action<EditorChange>? Changed;

    // ---- Caret and selection ----

    public void MoveTo(TextPosition position, bool extend = false, bool upstream = false)
    {
        _goalX = null;
        _typingMask = TextFormat.None;
        Place(position, extend, upstream);
    }

    public void Select(TextPosition anchor, TextPosition caret)
    {
        MoveTo(Valid(anchor));
        MoveTo(Valid(caret), extend: true);
    }

    public void SelectAll() => Select(default, End);

    private TextPosition End
    {
        get { var last = Document.ParagraphCount - 1; return new(last, ParagraphLength(last)); }
    }

    /// <summary>A double-click: the word, or the spaces or the punctuation mark there. So it needs every word boundary.</summary>
    public void SelectWord(TextPosition at)
    {
        at = Valid(at);
        var end = Step(at, BoundaryKind.Word, BoundaryDirection.Next);
        var start = Step(end, BoundaryKind.Word, BoundaryDirection.Previous);
        Select(start, end);
    }

    /// <summary>A click or drag at display-list coordinates.</summary>
    public void Point(long x, long y, bool extend)
    {
        var (position, upstream) = HitTest(x, y);
        MoveTo(position, extend, upstream);
    }

    public (TextPosition Position, bool Upstream) HitTest(long x, long y)
    {
        var (position, upstream) = AtHeight(y).HitTest(x, y);
        return (SnapToCharacter(position), upstream);
    }

    public void MoveHorizontally(BoundaryDirection direction, bool extend, bool byWord = false)
    {
        var kind = byWord ? WordStop : BoundaryKind.Grapheme;
        if (!extend && !byWord && !Selection.IsEmpty)
            MoveTo(direction == BoundaryDirection.Previous ? Selection.Start : Selection.End);
        else
            MoveTo(Adjacent(Caret, kind, direction), extend);
    }

    /// <summary>Up or down by lines, keeping the horizontal place across lines of different lengths.</summary>
    public void MoveVertically(int lines, bool extend)
    {
        var direction = lines < 0 ? BoundaryDirection.Previous : BoundaryDirection.Next;
        var (geometry, line) = Lines(Caret, direction, CaretUpstream).Take(Math.Abs(lines) + 1).Last();
        MoveToLine(geometry, line, extend);
    }

    /// <summary>Page Up and Page Down: by a distance in milli-points.</summary>
    public void MoveVerticallyBy(long distance, bool extend)
    {
        var x = _goalX ??= CaretRect.X;
        var y = CaretRect.Y + distance;
        // The view scrolls along, so lay out the place it will scroll to.
        Covering(Math.Max(0, y - Math.Abs(distance)), Math.Max(0, y + Math.Abs(distance)));
        var geometry = AtHeight(y);
        MoveToLine(geometry, geometry.LineAtY(y), extend);
    }

    private void MoveToLine(DisplayGeometry geometry, int line, bool extend)
    {
        var x = _goalX ?? CaretRect.X;
        var (position, upstream) = geometry.AtX(line, x);
        MoveTo(SnapToCharacter(position), extend, upstream);
        _goalX = x;
    }

    public void MoveToLineEdge(bool end, bool extend)
    {
        var geometry = AroundCaret;
        var line = geometry.LineOf(Caret, CaretUpstream);
        MoveTo(end ? geometry.LineEnd(line) : geometry.LineStart(line), extend, upstream: end);
    }

    public void MoveToDocumentEdge(bool end, bool extend) =>
        MoveTo(end ? End : default, extend);

    private void Place(TextPosition position, bool extend, bool upstream)
    {
        Caret = position;
        CaretUpstream = upstream;
        if (!extend) Anchor = position;
        Changed?.Invoke(EditorChange.Selection);
    }

    /// <summary>The next stop in a direction, moving on to the neighbouring paragraph at a paragraph's edge.</summary>
    private TextPosition Adjacent(TextPosition from, BoundaryKind kind, BoundaryDirection direction)
    {
        var next = Step(from, kind, direction);
        if (next != from) return next;
        if (direction == BoundaryDirection.Previous)
            return from.Paragraph == 0 ? from : new(from.Paragraph - 1, ParagraphLength(from.Paragraph - 1));
        return from.Paragraph + 1 < Document.ParagraphCount ? new(from.Paragraph + 1, 0) : from;
    }

    internal TextPosition Step(TextPosition start, BoundaryKind kind, BoundaryDirection direction) =>
        new(start.Paragraph, Document.Boundary(start.Paragraph, start.Offset, kind, direction));

    /// <summary>The display list has a stop after every code point; the caret may only rest between user characters.</summary>
    private TextPosition SnapToCharacter(TextPosition position)
    {
        var next = Step(position, BoundaryKind.Grapheme, BoundaryDirection.Next);
        return next == position ? position : Step(next, BoundaryKind.Grapheme, BoundaryDirection.Previous);
    }

    /// <summary>Brings a position that may be stale (after undo, or from an assistive tool) back into the text.</summary>
    private TextPosition Valid(TextPosition position)
    {
        if (position.Paragraph >= Document.ParagraphCount) return End;
        var text = Encoding.UTF8.GetBytes(Document.ParagraphText(position.Paragraph));
        var offset = (int)Math.Min(position.Offset, (ulong)text.Length);
        while (offset > 0 && offset < text.Length && (text[offset] & 0xC0) == 0x80) offset--; // inside a UTF-8 character
        return SnapToCharacter(position with { Offset = (ulong)offset });
    }

    private ulong ParagraphLength(ulong paragraph) => (ulong)Encoding.UTF8.GetByteCount(Document.ParagraphText(paragraph));

    // ---- Editing ----

    /// <summary>Types or pastes text over the selection. Line ends of any kind start a new paragraph.</summary>
    public void Insert(string text)
    {
        text = Clean(text);
        if (text.Length == 0) return;
        var range = Selection;
        var (mask, values) = (_typingMask, _typingValues);
        Edit(txn =>
        {
            Delete(txn, range);
            txn.InsertText(range.Start.Paragraph, range.Start.Offset, Encoding.UTF8.GetBytes(text));
            var at = range.Start;
            var first = true;
            foreach (var piece in text.Split('\n'))
            {
                if (!first) at = new(at.Paragraph + 1, 0);
                first = false;
                var length = (ulong)Encoding.UTF8.GetByteCount(piece);
                if (mask != 0 && length > 0) txn.SetFormat(at.Paragraph, at.Offset, length, mask, values);
                at = at with { Offset = at.Offset + length };
            }
            return at;
        }, keepsTypingFormat: true); // typing goes on in it, also on a new line, until the caret is moved
    }

    /// <summary>Backspace or Delete: the selection if there is one, else the neighbouring character or word.</summary>
    public void Erase(BoundaryDirection direction, bool byWord = false)
    {
        var range = Selection.IsEmpty
            ? TextRange.Between(Caret, Adjacent(Caret, byWord ? WordStop : BoundaryKind.Grapheme, direction))
            : Selection;
        if (range.IsEmpty) return;
        Edit(txn => { Delete(txn, range); return range.Start; });
    }

    private void Delete(NightlifeTransaction txn, TextRange range)
    {
        if (range.IsEmpty) return;
        // A paragraph break counts as one byte, so a range across paragraphs is one delete.
        ulong length = 0;
        for (var p = range.Start.Paragraph; p < range.End.Paragraph; p++) length += ParagraphLength(p) + 1;
        txn.DeleteText(range.Start.Paragraph, range.Start.Offset, length + range.End.Offset - range.Start.Offset);
    }

    /// <summary>True when the whole selection has the format, or when text typed at the caret would.</summary>
    public bool HasFormat(TextFormat format)
    {
        if (Selection.IsEmpty && (_typingMask & format) != 0) return (_typingValues & format) != 0;
        if (Selection.IsEmpty) return (FormatOf(CaretRun) & format) != 0;
        var any = false;
        foreach (var run in Runs(Selection))
        {
            if ((FormatOf(run) & format) == 0) return false;
            any = true;
        }
        return any;
    }

    public static TextFormat FormatOf(DisplayRun run) =>
        (run.b != 0 ? TextFormat.Bold : 0) | (run.i != 0 ? TextFormat.Italic : 0) | (run.u != 0 ? TextFormat.Underline : 0);

    /// <summary>Turns a format on, or off if the whole selection already has it. Without a selection it applies to what is typed next.</summary>
    public void ToggleFormat(TextFormat format)
    {
        var on = !HasFormat(format);
        var (anchor, caret, range) = (Anchor, Caret, Selection);
        if (range.IsEmpty)
        {
            _typingMask |= format;
            _typingValues = on ? _typingValues | format : _typingValues & ~format;
            Changed?.Invoke(EditorChange.Selection);
            return;
        }
        Edit(txn =>
        {
            for (var p = range.Start.Paragraph; p <= range.End.Paragraph; p++)
            {
                var from = p == range.Start.Paragraph ? range.Start.Offset : 0;
                var to = p == range.End.Paragraph ? range.End.Offset : ParagraphLength(p);
                if (to > from) txn.SetFormat(p, from, to - from, format, on ? format : TextFormat.None);
            }
            return caret;
        }, anchor);
    }

    public bool Undo() => Restored(Document.Undo());

    public bool Redo() => Restored(Document.Redo());

    private bool Restored(bool did)
    {
        if (!did) return false;
        // The text the caret stood in may be gone.
        var (caret, anchor) = (Caret, Anchor);
        TextChanged();
        caret = Valid(caret);
        Finish(caret, anchor == Caret ? caret : Valid(anchor));
        return true;
    }

    /// <summary>
    /// One undo step. When the core refuses a part of it or the commit, nothing has changed: not the text, the selection or
    /// the pending format. The view is told to draw all that again before the error goes on to the user.
    /// </summary>
    private void Edit(Func<NightlifeTransaction, TextPosition> change, TextPosition? anchor = null, bool keepsTypingFormat = false)
    {
        TextPosition caret;
        try
        {
            using var txn = Document.BeginTransaction();
            caret = change(txn);
            txn.Commit();
        }
        catch (BridgeException e) when (!e.ContextLost)
        {
            Changed?.Invoke(EditorChange.Selection);
            throw;
        }
        TextChanged(keepsTypingFormat);
        Finish(caret, anchor ?? caret);
    }

    private void TextChanged(bool keepsTypingFormat = false)
    {
        _whole = _part = _elsewhere = null;
        _goalX = null;
        if (!keepsTypingFormat) _typingMask = TextFormat.None;
        Revision++;
    }

    private void Finish(TextPosition caret, TextPosition anchor)
    {
        Caret = caret;
        Anchor = anchor;
        CaretUpstream = false;
        Changed?.Invoke(EditorChange.Text);
    }

    /// <summary>The selection as plain text for the clipboard, paragraphs separated by <paramref name="lineEnd"/>.</summary>
    public string SelectedText(string lineEnd = "\n")
    {
        var range = Selection;
        var text = new StringBuilder();
        for (var p = range.Start.Paragraph; p <= range.End.Paragraph; p++)
        {
            var bytes = Encoding.UTF8.GetBytes(Document.ParagraphText(p));
            var from = p == range.Start.Paragraph ? (int)range.Start.Offset : 0;
            var to = p == range.End.Paragraph ? (int)range.End.Offset : bytes.Length;
            if (p != range.Start.Paragraph) text.Append(lineEnd);
            text.Append(Encoding.UTF8.GetString(bytes, from, to - from));
        }
        return text.ToString();
    }

    /// <summary>Line ends become '\n' and control characters the bridge rejects are dropped.</summary>
    private static string Clean(string text)
    {
        var clean = new StringBuilder(text.Length);
        foreach (var c in text.ReplaceLineEndings("\n"))
            if (c is '\n' or '\t' or '\v' || !char.IsControl(c)) clean.Append(c);
        return clean.ToString();
    }
}
