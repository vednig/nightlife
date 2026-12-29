namespace NightWord.Editing;

/// <summary>A place in the document: paragraph index and UTF-8 byte offset, as the bridge counts them.</summary>
public readonly record struct TextPosition(ulong Paragraph, ulong Offset) : IComparable<TextPosition>
{
    public int CompareTo(TextPosition other) =>
        Paragraph != other.Paragraph ? Paragraph.CompareTo(other.Paragraph) : Offset.CompareTo(other.Offset);

    public static bool operator <(TextPosition a, TextPosition b) => a.CompareTo(b) < 0;
    public static bool operator >(TextPosition a, TextPosition b) => a.CompareTo(b) > 0;
    public static bool operator <=(TextPosition a, TextPosition b) => a.CompareTo(b) <= 0;
    public static bool operator >=(TextPosition a, TextPosition b) => a.CompareTo(b) >= 0;
}

public readonly record struct TextRange(TextPosition Start, TextPosition End)
{
    public bool IsEmpty => Start == End;

    public static TextRange Between(TextPosition a, TextPosition b) => a <= b ? new(a, b) : new(b, a);
}
