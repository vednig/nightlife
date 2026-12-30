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
/// Every public method of Bridge.cs against the real core. Everything but the [Fact] tests also runs on a 1.0 core.
/// </summary>
public class RealCoreTests
{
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
        using var ctx = new NightlifeContext();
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

    /// <summary>LibraryImport generates blittable stubs of the same shape, so it is enough to compare the declarations.</summary>
    [HeaderFact]
    public void DeclarationsAndConstantsAreThoseOfTheHeader()
    {
        var header = File.ReadAllText(HeaderFactAttribute.Header);
        static string Parameter(string c) => Regex.Replace(c.Trim(), @"\s*\w+$", "") switch
        {
            "uint32_t" => "UInt32", "uint64_t" => "UInt64", "size_t" => "UIntPtr",
            "uint32_t *" => "UInt32&", "uint64_t *" => "UInt64&", "uint8_t *" or "const uint8_t *" => "Byte*",
            var other => $"unknown type {other}",
        };
        var expected = Regex.Matches(header, @"^(?:extern )?(\w+) (nl_\w+|blood_\w+)\((.*?)\);", RegexOptions.Multiline).ToDictionary(m => m.Groups[2].Value, m =>
            $"{m.Groups[1].Value switch { "void" => "Void", "uint32_t" => "UInt32", _ => "Int32" }}({(m.Groups[3].Value == "void" ? "" : string.Join(", ", m.Groups[3].Value.Split(',').Select(Parameter)))})");
        Assert.Equal(31, expected.Count);

        var native = typeof(NightlifeContext).Assembly.GetType("Nightlife.Interop.Native")!;
        var actual = native.GetMethods(System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic)
            .Select(m => (Method: m, Name: (System.Reflection.CustomAttributeExtensions.GetCustomAttribute<System.Runtime.InteropServices.LibraryImportAttribute>(m))?.EntryPoint))
            .Where(m => m.Name is not null)
            .ToDictionary(m => m.Name!, m => $"{m.Method.ReturnType.Name}({string.Join(", ", m.Method.GetParameters().Select(p => p.ParameterType.Name))})");
        Assert.Equal(expected.OrderBy(e => e.Key), actual.OrderBy(e => e.Key));

        // The app, the header and the library under test are of one version.
        Assert.Equal((NightlifeContext.AbiMajor, NightlifeContext.AbiMinor), NightlifeContext.CoreVersion);
        var constants = Regex.Matches(header, @"#define (NL_(?:ABI|FORMAT|BOUNDARY|DIR)_\w+) (\d+)u?\b").ToDictionary(m => m.Groups[1].Value, m => uint.Parse(m.Groups[2].Value));
        Assert.Equal(new Dictionary<string, uint>
        {
            ["NL_ABI_MAJOR"] = NightlifeContext.AbiMajor, ["NL_ABI_MINOR"] = NightlifeContext.AbiMinor,
            ["NL_FORMAT_BOLD"] = (uint)TextFormat.Bold, ["NL_FORMAT_ITALIC"] = (uint)TextFormat.Italic, ["NL_FORMAT_UNDERLINE"] = (uint)TextFormat.Underline,
            ["NL_BOUNDARY_GRAPHEME"] = (uint)BoundaryKind.Grapheme, ["NL_BOUNDARY_WORD"] = (uint)BoundaryKind.Word,
            ["NL_BOUNDARY_WORD_START"] = (uint)BoundaryKind.WordStart, ["NL_BOUNDARY_WORD_END"] = (uint)BoundaryKind.WordEnd,
            ["NL_DIR_PREV"] = (uint)BoundaryDirection.Previous, ["NL_DIR_NEXT"] = (uint)BoundaryDirection.Next,
        }.OrderBy(c => c.Key), constants.OrderBy(c => c.Key));
    }

    [Fact]
    public void LayoutParsesAndItsAdvancesAddUp()
    {
        using var ctx = new NightlifeContext();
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
        using var ctx = new NightlifeContext();
        using var doc = ctx.NewDocument();
        Edit(doc, t => t.InsertText(0, 0, Encoding.UTF8.GetBytes(string.Join(' ', Enumerable.Repeat("repeated", 60)))));
        var letter = doc.Layout(Letter);
        Assert.Equal(72_000, letter.lines[0].runs[0].x);
        Assert.NotEqual(letter.lines.Length, doc.Layout(504_000).lines.Length); // the width round 1 passed by mistake
        Assert.Equal(NlStatus.Range, Assert.Throws<BridgeException>(() => doc.Layout(1)).Status);
    }

    [Fact]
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
        var page = EditorTests.Whole(host.Session).Display.page;
        Assert.Equal((595_300, 841_900, 80_000), (page.w, page.h, page.margin)); // A4 in milli-points
        Assert.Equal(new DisplayMargins(50_000, 60_000, 70_000, 80_000), page.margins);
        Assert.Equal(50_000, EditorTests.Whole(host.Session).Display.lines[0].y);
    }

    [Fact]
    public void EveryCorpusDocumentThatOpensCanBeLaidOutReadAndSaved()
    {
        using var ctx = new NightlifeContext();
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
        using var ctx = new NightlifeContext();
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
        using var ctx = new NightlifeContext();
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
        using var ctx = new NightlifeContext();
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
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx(Bytes("03-table.docx"));
        Edit(doc, t => t.InsertText(0, 0, "Edited "u8));
        Assert.Contains("<w:tbl", DocumentXml(doc.SaveDocx()));
        Assert.Contains(doc.Fidelity().unsupported!, u => u.construct == "w:tbl");
    }

    [Fact] // SEC-10
    public void MacroDocumentReportsMacros()
    {
        using var ctx = new NightlifeContext();
        using var macros = ctx.OpenDocx(Bytes("10-macros.docm"));
        Assert.True(macros.Fidelity().HasMacros);
        using var plain = ctx.OpenDocx(Bytes("01-plain-text.docx"));
        Assert.False(plain.Fidelity().HasMacros);
    }

    [Theory]
    [InlineData("90-corrupt.docx", NlStatus.Format)]
    [InlineData("92-encrypted.docx", NlStatus.Unsupported)]
    [InlineData("93-legacy.doc", NlStatus.Unsupported)]
    [InlineData("95-ascii-bytes.docx", NlStatus.Format)]
    public void UnreadableFilesGiveAStatusAndAMessage(string name, int status)
    {
        using var ctx = new NightlifeContext();
        var e = Assert.Throws<BridgeException>(() => ctx.OpenDocx(Bytes(name)));
        Assert.Equal(status, e.Status);
        Assert.False(e.ContextLost);
        Assert.Equal(e.Detail, e.Message); // the core's own message, not the fallback
        if (status == NlStatus.Format) Assert.Equal("This file is damaged or is not a DOCX document, so it cannot be opened.", e.Message);
    }

    // ---- Saving, boundaries ----

    [Fact]
    public void SavingLeavesTheDocumentDirtyUntilMarkSaved()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.NewDocument();
        Edit(doc, t => t.InsertText(0, 0, "x"u8));
        doc.SaveDocx();
        Assert.True(doc.IsDirty);
        doc.MarkSaved();
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void BoundariesFollowUserCharactersAndWords()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.NewDocument();
        const string family = "👩‍👩‍👧";
        Edit(doc, t => t.InsertText(0, 0, Encoding.UTF8.GetBytes(family + " two")));
        var length = (ulong)Encoding.UTF8.GetByteCount(family);
        Assert.Equal(length, doc.Boundary(0, 0, BoundaryKind.Grapheme, BoundaryDirection.Next));
        Assert.Equal(0ul, doc.Boundary(0, length, BoundaryKind.Grapheme, BoundaryDirection.Previous));
        Assert.Equal(length + 1, doc.Boundary(0, length + 4, BoundaryKind.Word, BoundaryDirection.Previous));
        Assert.Equal(length + 4, doc.Boundary(0, length + 4, BoundaryKind.Word, BoundaryDirection.Next));
    }

    // ---- Limits and refusals ----

    /// <summary>01-plain-text.docx with other paragraphs.</summary>
    private static byte[] Docx(IEnumerable<string> paragraphs)
    {
        using var docx = new MemoryStream();
        docx.Write(Bytes("01-plain-text.docx"));
        using (var zip = new ZipArchive(docx, ZipArchiveMode.Update, leaveOpen: true))
        {
            var entry = zip.GetEntry("word/document.xml")!;
            entry.Delete();
            using var writer = new StreamWriter(zip.CreateEntry("word/document.xml", CompressionLevel.Fastest).Open());
            writer.Write("<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:body>");
            foreach (var p in paragraphs) writer.Write($"<w:p><w:r><w:t>{p}</w:t></w:r></w:p>");
            writer.Write("</w:body></w:document>");
        }
        return docx.ToArray();
    }

    [Fact]
    public void AParagraphOverTheLimitCanBeSplitAndDeletedFromButNotTypedIn()
    {
        using var host = new DocumentHost();
        host.Open(Docx(["short", string.Join(' ', Enumerable.Repeat("long", 680_000)), "end"]), "long.docx");
        EditorTests.RefusedEditsChangeNothing(host);
    }

    private const string Unsaveable = "This change can't be saved correctly, so it was not made. Nothing was changed.";

    /// <summary>
    /// refused-commit.docx is made so that joining its first two paragraphs can never be saved (docs/BRIDGE.md). Every other
    /// edit of it works.
    /// </summary>
    [Fact]
    public void ARefusedCommitIsNotAborted()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx(Bytes("refused-commit.docx"));
        string[] Texts() => [.. Enumerable.Range(0, (int)doc.ParagraphCount).Select(i => doc.ParagraphText((ulong)i))];
        string LastError()
        {
            Assert.Equal(0, Native.CtxLastError(ctx.Handle, out var buffer));
            return ctx.ReadString(buffer);
        }
        var before = Texts();
        Assert.Equal((3, 31), (before.Length, Encoding.UTF8.GetByteCount(before[0])));

        ulong handle;
        using (var txn = doc.BeginTransaction())
        {
            handle = txn.Handle;
            txn.DeleteText(0, 31, 1);
            Assert.Equal(2ul, doc.ParagraphCount);
            var e = Assert.Throws<BridgeException>(txn.Commit);
            Assert.Equal((NlStatus.Unsupported, Unsaveable, false), (e.Status, e.Message, e.ContextLost));
        }
        // An abort would have failed with NL_E_TXN_STATE and left its own message; the next line shows that.
        Assert.Equal(Unsaveable, LastError());
        Assert.Equal(NlStatus.TxnState, Native.TxnAbort(ctx.Handle, handle));
        Assert.NotEqual(Unsaveable, LastError());

        Assert.Equal(before, Texts());
        Assert.False(doc.IsDirty);
        Assert.False(doc.Undo());
        Edit(doc, t => t.InsertText(0, 0, "x"u8)); // no transaction is left open
        Assert.Equal("x" + before[0], doc.ParagraphText(0));
    }

    /// <summary>The same as the user meets it: Backspace at the start of the second paragraph, and other ways to join.</summary>
    [Fact]
    public void JoiningParagraphsThatCannotBeSavedKeepsEverything()
    {
        using var host = new DocumentHost();
        host.Open(Bytes("refused-commit.docx"), "refused-commit.docx");
        var s = host.Session;
        var third = s.Document.ParagraphText(2);
        s.MoveTo(new(2, 0));
        s.Insert("x");
        s.Undo();

        EditorTests.Refused(s, new(1, 0), new(1, 0), Unsaveable, () => s.Erase(BoundaryDirection.Previous));
        EditorTests.Refused(s, new(0, 31), new(0, 31), Unsaveable, () => s.Erase(BoundaryDirection.Next));
        EditorTests.Refused(s, new(1, 2), new(0, 30), Unsaveable, () => s.Erase(BoundaryDirection.Previous));
        EditorTests.Refused(s, new(0, 30), new(1, 2), Unsaveable, () => s.Insert("typed over"));

        // The step to redo is still there, and the document can be edited and saved.
        Assert.False(host.HasUnsavedChanges);
        Assert.True(s.Redo());
        Assert.Equal("x" + third, s.Document.ParagraphText(2));
        s.MoveTo(new(1, 0));
        s.ToggleFormat(TextFormat.Bold);
        s.Insert("new ");
        using var ctx = new NightlifeContext();
        using var again = ctx.OpenDocx(s.Document.SaveDocx());
        Assert.StartsWith("new ", again.ParagraphText(1));
    }

    // ---- Read-only content controls and paragraphs ----

    private const string Locked = "This part of the document is locked or linked to other data, so it can't be changed here. Nothing was changed.";

    [Fact]
    public void ARefusedEditInALockedControlLeavesTheTransactionOpen()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx(Bytes("22-content-controls.docx"));
        void Refused(Action edit)
        {
            var e = Assert.Throws<BridgeException>(edit);
            Assert.Equal((NlStatus.Unsupported, Locked, false), (e.Status, e.Message, e.ContextLost));
        }
        using (var txn = doc.BeginTransaction())
        {
            txn.InsertText(0, 0, "My "u8);
            Refused(() => txn.InsertText(0, 14, "x"u8));
            Refused(() => txn.DeleteText(0, 3, 10)); // only its end is in the control
            Refused(() => txn.SetFormat(0, 11, 9, TextFormat.Bold, TextFormat.Bold));
            Assert.Equal("My Report: Old Title.", doc.ParagraphText(0)); // what it held before
            txn.InsertText(0, 21, " End"u8);
            txn.Commit();
        }
        Assert.Equal("My Report: Old Title. End", doc.ParagraphText(0));
        using (var txn = doc.BeginTransaction())
        {
            txn.InsertText(0, 0, "x"u8);
            Refused(() => txn.InsertText(2, 3, "x"u8));
        }
        Assert.Equal("My Report: Old Title. End", doc.ParagraphText(0)); // open until disposed, so all of it is undone
        Assert.True(doc.Undo());
        Assert.False(doc.Undo());
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void LockedTextStaysAndTheUserIsTold()
    {
        using var host = new DocumentHost();
        host.Open(Bytes("22-content-controls.docx"), "22-content-controls.docx");
        Assert.Contains("locked or linked", FidelityText.Banner(host.Fidelity));
        var s = host.Session;
        s.MoveTo(new(4, 0));
        s.Insert("x");
        s.Undo();

        // "Report: [Old Title]." "Customer [Example Ltd] pays." "[Approved wording] and free text"
        void Refused(TextPosition anchor, TextPosition caret, Action edit) => EditorTests.Refused(s, anchor, caret, Locked, edit);
        Refused(new(0, 12), new(0, 12), () => s.Insert("x"));
        Refused(new(0, 12), new(0, 12), () => s.Insert("\n"));
        Refused(new(0, 17), new(0, 17), () => s.Erase(BoundaryDirection.Previous));
        Refused(new(0, 8), new(0, 8), () => s.Erase(BoundaryDirection.Next));
        Refused(new(0, 12), new(0, 4), () => s.Insert("typed over"));
        Refused(new(1, 9), new(1, 20), () => s.Erase(BoundaryDirection.Previous));
        Refused(new(2, 4), new(2, 25), () => s.ToggleFormat(TextFormat.Bold));
        // The first paragraphs would take the format; the locked text in them refuses it for all.
        Refused(new(3, 2), new(0, 2), () => s.ToggleFormat(TextFormat.Underline));
        s.MoveTo(new(0, 12));
        s.ToggleFormat(TextFormat.Italic);
        EditorTests.RefusedHere(s, Locked, () => s.Insert("x"));
        Assert.True(s.HasFormat(TextFormat.Italic)); // still pending

        // The redo step survived. Beside the controls, in a prompt and in a control that is only fixed in place, editing works.
        Assert.True(s.Redo());
        Assert.StartsWith("xThe control", s.Document.ParagraphText(4));
        void Type(ulong paragraph, ulong at, string text) { s.MoveTo(new(paragraph, at)); s.Insert(text); }
        Type(0, 17, "<");
        Type(0, 8, ">");
        s.Select(new(3, 6), new(3, 32));
        s.Insert("Ada");
        s.MoveTo(new(2, 0));
        s.Erase(BoundaryDirection.Previous);
        string[] expected = ["Report: >Old Title<.", "Customer Example Ltd pays.Approved wording and free text", "Name: Ada", "xThe control stays, its text is free"];
        using var ctx = new NightlifeContext();
        var docx = s.Document.SaveDocx();
        using var again = ctx.OpenDocx(docx);
        foreach (var doc in new[] { s.Document, again })
            Assert.Equal(expected, Enumerable.Range(0, (int)doc.ParagraphCount).Select(i => doc.ParagraphText((ulong)i)));
        Assert.Equal(2, Regex.Matches(DocumentXml(docx), "<w:dataBinding ").Count);
        Assert.Equal(3, again.Fidelity().unsupported!.Single(u => u.construct == "w:sdt-read-only").count);
    }

    /// <summary>FF-018. Joining paragraph 1 or 2 with the next one gives up a record of a tracked format.</summary>
    [Theory]
    [InlineData(2, "w:pPrChange", "Tracked change of a paragraph's format")]
    [InlineData(3, "w:rPrChange", "Tracked change of a text's format")]
    public void EditThatCostsContentWarnsBeforeSaving(ulong joined, string construct, string named) => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = new DocumentHost();
        var path = folder.File("tracked.docx");
        var original = Bytes("25-tracked-ends.docx");
        File.WriteAllBytes(path, original);
        host.Open(original, path);
        var asked = new List<string>();
        Func<string, Task<bool>> Answer(bool yes) => async text =>
        {
            Assert.Equal(original, File.ReadAllBytes(path)); // the question comes first
            asked.Add(text);
            await Task.Yield();
            return yes;
        };

        // Without an edit, or after one that costs nothing, there is no question.
        Assert.True(await host.ConfirmLossAsync(Answer(false)));
        host.Session.MoveTo(new(0, 0));
        host.Session.Insert("x");
        Assert.True(await host.ConfirmLossAsync(Answer(false)));
        Assert.True(host.Session.Undo());
        Assert.Empty(asked);
        Assert.DoesNotContain("saved file will not have it", FidelityText.Banner(host.RefreshFidelity()));

        host.Session.MoveTo(new(joined, 0));
        host.Session.Erase(BoundaryDirection.Previous);
        Assert.False(await host.ConfirmLossAsync(Answer(false)));
        Assert.Contains($"{named} ({construct}) × 1", Assert.Single(asked));
        Assert.Contains("saved file will not have it", FidelityText.Banner(host.Fidelity));
        Assert.Contains($"{construct} × 1: removed by your changes", FidelityText.Details(host.Fidelity));

        // A caller that does not ask, or goes on after a no, cannot write the file.
        await Assert.ThrowsAsync<InvalidOperationException>(() => host.SaveAsync(path));
        Assert.Equal(original, File.ReadAllBytes(path));
        Assert.True(host.HasUnsavedChanges);

        // Undo brings the record back, and with it the question goes away. Redo is a loss again.
        Assert.True(host.Session.Undo());
        Assert.True(await host.ConfirmLossAsync(Answer(false)));
        Assert.True(host.Session.Redo());
        Assert.True(await host.ConfirmLossAsync(Answer(true)));
        Assert.Equal(2, asked.Count);
        await host.SaveAsync(path);
        Assert.False(host.HasUnsavedChanges);
        Assert.Contains($"<{construct} ", DocumentXml(original));
        Assert.Equal(Regex.Count(DocumentXml(original), $"<{construct} ") - 1, Regex.Count(DocumentXml(File.ReadAllBytes(path)), $"<{construct} "));
    });

    [Fact]
    public void ALossIsAskedAboutOnceAndNotForgottenByARecovery() => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = new DocumentHost();
        var path = folder.File("tracked.docx");
        host.Open(Bytes("25-tracked-ends.docx"), path);
        var asked = new List<string>();
        Task<bool> Yes(string text) { asked.Add(text); return Task.FromResult(true); }
        void Join(ulong paragraph)
        {
            host.Session.MoveTo(new(paragraph, 0));
            host.Session.Erase(BoundaryDirection.Previous);
        }

        Join(3);
        Assert.True(await host.ConfirmLossAsync(Yes));
        await host.SaveAsync(path);
        host.Session.Insert("x");
        Assert.True(await host.ConfirmLossAsync(Yes));
        await host.SaveAsync(path);
        Assert.Single(asked);

        // Another loss is another question, which names both.
        Join(2);
        Assert.True(await host.ConfirmLossAsync(Yes));
        Assert.Equal(2, asked.Count);
        Assert.Contains("w:pPrChange", asked[1]);
        Assert.Contains("w:rPrChange", asked[1]);

        // The core sees a recovered document as opened that way. The file still has what is lost.
        host.Open(Bytes("25-tracked-ends.docx"), path);
        Assert.False(host.Fidelity.content_loss);
        Join(2);
        host.CaptureRecoveryPoint();
        Assert.Equal(Recovery.Restored, host.Recover());
        Assert.False(host.Session.Document.Fidelity().content_loss);
        Assert.True(host.Fidelity.content_loss);
        await Assert.ThrowsAsync<InvalidOperationException>(() => host.SaveAsync(path));
        Assert.True(await host.ConfirmLossAsync(Yes));
        Assert.Equal(3, asked.Count);
        Assert.Contains("w:pPrChange", asked[2]);
        await host.SaveAsync(path);

        // The next document starts clean.
        host.Open(Bytes("25-tracked-ends.docx"), path);
        Assert.False(host.RefreshFidelity().content_loss);
        host.New();
        Assert.False(host.RefreshFidelity().content_loss);
    });

    /// <summary>25-tracked-ends.docx with a second paragraph that has a w:pPrChange, so that two losses look alike in the report.</summary>
    private static byte[] TwoTrackedFormats()
    {
        using var stream = new MemoryStream();
        stream.Write(Bytes("25-tracked-ends.docx"));
        using (var zip = new ZipArchive(stream, ZipArchiveMode.Update, leaveOpen: true))
        {
            var entry = zip.GetEntry("word/document.xml")!;
            string xml;
            using (var reader = new StreamReader(entry.Open(), Encoding.UTF8)) xml = reader.ReadToEnd();
            var paragraph = Regex.Matches(xml, "<w:p>.*?</w:p>").Single(m => m.Value.Contains("w:id=\"51\"")).Value;
            var last = xml.LastIndexOf("<w:p>", StringComparison.Ordinal);
            entry.Delete();
            using var writer = new StreamWriter(zip.CreateEntry("word/document.xml").Open(), new UTF8Encoding(false));
            writer.Write(xml.Insert(last, paragraph.Replace("w:id=\"51\"", "w:id=\"53\"").Replace("w:id=\"42\"", "w:id=\"44\"")));
        }
        return stream.ToArray();
    }

    private static void JoinWithTheOneBefore(DocumentHost host, ulong paragraph)
    {
        host.Session.MoveTo(new(paragraph, 0));
        host.Session.Erase(BoundaryDirection.Previous);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void AnotherLossOfTheSameKindIsAskedAboutAfterAnUndoOrARecovery(bool recovery) => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = new DocumentHost();
        var path = folder.File("tracked.docx");
        host.Open(TwoTrackedFormats(), path);
        var asked = new List<string>();
        Task<bool> Yes(string text) { asked.Add(text); return Task.FromResult(true); }

        JoinWithTheOneBefore(host, 2);
        Assert.True(await host.ConfirmLossAsync(Yes));
        var first = host.Fidelity.unsupported;

        // Nothing reads the report between the two losses, as when all this takes less than a tick.
        if (recovery) Assert.Equal(Recovery.Restored, host.Recover());
        else Assert.True(host.Session.Undo());
        JoinWithTheOneBefore(host, 4);
        await Assert.ThrowsAsync<InvalidOperationException>(() => host.SaveAsync(path));
        Assert.False(File.Exists(path));
        Assert.Equal(first!.Where(c => c.handling == "dropped-on-edit"), host.Fidelity.unsupported!.Where(c => c.handling == "dropped-on-edit")); // they do look alike
        Assert.True(await host.ConfirmLossAsync(Yes));
        Assert.Equal(2, asked.Count);
        await host.SaveAsync(path);
        var xml = DocumentXml(File.ReadAllBytes(path));
        Assert.Contains("w:id=\"51\"", xml);
        Assert.DoesNotContain("w:id=\"53\"", xml);
    });

    [Fact]
    public void AnUndoWhileTheQuestionIsOpenVoidsTheAnswer() => UiThread.Run(async () =>
    {
        using var host = new DocumentHost();
        host.Open(TwoTrackedFormats(), "tracked.docx");
        var asked = 0;
        JoinWithTheOneBefore(host, 2);
        Assert.True(await host.ConfirmLossAsync(_ =>
        {
            if (++asked == 1)
            {
                host.Session.Undo();
                JoinWithTheOneBefore(host, 4);
            }
            return Task.FromResult(true);
        }));
        Assert.Equal(2, asked);
    });

    /// <summary>What <see cref="DocumentHost"/> relies on to not ask before every save: without an undo, equal counts are the same losses.</summary>
    [Fact]
    public void EditsNeverLowerTheCountOfLosses() => UiThread.Run(async () =>
    {
        using var host = new DocumentHost();
        host.Open(TwoTrackedFormats(), "tracked.docx");
        var asked = 0;
        Task<bool> Yes(string text) { asked++; return Task.FromResult(true); }
        ulong Lost() => (ulong)host.RefreshFidelity().unsupported!.Where(c => c is { construct: "w:pPrChange", handling: "dropped-on-edit" }).Sum(c => (long)c.count);

        JoinWithTheOneBefore(host, 2);
        Assert.Equal(1ul, Lost());
        Assert.True(await host.ConfirmLossAsync(Yes));
        Action[] edits =
        [
            () => host.Session.Insert("x"),
            () => host.Session.Insert("\n"), // splits the joined paragraph
            () => { host.Session.Select(new(1, 0), new(2, 0)); host.Session.Erase(BoundaryDirection.Next); }, // its first half goes
            () => { host.Session.Select(new(0, 1), new(1, 13)); host.Session.Erase(BoundaryDirection.Next); }, // and the rest, "deleted break"
            () => { host.Session.SelectAll(); host.Session.Erase(BoundaryDirection.Next); },
        ];
        foreach (var edit in edits)
        {
            edit();
            Assert.Equal(1ul, Lost());
            Assert.True(await host.ConfirmLossAsync(Yes));
        }
        Assert.Equal(1, asked);
        host.Session.SelectAll();
        Assert.True(host.Session.Selection.IsEmpty); // the last edit left no text at all
    });

    [Fact]
    public void AParagraphTheCoreCannotEditIsABox()
    {
        using var host = new DocumentHost();
        host.Open(Bytes("26-crowded-end.docx"), "26-crowded-end.docx");
        var s = host.Session;
        Assert.Equal(["before", "after"], new[] { s.Document.ParagraphText(0), s.Document.ParagraphText(1) });
        var display = s.Show(0, 700_000).Display;
        var block = Assert.Single(display.blocks!);
        var view = new PageView(display, zoom: 1);
        var (box, label) = Assert.Single(view.Placeholders());
        Assert.Equal("Paragraph — not editable in this version", label);
        // Between the two lines, touching neither, inside the margins.
        Assert.Equal(view.Y(block.y), box.Y);
        Assert.True(display.lines[0].y + display.lines[0].h <= block.y && block.y + block.h <= display.lines[1].y);
        Assert.Equal((view.X(72_000), 468_000 * view.Scale), (box.X, box.Width));
        Assert.Contains("placeholder", FidelityText.Banner(host.Fidelity));

        // The caret steps over it, a click in it goes to a line beside it, and an edit around it keeps it.
        s.MoveTo(new(0, 6));
        s.MoveHorizontally(BoundaryDirection.Next, extend: false);
        Assert.Equal(new TextPosition(1, 0), s.Caret);
        s.Point(100_000, block.y + block.h - 1_000, extend: false);
        Assert.Equal(1ul, s.Caret.Paragraph);
        s.MoveTo(new(0, 6));
        s.Insert("!");
        Assert.Contains("kept", DocumentXml(s.Document.SaveDocx()));
        Assert.Equal(block.label, Assert.Single(s.Show(0, 700_000).Display.blocks!).label);
    }

    // ---- Long documents ----

    [Fact]
    public void ADocumentTooLongForOneLayoutCanStillBeEdited()
    {
        using var host = new DocumentHost();
        const int count = 150_000;
        host.Open(Docx(Enumerable.Range(0, count).Select(i => $"Paragraph {i} of a document that is far too long to lay out in one piece, or to read.")), "long.docx");
        var s = host.Session;
        var e = Assert.Throws<BridgeException>(() => s.Document.Layout(EditorSession.DocumentWidth));
        Assert.Equal((NlStatus.Unsupported, false), (e.Status, e.ContextLost));

        s.MoveToDocumentEdge(end: true, extend: false);
        s.MoveVertically(-3, extend: false);
        s.MoveHorizontally(BoundaryDirection.Previous, extend: true, byWord: true);
        s.ToggleFormat(TextFormat.Bold);
        Assert.True(s.HasFormat(TextFormat.Bold));
        s.Insert("changed");
        Assert.Contains("changed", s.Document.ParagraphText(s.Caret.Paragraph));
        Assert.InRange(s.Caret.Paragraph, (ulong)count - 4, (ulong)count - 2);
        s.Point(200_000, s.CaretRect.Y / 2, extend: false);
        Assert.InRange(s.Caret.Paragraph, (ulong)count / 2 - 100, (ulong)count / 2 + 100);
        Assert.InRange(s.CaretRect.X, 72_000, 540_000);
        using var again = new NightlifeContext();
        using var saved = again.OpenDocx(s.Document.SaveDocx());
        Assert.Equal((ulong)count, saved.ParagraphCount);
    }

    [Fact]
    public void ATableHasAPlaceholder()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx(Bytes("03-table.docx"));
        var block = Assert.Single(doc.Layout(Letter).blocks!);
        Assert.Equal("table", block.kind);
        Assert.NotEmpty(block.label!);
        Assert.True(block.h > 0);
    }
}
