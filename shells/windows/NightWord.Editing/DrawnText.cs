using System.Globalization;
using System.Text;
using Nightlife.Interop;

namespace NightWord.Editing;

/// <summary>Prepares a run for the text stack. For drawing only: positions in the document always use the run's own text.</summary>
public static class DrawnText
{
    /// <summary>
    /// Cuts a run into pieces to draw at their own x, which comes from the core's advances. A letter with combining marks and
    /// a character the font lacks each get a piece, because their drawn width may differ from the advance and would shift
    /// everything after them. Marks the font lacks are composed with their letter (NFC): Carlito has "é" but not U+0301.
    /// </summary>
    public static IEnumerable<(string Text, long X)> Pieces(DisplayRun run, Func<Rune, bool> fontHas)
    {
        var runes = run.text.EnumerateRunes().ToArray();
        var plain = new StringBuilder();
        long x = run.x, plainX = x;
        for (var i = 0; i < runes.Length;)
        {
            var start = i;
            var startX = x;
            do x += i < run.advances.Length ? run.advances[i] : 0;
            while (++i < runes.Length && IsMark(runes[i]));

            if (i == start + 1 && fontHas(runes[start]))
            {
                if (plain.Length == 0) plainX = startX;
                plain.Append(runes[start]);
                continue;
            }
            if (plain.Length > 0) yield return (plain.ToString(), plainX);
            plain.Clear();
            var cluster = string.Concat(runes[start..i]);
            yield return (runes[(start + 1)..i].All(fontHas) ? cluster : cluster.Normalize(NormalizationForm.FormC), startX);
        }
        if (plain.Length > 0) yield return (plain.ToString(), plainX);
    }

    private static bool IsMark(Rune rune) =>
        Rune.GetUnicodeCategory(rune) is UnicodeCategory.NonSpacingMark or UnicodeCategory.EnclosingMark or UnicodeCategory.SpacingCombiningMark;
}
