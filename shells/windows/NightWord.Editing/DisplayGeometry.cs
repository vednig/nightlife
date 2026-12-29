using System.Text;
using Nightlife.Interop;

namespace NightWord.Editing;

/// <summary>A rectangle in display-list coordinates (milli-points, pages stacked without gaps).</summary>
public readonly record struct LayoutRect(long X, long Y, long Width, long Height);

/// <summary>
/// Maps between document positions and the core's display list. It only reads what the core laid out: every x comes from
/// a run's <c>advances</c>, nothing is measured here.
/// </summary>
/// <param name="part">The y range that was asked for when the list holds only part of the document.</param>
public sealed class DisplayGeometry(DisplayList display, (long From, long To)? part = null)
{
    /// <summary>How far a selection that runs past a paragraph's end is drawn beyond its last character.</summary>
    private const int ParagraphMarkWidth = 3_000;

    private readonly (ulong Offset, long X)[]?[] _stops = new (ulong, long)[]?[display.lines.Length];

    public DisplayList Display { get; } = display;

    private bool StartsDocument { get; } = part is null or (0, _);
    private bool EndsDocument { get; } = part is null || part.Value.To >= display.total_h;

    public bool Covers(long from, long to) => part is null || (from >= part.Value.From && (to <= part.Value.To || EndsDocument));

    /// <summary>
    /// True when every line of the range is here. At the edges of a part a position could also belong to the line that is
    /// missing, so it only counts inside.
    /// </summary>
    public bool Contains(TextRange range) =>
        LineCount > 0
        && (StartsDocument || LineStart(0) < range.Start)
        && (EndsDocument || range.End < LineEnd(LineCount - 1));

    /// <summary>True when <see cref="LineAtY"/> gives the same line as it would for the whole document.</summary>
    public bool ContainsY(long y) =>
        LineCount > 0
        && (StartsDocument || Display.lines[0].y <= y)
        && (EndsDocument || y < Display.lines[^1].y + Display.lines[^1].h);

    /// <summary>The line some lines above or below another, stopping at the document's edges; null if it is not here.</summary>
    public int? LineBeside(int line, int distance)
    {
        var target = line + distance;
        if (target < 0) return StartsDocument ? 0 : null;
        if (target >= LineCount) return EndsDocument ? LineCount - 1 : null;
        return target;
    }

    /// <summary>The caret stops of a line in order: its start, then after each character.</summary>
    private (ulong Offset, long X)[] Stops(int line)
    {
        if (_stops[line] is { } cached) return cached;
        var stops = new List<(ulong Offset, long X)>();
        foreach (var run in Display.lines[line].runs)
        {
            var offset = (ulong)run.byte_start;
            long x = run.x;
            if (stops.Count == 0 || stops[^1].Offset != offset) stops.Add((offset, x));
            var i = 0;
            foreach (var rune in run.text.EnumerateRunes())
            {
                offset += (ulong)rune.Utf8SequenceLength;
                if (i < run.advances.Length) x += run.advances[i++];
                stops.Add((offset, x));
            }
        }
        if (stops.Count == 0) stops.Add((0, Display.page.margin));
        return _stops[line] = [.. stops];
    }

    public int LineCount => Display.lines.Length;
    public TextPosition LineStart(int line) => new((ulong)Display.lines[line].para, Stops(line)[0].Offset);
    public TextPosition LineEnd(int line) => new((ulong)Display.lines[line].para, Stops(line)[^1].Offset);

    /// <summary>
    /// The line that shows <paramref name="position"/>. Where a line wraps, one position is both the end of a line and the
    /// start of the next; <paramref name="upstream"/> picks the earlier one.
    /// </summary>
    public int LineOf(TextPosition position, bool upstream = false)
    {
        // Lines are sorted by position: find the last one that starts at or before it.
        int low = 0, high = LineCount - 1, found = 0;
        while (low <= high)
        {
            var middle = (low + high) / 2;
            if (LineStart(middle) <= position) { found = middle; low = middle + 1; }
            else high = middle - 1;
        }
        return upstream && found > 0 && LineEnd(found - 1) == position ? found - 1 : found;
    }

    public LayoutRect CaretAt(TextPosition position, bool upstream = false)
    {
        var index = LineOf(position, upstream);
        var line = Display.lines[index];
        return new(XOf(index, position.Offset), line.y, 0, line.h);
    }

    /// <summary>The caret stop at or before <paramref name="offset"/>.</summary>
    private long XOf(int line, ulong offset)
    {
        var stops = Stops(line);
        var x = stops[0].X;
        foreach (var stop in stops)
        {
            if (stop.Offset > offset) break;
            x = stop.X;
        }
        return x;
    }

    public int LineAtY(long y)
    {
        int low = 0, high = LineCount - 1;
        while (low < high)
        {
            var middle = (low + high) / 2;
            if (Display.lines[middle].y + Display.lines[middle].h > y) high = middle;
            else low = middle + 1;
        }
        // Between two lines (a page break, a placeholder) the closer one wins.
        if (low > 0 && y < Display.lines[low].y && y - (Display.lines[low - 1].y + Display.lines[low - 1].h) < Display.lines[low].y - y) low--;
        return low;
    }

    /// <summary>The stop closest to <paramref name="x"/> on a line, and whether it is the line's end (for wrapped lines).</summary>
    public (TextPosition Position, bool Upstream) AtX(int line, long x)
    {
        var stops = Stops(line);
        var best = 0;
        for (var i = 1; i < stops.Length; i++)
            if (Math.Abs(stops[i].X - x) < Math.Abs(stops[best].X - x)) best = i;
        return (new((ulong)Display.lines[line].para, stops[best].Offset), best > 0 && best == stops.Length - 1);
    }

    public (TextPosition Position, bool Upstream) HitTest(long x, long y) => AtX(LineAtY(y), x);

    /// <summary>One rectangle per line the range touches, of the lines that are here.</summary>
    public IEnumerable<LayoutRect> Rectangles(TextRange range)
    {
        if (range.IsEmpty) yield break;
        for (var i = LineOf(range.Start); i < LineCount && LineStart(i) < range.End; i++)
        {
            var line = Display.lines[i];
            var end = LineEnd(i);
            if (range.Start > end) continue; // the range begins below this part
            var from = LineStart(i) < range.Start ? XOf(i, range.Start.Offset) : Stops(i)[0].X;
            var to = range.End < end ? XOf(i, range.End.Offset) : Stops(i)[^1].X;
            if (range.End.Paragraph > (ulong)line.para && (i + 1 == LineCount ? EndsDocument : Display.lines[i + 1].para != line.para)) to += ParagraphMarkWidth;
            if (to > from) yield return new(from, line.y, to - from, line.h);
        }
    }

    /// <summary>Runs that share at least one character with the range, or the run typing at an empty range continues.</summary>
    public IEnumerable<DisplayRun> Runs(TextRange range)
    {
        if (range.IsEmpty)
        {
            var line = Display.lines[LineOf(range.Start, upstream: true)];
            yield return line.runs.LastOrDefault(r => (ulong)r.byte_start < range.Start.Offset) ?? line.runs[0];
            yield break;
        }
        for (var i = LineOf(range.Start); i < LineCount && LineStart(i) < range.End; i++)
            foreach (var run in Display.lines[i].runs)
            {
                var start = new TextPosition((ulong)Display.lines[i].para, (ulong)run.byte_start);
                var end = start with { Offset = start.Offset + (ulong)Encoding.UTF8.GetByteCount(run.text) };
                if (start < end && start < range.End && end > range.Start) yield return run;
            }
    }

    public int PageOf(long y) => (int)Math.Clamp(y / Display.page.h, 0, Math.Max(Display.pages, 1) - 1);
}
