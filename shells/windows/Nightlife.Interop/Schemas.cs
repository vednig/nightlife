using System.Text.Json.Serialization;

namespace Nightlife.Interop;

// The JSON the core returns (docs/BRIDGE.md). Names are the wire names. Coordinates are milli-points.

public sealed record CommandRegistry(int v, CommandInfo[]? commands);
public sealed record CommandInfo(string id, string label, CommandShortcut? shortcut, string? owner);
public sealed record CommandShortcut(string? @default, string? apple);

public sealed record FidelityReport(string? format, string? level, string[]? preserved_parts, UnsupportedConstruct[]? unsupported, bool content_loss)
{
    /// <summary>The package carries a VBA project, so it is only valid under a macro-enabled extension.</summary>
    [JsonIgnore]
    public bool HasMacros => (unsupported ?? []).Any(u => u.construct?.Contains("vbaProject", StringComparison.OrdinalIgnoreCase) == true);
}

public sealed record UnsupportedConstruct(string? construct, int count, string? handling, string? location);

/// <summary><c>total_h</c> (height of the whole document) only comes with nl_doc_layout_range.</summary>
public sealed record DisplayList(int v, DisplayPage page, int pages, DisplayLine[] lines, DisplayBlock[]? blocks, long? total_h = null);

/// <summary>The document's own page. <c>margin</c> is the left one; <c>margins</c> has all four since v1.1.</summary>
public sealed record DisplayPage(int w, int h, int margin, DisplayMargins? margins = null);
public sealed record DisplayMargins(int top, int right, int bottom, int left);

/// <summary>Pages are stacked without a gap: page n starts at y = n * page.h.</summary>
public sealed record DisplayLine(int para, long y, long baseline, int h, DisplayRun[] runs, bool soft_break_after);

/// <summary><c>advances</c> holds one width per character (Unicode scalar) of <c>text</c>.</summary>
public sealed record DisplayRun(int x, int w, string text, int byte_start, string font, int size, int b, int i, int u, int[] advances);

/// <summary>
/// Something the core does not lay out yet. The shell draws a labelled box (v1.1). Placed by <c>y</c>: <c>para_after</c> is
/// 0 both before and after the first paragraph.
/// </summary>
public sealed record DisplayBlock(string? kind, int para_after, long y, int h, string? label);

[JsonSerializable(typeof(CommandRegistry))]
[JsonSerializable(typeof(FidelityReport))]
[JsonSerializable(typeof(DisplayList))]
internal sealed partial class JsonContext : JsonSerializerContext;
