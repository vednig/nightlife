using Nightlife.Interop;

namespace NightWord.Editing;

public readonly record struct ViewRect(double X, double Y, double Width, double Height);

/// <summary>
/// Places the display list's pages on the canvas: milli-points to device-independent pixels, with a gap around each sheet.
/// The page's own margins are already in the core's coordinates and are not added again.
/// </summary>
public sealed class PageView(DisplayList display, double zoom)
{
    public const double Gap = 24;
    public double Scale { get; } = 96.0 / 72_000 * zoom;

    private int Pages => Math.Max(display.pages, 1);
    private double SheetWidth => display.page.w * Scale;
    private double SheetHeight => display.page.h * Scale;

    public double Width => SheetWidth + 2 * Gap;
    public double Height => Pages * (SheetHeight + Gap) + Gap;

    public IEnumerable<ViewRect> Sheets()
    {
        for (var i = 0; i < Pages; i++) yield return new(Gap, Gap + i * (SheetHeight + Gap), SheetWidth, SheetHeight);
    }

    public double X(double x) => Gap + x * Scale;

    public double Y(long y)
    {
        var page = Math.Clamp(y / display.page.h, 0, Pages - 1);
        return Gap + y * Scale + page * Gap;
    }

    public ViewRect Rect(LayoutRect r) => new(X(r.X), Y(r.Y), r.Width * Scale, r.Height * Scale);

    /// <summary>
    /// The boxes for what the core keeps but cannot show or edit, a whole paragraph for example: as wide as the text, with
    /// the core's own label.
    /// </summary>
    public IEnumerable<(ViewRect Box, string Label)> Placeholders()
    {
        var page = display.page;
        var width = page.w - page.margin - (page.margins?.right ?? page.margin);
        return (display.blocks ?? []).Select(b => (Rect(new(page.margin, b.y, width, b.h)), b.label ?? "Content — not editable in this version"));
    }

    public (long X, long Y) ToLayout(double x, double y)
    {
        var page = Math.Clamp((int)((y - Gap / 2) / (SheetHeight + Gap)), 0, Pages - 1);
        var inPage = Math.Clamp(y - Gap - page * (SheetHeight + Gap), 0, SheetHeight - 1);
        return ((long)((x - Gap) / Scale), (long)(inPage / Scale) + (long)page * display.page.h);
    }
}
