using System.Text;
using Nightlife.Interop;

namespace NightWord.Editing;

/// <summary>UI Automation text units, from small to large.</summary>
public enum AccessibleUnit { Character, Format, Word, Line, Paragraph, Page, Document }

/// <summary>
/// The document as one string for UI Automation: paragraphs joined by '\n', offsets in UTF-16 code units.
/// A snapshot of one <see cref="EditorSession.Revision"/>; make a new one when the text changes.
/// </summary>
public sealed class AccessibleText
{
    private readonly EditorSession _session;
    private readonly string[] _paragraphs;
    private readonly int[] _starts;
    private readonly Dictionary<AccessibleUnit, int[]> _unitStarts = [];

    public AccessibleText(EditorSession session)
    {
        _session = session;
        Revision = session.Revision;
        _paragraphs = new string[checked((int)session.Document.ParagraphCount)];
        _starts = new int[_paragraphs.Length];
        var at = 0;
        for (var i = 0; i < _paragraphs.Length; i++)
        {
            _paragraphs[i] = session.Document.ParagraphText((ulong)i);
            _starts[i] = at;
            at += _paragraphs[i].Length + 1;
        }
        Text = string.Join('\n', _paragraphs);
    }

    public int Revision { get; }
    public string Text { get; }
    public int Length => Text.Length;

    public int OffsetOf(TextPosition position)
    {
        var paragraph = _paragraphs[(int)position.Paragraph];
        return _starts[(int)position.Paragraph] + Utf16Length(paragraph, position.Offset);
    }

    public TextPosition PositionOf(int offset)
    {
        offset = Math.Clamp(offset, 0, Length);
        var p = Array.BinarySearch(_starts, offset);
        if (p < 0) p = ~p - 1;
        var inParagraph = offset - _starts[p];
        var text = _paragraphs[p];
        // Never split a surrogate pair.
        if (inParagraph > 0 && inParagraph < text.Length && char.IsLowSurrogate(text[inParagraph])) inParagraph--;
        return new((ulong)p, (ulong)Encoding.UTF8.GetByteCount(text.AsSpan(0, inParagraph)));
    }

    private static int Utf16Length(string text, ulong bytes)
    {
        var length = 0;
        ulong at = 0;
        foreach (var rune in text.EnumerateRunes())
        {
            if (at >= bytes) break;
            at += (ulong)rune.Utf8SequenceLength;
            length += rune.Utf16SequenceLength;
        }
        return length;
    }

    /// <summary>The start of the next unit after <paramref name="offset"/>, or the end of the text.</summary>
    public int Next(AccessibleUnit unit, int offset)
    {
        if (offset >= Length) return Length;
        if (unit is AccessibleUnit.Character or AccessibleUnit.Word)
        {
            var from = PositionOf(offset);
            var to = _session.Step(from, Kind(unit), BoundaryDirection.Next);
            return to == from ? offset + 1 : OffsetOf(to); // at a paragraph's end the '\n' is a unit
        }
        var starts = UnitStarts(unit);
        var i = Array.BinarySearch(starts, offset);
        i = i < 0 ? ~i : i + 1;
        return i < starts.Length ? starts[i] : Length;
    }

    /// <summary>The start of the last unit that begins before <paramref name="offset"/>, or 0.</summary>
    public int Previous(AccessibleUnit unit, int offset)
    {
        if (offset <= 0) return 0;
        if (unit is AccessibleUnit.Character or AccessibleUnit.Word)
        {
            var from = PositionOf(offset);
            var to = _session.Step(from, Kind(unit), BoundaryDirection.Previous);
            return to == from ? offset - 1 : OffsetOf(to);
        }
        var starts = UnitStarts(unit);
        var i = Array.BinarySearch(starts, offset);
        return starts[(i < 0 ? ~i : i) - 1];
    }

    /// <summary>The unit that contains <paramref name="offset"/>; at the end of the text, the last unit.</summary>
    public (int Start, int End) Enclosing(AccessibleUnit unit, int offset)
    {
        if (Length == 0) return (0, 0);
        var end = offset >= Length ? Length : Next(unit, offset);
        var start = Previous(unit, end);
        return (start, end);
    }

    private static BoundaryKind Kind(AccessibleUnit unit) => unit == AccessibleUnit.Word ? BoundaryKind.Word : BoundaryKind.Grapheme;

    private int[] UnitStarts(AccessibleUnit unit)
    {
        if (_unitStarts.TryGetValue(unit, out var known)) return known;
        var geometry = _session.Geometry;
        var lines = Enumerable.Range(0, geometry.LineCount);
        var starts = unit switch
        {
            AccessibleUnit.Line => lines.Select(i => OffsetOf(geometry.LineStart(i))),
            AccessibleUnit.Paragraph => _starts,
            AccessibleUnit.Page => lines.Where(i => i == 0 || geometry.PageOf(geometry.Display.lines[i].y) != geometry.PageOf(geometry.Display.lines[i - 1].y))
                .Select(i => OffsetOf(geometry.LineStart(i))),
            AccessibleUnit.Format => FormatStarts(geometry),
            _ => [0],
        };
        return _unitStarts[unit] = [.. starts.Distinct()];
    }

    private IEnumerable<int> FormatStarts(DisplayGeometry geometry)
    {
        TextFormat? last = null;
        foreach (var line in geometry.Display.lines)
            foreach (var run in line.runs)
            {
                if (run.text.Length == 0 && last is not null) continue;
                var format = EditorSession.FormatOf(run);
                if (format != last) yield return last is null ? 0 : OffsetOf(new((ulong)line.para, (ulong)run.byte_start));
                last = format;
            }
    }
}

/// <summary>
/// A UI Automation text range: always start &lt;= end, with the movement rules of ITextRangeProvider
/// (https://learn.microsoft.com/windows/win32/winauto/uiauto-implementingtextandtextrange).
/// </summary>
public sealed class AccessibleRange
{
    private readonly Func<AccessibleText> _text;

    public AccessibleRange(Func<AccessibleText> text, int start, int end)
    {
        _text = text;
        (Start, End) = start <= end ? (start, end) : (end, start);
        Clamp();
    }

    public int Start { get; private set; }
    public int End { get; private set; }

    /// <summary>The current text. A client may keep a range while the document changes, so it is clamped on every use.</summary>
    public AccessibleText Text { get { Clamp(); return _text(); } }

    private void Clamp()
    {
        var length = _text().Length;
        Start = Math.Clamp(Start, 0, length);
        End = Math.Clamp(End, Start, length);
    }

    public AccessibleRange Clone() => new(_text, Start, End);

    public string GetText(int maxLength)
    {
        var text = Text.Text[Start..End];
        return maxLength >= 0 && maxLength < text.Length ? text[..maxLength] : text;
    }

    public void Expand(AccessibleUnit unit) => (Start, End) = Text.Enclosing(unit, Start);

    /// <summary>Moves the range by whole units and returns how many it really moved (0 at the edges).</summary>
    public int Move(AccessibleUnit unit, int count)
    {
        var text = Text;
        if (Start == End)
        {
            var moved = Steps(text, unit, Start, count, out var at);
            Start = End = at;
            return moved;
        }
        Expand(unit);
        var origin = Start;
        var steps = Steps(text, unit, Start, count, out var target);
        // A range that holds text cannot stand after the last unit.
        if (count > 0 && target >= text.Length)
        {
            target = text.Previous(unit, text.Length);
            steps--;
        }
        if (target == origin) return 0;
        (Start, End) = text.Enclosing(unit, target);
        return steps;
    }

    public int MoveEndpoint(bool start, AccessibleUnit unit, int count)
    {
        var moved = Steps(Text, unit, start ? Start : End, count, out var target);
        SetEndpoint(start, target);
        return moved;
    }

    /// <summary>Sets one end; when the ends would cross, the other end follows.</summary>
    public void SetEndpoint(bool start, int offset)
    {
        if (start) (Start, End) = (offset, Math.Max(offset, End));
        else (Start, End) = (Math.Min(Start, offset), offset);
    }

    private static int Steps(AccessibleText text, AccessibleUnit unit, int from, int count, out int target)
    {
        target = from;
        var moved = 0;
        while (moved != count)
        {
            var next = count > 0 ? text.Next(unit, target) : text.Previous(unit, target);
            if (next == target) break;
            target = next;
            moved += Math.Sign(count);
        }
        return moved;
    }

    public AccessibleRange? Find(string value, bool backward, bool ignoreCase)
    {
        if (value.Length == 0) return null;
        var text = GetText(-1);
        var comparison = ignoreCase ? StringComparison.CurrentCultureIgnoreCase : StringComparison.CurrentCulture;
        var at = backward ? text.LastIndexOf(value, comparison) : text.IndexOf(value, comparison);
        return at < 0 ? null : new(_text, Start + at, Start + at + value.Length);
    }

    /// <summary>The value all runs in the range share, or <paramref name="mixed"/> when they differ.</summary>
    public object Attribute(DisplayGeometry geometry, Func<DisplayRun, object> value, object mixed)
    {
        var text = Text;
        var values = geometry.Runs(new(text.PositionOf(Start), text.PositionOf(End))).Select(value).Distinct().Take(2).ToArray();
        return values.Length == 1 ? values[0] : mixed;
    }
}
