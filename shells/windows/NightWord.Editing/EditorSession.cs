using System.Text;
using Nightlife.Interop;

namespace NightWord.Editing;

public enum EditorChange { Selection, Text }

/// <summary>
/// Caret, selection and editing commands for one open document. Every change to the text is one bridge transaction, and
/// character and word boundaries come from nl_doc_boundary. The only state kept here is the selection and the display list.
/// </summary>
public sealed class EditorSession(NightlifeDocument document)
{
    /// <summary>US Letter. The core puts the margins inside this width.</summary>
    public const uint PageWidth = 612_000;

    private DisplayGeometry? _geometry;
    private long? _goalX;
    private TextFormat _typingMask, _typingValues;

    public NightlifeDocument Document { get; } = document;
    public DisplayGeometry Geometry => _geometry ??= new(Document.Layout(PageWidth));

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

    public void SelectAll() => Select(default, Geometry.LineEnd(Geometry.LineCount - 1));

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
        var (position, upstream) = Geometry.HitTest(x, y);
        MoveTo(SnapToCharacter(position), extend, upstream);
    }

    public void MoveHorizontally(BoundaryDirection direction, bool extend, bool byWord = false)
    {
        var kind = byWord ? BoundaryKind.Word : BoundaryKind.Grapheme;
        if (!extend && !byWord && !Selection.IsEmpty)
            MoveTo(direction == BoundaryDirection.Previous ? Selection.Start : Selection.End);
        else
            MoveTo(Adjacent(Caret, kind, direction), extend);
    }

    /// <summary>Up or down by lines, keeping the horizontal place across lines of different lengths.</summary>
    public void MoveVertically(int lines, bool extend)
    {
        var from = Geometry.LineOf(Caret, CaretUpstream);
        MoveToLine(Math.Clamp(from + lines, 0, Geometry.LineCount - 1), extend);
    }

    /// <summary>Page Up and Page Down: by a distance in milli-points.</summary>
    public void MoveVerticallyBy(long distance, bool extend) =>
        MoveToLine(Geometry.LineAtY(Geometry.CaretAt(Caret, CaretUpstream).Y + distance), extend);

    private void MoveToLine(int line, bool extend)
    {
        var x = _goalX ?? Geometry.CaretAt(Caret, CaretUpstream).X;
        var (position, upstream) = Geometry.AtX(line, x);
        MoveTo(SnapToCharacter(position), extend, upstream);
        _goalX = x;
    }

    public void MoveToLineEdge(bool end, bool extend)
    {
        var line = Geometry.LineOf(Caret, CaretUpstream);
        MoveTo(end ? Geometry.LineEnd(line) : Geometry.LineStart(line), extend, upstream: end);
    }

    public void MoveToDocumentEdge(bool end, bool extend) =>
        MoveTo(end ? Geometry.LineEnd(Geometry.LineCount - 1) : default, extend);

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
    private TextPosition Valid(TextPosition position) => SnapToCharacter(Geometry.Nearest(position));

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
        });
        // Typing goes on in the chosen format until the caret is moved.
        (_typingMask, _typingValues) = (mask, values);
    }

    /// <summary>Backspace or Delete: the selection if there is one, else the neighbouring character or word.</summary>
    public void Erase(BoundaryDirection direction, bool byWord = false)
    {
        var range = Selection.IsEmpty
            ? TextRange.Between(Caret, Adjacent(Caret, byWord ? BoundaryKind.Word : BoundaryKind.Grapheme, direction))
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
        var any = false;
        foreach (var run in Geometry.Runs(Selection))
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

    private void Edit(Func<NightlifeTransaction, TextPosition> change, TextPosition? anchor = null)
    {
        TextPosition caret;
        using (var txn = Document.BeginTransaction())
        {
            caret = change(txn);
            txn.Commit();
        }
        TextChanged();
        Finish(caret, anchor ?? caret);
    }

    private void TextChanged()
    {
        _geometry = null;
        _goalX = null;
        _typingMask = TextFormat.None;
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
