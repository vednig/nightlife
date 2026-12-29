using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;
using Nightlife.Interop;
using NightWord.Editing;
using Xunit;

/// <summary>Needs the core's header beside the tests. Skipped, visibly, without it.</summary>
public sealed class HeaderFactAttribute : FactAttribute
{
    public static readonly string Header = Path.Combine(AppContext.BaseDirectory, "nightlife.h");
    public HeaderFactAttribute() { if (!File.Exists(Header)) Skip = "needs nightlife.h, see -p:NightlifeHeader"; }
}

/// <summary>
/// Every public method of Bridge.cs against the real core. Everything but the [CoreV11Fact] tests also runs on a 1.0 core.
/// </summary>
public class RealCoreTests
{
    private static NightlifeContext Context() => new(Math.Min(NightlifeContext.AbiMinor, NightlifeContext.CoreVersion.Minor));
    private const uint Letter = 612_000;
    private static byte[] Bytes(string name) => File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "corpus", name));

    private static void Edit(NightlifeDocument doc, Action<NightlifeTransaction> change)
    {
        using var txn = doc.BeginTransaction();
        change(txn);
        txn.Commit();
    }

    private static string DocumentXml(byte[] docx)
    {
        using var zip = new ZipArchive(new MemoryStream(docx), ZipArchiveMode.Read);
        using var reader = new StreamReader(zip.GetEntry("word/document.xml")!.Open(), Encoding.UTF8);
        return reader.ReadToEnd();
    }

    [Fact] // WIN-02
    public void CommandsParseWithTheirShortcuts()
    {
        using var ctx = Context();
        var commands = ctx.Commands();
        Assert.Equal(14, commands.Count);
        Assert.All(commands, c => Assert.NotNull(Shortcut.Parse(c.shortcut?.@default)));
        Assert.Equal("F12", commands.Single(c => c.id == CommandIds.SaveAs).shortcut!.@default);
        // The shell carries out every command the core lists: nothing is listed that does nothing.
        string[] known = [.. typeof(CommandIds).GetFields().Select(f => (string)f.GetValue(null)!)];
        Assert.Equal(known.Order(), commands.Select(c => c.id).Order());
    }

    [HeaderFact]
    public void StatusTextsAreThoseOfTheHeader()
    {
        var header = File.ReadAllText(HeaderFactAttribute.Header);
        var codes = Regex.Matches(header, @"#define NL_(OK|E_\w+) (\d+)").ToDictionary(m => m.Groups[1].Value, m => int.Parse(m.Groups[2].Value));
        var function = Regex.Match(header, @"nl_status_text\(int32_t status\) \{(.*?)\n\}", RegexOptions.Singleline).Groups[1].Value;
        var texts = Regex.Matches(function, @"case NL_(\w+): return ""(.*?)"";").ToDictionary(m => m.Groups[1].Value, m => m.Groups[2].Value);
        var other = Regex.Match(function, @"default: return ""(.*?)"";").Groups[1].Value;
        Assert.Equal(12, codes.Count);
        Assert.NotEqual("", other);
        foreach (var (name, code) in codes) Assert.Equal((name, texts.GetValueOrDefault(name, other)), (name, NlStatus.Text(code)));
    }

    [Fact]
    public void LayoutParsesAndItsAdvancesAddUp()
    {
        using var ctx = Context();
        using var doc = ctx.OpenDocx(Bytes("02-formatted-runs.docx"));
        var display = doc.Layout(Letter);
        Assert.Equal((612_000, 792_000, 72_000), (display.page.w, display.page.h, display.page.margin));
        Assert.True(display.pages >= 1);
        Assert.Contains(display.lines.SelectMany(l => l.runs), r => r is { b: 1, i: 1, u: 1 });
        foreach (var line in display.lines)
        {
            Assert.True(line.y < line.baseline && line.baseline < line.y + line.h);
            foreach (var run in line.runs)
            {
                Assert.Equal("Carlito", run.font);
                Assert.Equal(run.text.EnumerateRunes().Count(), run.advances.Length);
                Assert.Equal(run.w, run.advances.Sum());
                var text = Encoding.UTF8.GetBytes(doc.ParagraphText((ulong)line.para));
                Assert.Equal(run.text, Encoding.UTF8.GetString(text, run.byte_start, Encoding.UTF8.GetByteCount(run.text)));
            }
        }
    }

    [Fact] // WIN-14
    public void ThePageWidthDecidesTheLineBreaks()
    {
        using var ctx = Context();
        using var doc = ctx.NewDocument();
        Edit(doc, t => t.InsertText(0, 0, Encoding.UTF8.GetBytes(string.Join(' ', Enumerable.Repeat("repeated", 60)))));
        var letter = doc.Layout(Letter);
        Assert.Equal(72_000, letter.lines[0].runs[0].x);
        Assert.NotEqual(letter.lines.Length, doc.Layout(504_000).lines.Length); // the width round 1 passed by mistake
        Assert.Equal(NlStatus.Range, Assert.Throws<BridgeException>(() => doc.Layout(1)).Status);
    }

    [CoreV11Fact]
    public void ThePageComesFromTheDocument()
    {
        using var host = new DocumentHost();
        using var docx = new MemoryStream();
        docx.Write(Bytes("01-plain-text.docx"));
        using (var zip = new ZipArchive(docx, ZipArchiveMode.Update, leaveOpen: true))
        {
            var entry = zip.GetEntry("word/document.xml")!;
            string xml;
            using (var reader = new StreamReader(entry.Open())) xml = reader.ReadToEnd();
            xml = System.Text.RegularExpressions.Regex.Replace(xml, "<w:sectPr.*</w:sectPr>|<w:sectPr[^>]*/>", "");
            xml = xml.Replace("</w:body>", "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1000\" w:right=\"1200\" w:bottom=\"1400\" w:left=\"1600\"/></w:sectPr></w:body>");
            entry.Delete();
            using var writer = new StreamWriter(zip.CreateEntry("word/document.xml").Open());
            writer.Write(xml);
        }
        host.Open(docx.ToArray(), "a4.docx");
        var page = host.Session.Geometry.Display.page;
        Assert.Equal((595_300, 841_900, 80_000), (page.w, page.h, page.margin)); // A4 in milli-points
        Assert.Equal(new DisplayMargins(50_000, 60_000, 70_000, 80_000), page.margins);
        Assert.Equal(50_000, host.Session.Geometry.Display.lines[0].y);
    }

    [Fact]
    public void EveryCorpusDocumentThatOpensCanBeLaidOutReadAndSaved()
    {
        using var ctx = Context();
        var opened = 0;
        foreach (var file in Directory.GetFiles(Path.Combine(AppContext.BaseDirectory, "corpus"), "*.doc*"))
        {
            NightlifeDocument doc;
            try { doc = ctx.OpenDocx(File.ReadAllBytes(file)); }
            catch (BridgeException e) { Assert.True(e.Status is NlStatus.Format or NlStatus.Unsupported, $"{file}: {e.Status}"); Assert.StartsWith("9", Path.GetFileName(file)); continue; }
            using (doc)
            {
                opened++;
                Assert.False(doc.IsDirty);
                Assert.NotNull(doc.Fidelity().unsupported);
                var geometry = new DisplayGeometry(doc.Layout(Letter));
                Assert.Equal(doc.ParagraphCount - 1, geometry.LineEnd(geometry.LineCount - 1).Paragraph);
                using var again = ctx.OpenDocx(doc.SaveDocx());
                for (ulong p = 0; p < doc.ParagraphCount; p++) Assert.Equal(doc.ParagraphText(p), again.ParagraphText(p));
            }
        }
        Assert.True(opened >= 12);
    }

    [Fact]
    public void InsertDeleteUndoRedo()
    {
        using var ctx = Context();
        using var doc = ctx.NewDocument();
        Assert.Equal(1ul, doc.ParagraphCount);
        Assert.Equal("", doc.ParagraphText(0));
        Assert.False(doc.Undo());
        Edit(doc, t => t.InsertText(0, 0, "Grüße\nzwei"u8));
        Assert.Equal(2ul, doc.ParagraphCount);
        Assert.Equal("Grüße", doc.ParagraphText(0));
        Edit(doc, t => t.DeleteText(0, 4, 4)); // "ße" and the paragraph break
        Assert.Equal(1ul, doc.ParagraphCount);
        Assert.Equal("Grüzwei", doc.ParagraphText(0));
        Assert.True(doc.Undo());
        Assert.Equal(2ul, doc.ParagraphCount);
        Assert.True(doc.Redo());
        Assert.Equal(1ul, doc.ParagraphCount);
        Assert.False(doc.Redo());
        Assert.True(doc.Undo());
        Assert.True(doc.Undo());
        Assert.False(doc.Undo());
        Assert.Equal("", doc.ParagraphText(0));
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void FormattingReachesTheLayoutAndTheFile()
    {
        using var ctx = Context();
        using var doc = ctx.NewDocument();
        Edit(doc, t =>
        {
            t.InsertText(0, 0, "one two"u8);
            t.SetFormat(0, 4, 3, TextFormat.Bold | TextFormat.Italic | TextFormat.Underline, TextFormat.Bold | TextFormat.Underline);
        });
        var runs = doc.Layout(Letter).lines[0].runs;
        Assert.Equal(["one ", "two"], runs.Select(r => r.text));
        Assert.Equal((1, 0, 1), (runs[1].b, runs[1].i, runs[1].u));
        using var again = ctx.OpenDocx(doc.SaveDocx());
        Assert.Equal(TextFormat.Bold | TextFormat.Underline, EditorSession.FormatOf(again.Layout(Letter).lines[0].runs[1]));
        Edit(doc, t => t.SetFormat(0, 0, 7, TextFormat.Bold | TextFormat.Underline, TextFormat.None));
        Assert.Single(doc.Layout(Letter).lines[0].runs);
    }

    [Fact]
    public void TransactionsAbortAndRejectBadInput()
    {
        using var ctx = Context();
        using var doc = ctx.NewDocument();
        using (var txn = doc.BeginTransaction())
        {
            txn.InsertText(0, 0, "é"u8);
            Assert.Equal(NlStatus.TxnState, Assert.Throws<BridgeException>(() => doc.BeginTransaction()).Status);
            Assert.Equal(NlStatus.Range, Assert.Throws<BridgeException>(() => txn.InsertText(0, 1, "x"u8)).Status);
            Assert.Equal(NlStatus.Utf8, Assert.Throws<BridgeException>(() => txn.InsertText(0, 0, [0xff])).Status);
            Assert.Equal(NlStatus.InvalidArg, Assert.Throws<BridgeException>(() => txn.InsertText(0, 0, "\a"u8)).Status);
        }
        Assert.Equal("", doc.ParagraphText(0));
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void TableSurvivesAnEditAndSave()
    {
        using var ctx = Context();
        using var doc = ctx.OpenDocx(Bytes("03-table.docx"));
        Edit(doc, t => t.InsertText(0, 0, "Edited "u8));
        Assert.Contains("<w:tbl", DocumentXml(doc.SaveDocx()));
        Assert.Contains(doc.Fidelity().unsupported!, u => u.construct == "w:tbl");
    }

    [Fact] // SEC-10
    public void MacroDocumentReportsMacros()
    {
        using var ctx = Context();
        using var macros = ctx.OpenDocx(Bytes("10-macros.docm"));
        Assert.True(macros.Fidelity().HasMacros);
        using var plain = ctx.OpenDocx(Bytes("01-plain-text.docx"));
        Assert.False(plain.Fidelity().HasMacros);
    }

    [Theory]
    [InlineData("90-corrupt.docx", NlStatus.Format)]
    [InlineData("92-encrypted.docx", NlStatus.Unsupported)]
    [InlineData("93-legacy.doc", NlStatus.Unsupported)]
    public void UnreadableFilesGiveAStatusAndAMessage(string name, int status)
    {
        using var ctx = Context();
        var e = Assert.Throws<BridgeException>(() => ctx.OpenDocx(Bytes(name)));
        Assert.Equal(status, e.Status);
        Assert.False(e.ContextLost);
        Assert.DoesNotContain("reported error", e.Message); // the core's own message, not the fallback
    }

    // ---- Contract 1.1 ----

    [CoreV11Fact]
    public void SavingLeavesTheDocumentDirtyUntilMarkSaved()
    {
        using var ctx = Context();
        using var doc = ctx.NewDocument();
        Edit(doc, t => t.InsertText(0, 0, "x"u8));
        doc.SaveDocx();
        Assert.True(doc.IsDirty);
        doc.MarkSaved();
        Assert.False(doc.IsDirty);
    }

    [CoreV11Fact]
    public void BoundariesFollowUserCharactersAndWords()
    {
        using var ctx = Context();
        using var doc = ctx.NewDocument();
        const string family = "👩‍👩‍👧";
        Edit(doc, t => t.InsertText(0, 0, Encoding.UTF8.GetBytes(family + " two")));
        var length = (ulong)Encoding.UTF8.GetByteCount(family);
        Assert.Equal(length, doc.Boundary(0, 0, BoundaryKind.Grapheme, BoundaryDirection.Next));
        Assert.Equal(0ul, doc.Boundary(0, length, BoundaryKind.Grapheme, BoundaryDirection.Previous));
        Assert.Equal(length + 1, doc.Boundary(0, length + 4, BoundaryKind.Word, BoundaryDirection.Previous));
        Assert.Equal(length + 4, doc.Boundary(0, length + 4, BoundaryKind.Word, BoundaryDirection.Next));
    }

    [CoreV11Fact]
    public void ATableHasAPlaceholder()
    {
        using var ctx = Context();
        using var doc = ctx.OpenDocx(Bytes("03-table.docx"));
        var block = Assert.Single(doc.Layout(Letter).blocks!);
        Assert.Equal("table", block.kind);
        Assert.NotEmpty(block.label!);
        Assert.True(block.h > 0);
    }
}
