using System.Runtime.InteropServices;
using System.Text;
using Nightlife.Interop;
using NightWord.Editing;
using Xunit;

/// <summary>What only the fake core can show: injected traps, failed copies, placeholders, and reactions to its canned files.</summary>
public partial class InteropTests
{
    [LibraryImport("nightlife_core")] private static partial void nl_fake_trap_next();
    [LibraryImport("nightlife_core")] private static partial void nl_fake_fail_copy(int on);
    [LibraryImport("nightlife_core")] private static partial void nl_fake_fail_save(int on);
    [LibraryImport("nightlife_core")] private static partial void nl_fake_paragraph_limit(int bytes);
    [LibraryImport("nightlife_core")] private static partial void nl_fake_refuse_whole_layout(int on);
    [LibraryImport("nightlife_core")] private static partial void nl_fake_refuse_commit(int on);
    [LibraryImport("nightlife_core")] private static partial int nl_fake_stray_aborts();
    [LibraryImport("nightlife_core")] private static partial int nl_fake_live_buffers();
    [LibraryImport("nightlife_core")] private static partial int nl_fake_whole_layouts();
    [LibraryImport("nightlife_core")] private static partial void nl_fake_trap_in(int calls);
    [LibraryImport("nightlife_core")] private static partial int nl_fake_calls_after_trap();
    [LibraryImport("nightlife_core")] private static partial int nl_fake_deletes();

    [Fact]
    public void OpenEditSaveRoundTrip()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx("seed"u8);
        using (var txn = doc.BeginTransaction()) { txn.InsertText(0, 4, " edited"u8); txn.Commit(); }
        Assert.True(doc.IsDirty);
        using var reopened = ctx.OpenDocx(doc.SaveDocx());
        Assert.Equal("seed edited", reopened.ParagraphText(0));
        Assert.True(doc.IsDirty); // v1.1: producing bytes is not saving
        doc.MarkSaved();
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void StatusAndMessageComeThrough()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.NewDocument();
        using var txn = doc.BeginTransaction();
        var e = Assert.Throws<BridgeException>(() => doc.BeginTransaction());
        Assert.Equal(NlStatus.TxnState, e.Status);
        Assert.Equal("a transaction is already open", e.Detail); // a note for developers
        Assert.Equal("Another change is still in progress. Try again.", e.Message);
        Assert.False(e.ContextLost);
        e = Assert.Throws<BridgeException>(() => ctx.OpenDocx("CORRUPT"u8));
        Assert.Equal("The file is damaged.", e.Message); // the core's own sentence for users
    }

    [Fact]
    public void DisposingAnOpenTransactionRestoresTheText()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx("seed"u8);
        using (var txn = doc.BeginTransaction()) txn.DeleteText(0, 0, 4);
        Assert.Equal("seed", doc.ParagraphText(0));
        Assert.False(doc.IsDirty);
    }

    [Fact]
    public void ANewerClientIsRefusedWithAClearMessage()
    {
        var e = Assert.Throws<BridgeException>(() => new NightlifeContext(clientMinor: NightlifeContext.AbiMinor + 1));
        Assert.Equal(NlStatus.Version, e.Status);
        Assert.Equal("needs core 1.6, found 1.5", e.Detail);
        Assert.Equal(NlStatus.Text(NlStatus.Version), e.Message);
    }

    [Fact] // WIN-23
    public void AFailedCopyDoesNotLeakTheBuffer()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx("seed"u8);
        var before = nl_fake_live_buffers();
        nl_fake_fail_copy(1);
        try { Assert.Throws<BridgeException>(() => doc.ParagraphText(0)); }
        finally { nl_fake_fail_copy(0); }
        Assert.Equal(before, nl_fake_live_buffers());
        doc.ParagraphText(0);
        doc.Layout(612_000);
        ctx.Commands();
        Assert.Equal(before, nl_fake_live_buffers());
    }

    // ---- WIN-04 ----

    [Theory]
    [InlineData("CORRUPT", NlStatus.Format)]
    [InlineData("ENCRYPTED", NlStatus.Unsupported)]
    public void ARejectedFileKeepsTheCurrentDocument(string bytes, int status)
    {
        using var host = new DocumentHost();
        host.Session.Insert("keep me");
        var e = Assert.Throws<BridgeException>(() => host.Open(Encoding.UTF8.GetBytes(bytes), "/tmp/bad.docx"));
        Assert.Equal(status, e.Status);
        Assert.Equal("keep me", host.Session.Document.ParagraphText(0));
        Assert.Null(host.FilePath);
        host.Session.Insert("!");
    }

    /// <summary>NL_E_INTERNAL is not always the end: here the document is still there, and must not be replaced by an older one.</summary>
    [Fact]
    public void AnInternalErrorWhileSavingKeepsTheDocument() => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = new DocumentHost();
        host.Session.Insert("precious");
        nl_fake_fail_save(1);
        try
        {
            var e = await Assert.ThrowsAsync<BridgeException>(() => host.SaveAsync(folder.File("a.docx")));
            Assert.Equal(NlStatus.Internal, e.Status);
            Assert.False(e.ContextLost);
            Assert.Equal("The document could not be saved correctly, so no file was made.", e.Message);
        }
        finally { nl_fake_fail_save(0); }
        Assert.Equal("precious", host.Session.Document.ParagraphText(0));
        Assert.True(host.HasUnsavedChanges);
        await host.SaveAsync(folder.File("a.docx"));
        Assert.False(host.HasUnsavedChanges);
    });

    [Fact]
    public void ATrapIsReportedAndTheLastRecoveryPointComesBack()
    {
        using var host = new DocumentHost();
        host.Open("on disk"u8.ToArray(), "/tmp/a.docx");
        host.Session.MoveToDocumentEdge(true, false);
        host.Session.Insert(", edited");
        host.CaptureRecoveryPoint();
        host.Session.Insert(", lost");
        nl_fake_trap_next();
        var e = Assert.Throws<BridgeException>(() => host.Session.Insert("x"));
        Assert.Equal(NlStatus.Trap, e.Status);
        Assert.True(e.ContextLost);
        Assert.True(Assert.Throws<BridgeException>(() => host.Session.Insert("x")).ContextLost);
        Assert.Equal(Recovery.Restored, host.Recover());
        Assert.Equal("on disk, edited", host.Session.Document.ParagraphText(0));
        Assert.True(host.HasUnsavedChanges);
        Assert.Equal("/tmp/a.docx", host.FilePath);
        host.Session.Insert("y");
    }

    /// <summary>Lets every single core call of an editing session trap in turn, clean-up and buffer calls included.</summary>
    [Fact]
    public void AfterATrapNothingButFreeingTheContextReachesTheCore()
    {
        for (var n = 1; ; n++)
        {
            Assert.True(n < 1000);
            using var host = new DocumentHost();
            nl_fake_trap_in(n);
            BridgeException? trap = null;
            try
            {
                host.Open("one\ntwo"u8.ToArray(), "/tmp/a.docx");
                host.Session.SelectAll();
                host.Session.ToggleFormat(TextFormat.Bold);
                host.Session.Insert("three\n");
                Assert.Throws<BridgeException>(() => host.Session.Document.Layout(1)).ThrowIfLost(); // reads the error text
                host.Session.Undo();
                host.Session.MoveVertically(1, false);
                host.CaptureRecoveryPoint();
                _ = host.HasUnsavedChanges;
            }
            catch (BridgeException e) { trap = e; }
            if (trap is null) { nl_fake_trap_in(0); return; } // n is past the last call: all have been tried
            Assert.True(trap.ContextLost);
            Assert.Throws<BridgeException>(() => host.Session.Insert("x"));
            Assert.Throws<BridgeException>(() => host.HasUnsavedChanges);
            host.Session.Document.Dispose();
            Assert.Equal(0, nl_fake_calls_after_trap());
            host.Recover();
            host.Session.Insert("works again");
        }
    }

    [Fact]
    public void TheCoreIsOnlyUsedOnItsOwnThread()
    {
        using var ctx = new NightlifeContext();
        using var doc = ctx.OpenDocx("seed"u8);
        var statuses = new List<int>();
        var thread = new Thread(() =>
        {
            foreach (var call in new Action[] { () => doc.ParagraphText(0), () => doc.SaveDocx(), () => ctx.NewDocument(), ctx.Dispose })
                statuses.Add(Assert.Throws<BridgeException>(call).Status);
        });
        thread.Start();
        thread.Join();
        Assert.Equal([NlStatus.Thread, NlStatus.Thread, NlStatus.Thread, NlStatus.Thread], statuses);
        Assert.Equal("seed", doc.ParagraphText(0));
    }

    [Fact]
    public void ASelectionAcrossParagraphsIsDeletedByOneCall()
    {
        using var host = new DocumentHost();
        var s = host.Session;
        s.Insert("first\nsecond\nthird\nfourth");
        s.Select(new(0, 2), new(3, 3));
        var before = nl_fake_deletes();
        s.Erase(BoundaryDirection.Previous);
        Assert.Equal(before + 1, nl_fake_deletes());
        Assert.Equal("firth", s.Document.ParagraphText(0));
        Assert.Equal(1ul, s.Document.ParagraphCount);
        s.Undo();
        s.Select(new(0, 2), new(3, 3));
        s.Insert("-");
        Assert.Equal(before + 2, nl_fake_deletes());
        Assert.Equal("fi-rth", s.Document.ParagraphText(0));
    }

    [Fact]
    public void WithoutARecoveryPointATrapLeavesAnEmptyUntitledDocument()
    {
        using var host = new DocumentHost();
        nl_fake_trap_next();
        Assert.Throws<BridgeException>(() => host.Session.Insert("x"));
        Assert.Equal(Recovery.StartedEmpty, host.Recover());
        Assert.Null(host.FilePath);
        Assert.False(host.HasUnsavedChanges);
    }

    [Fact] // PERF-001
    public void TypingInALongDocumentNeverLaysOutAllOfIt()
    {
        using var host = new DocumentHost();
        var s = host.Session;
        s.Insert(string.Join('\n', Enumerable.Range(0, 3000)));
        s.Point(100_000, 20_000_000, extend: false);
        s.Show(19_700_000, 20_400_000);
        var before = nl_fake_whole_layouts();
        s.Insert("-");
        for (var i = 0; i < 20; i++)
        {
            s.Insert("x\n");
            s.MoveVertically(-1, extend: false);
            s.MoveToLineEdge(end: true, extend: true);
            s.Erase(BoundaryDirection.Previous);
            Assert.False(s.HasFormat(TextFormat.Bold));
            Assert.InRange(s.Covering(19_700_000, 20_400_000).LineCount, 40, 110);
        }
        Assert.Equal(before, nl_fake_whole_layouts());
    }

    [Fact] // the core refuses the whole layout of a very long document
    public void NothingTheUserDoesNeedsTheWholeLayout()
    {
        nl_fake_refuse_whole_layout(1);
        try
        {
            using var host = new DocumentHost();
            var s = host.Session;
            Assert.Throws<BridgeException>(() => s.Document.Layout(EditorSession.DocumentWidth));
            s.Insert(string.Join('\n', Enumerable.Range(0, 2000).Select(i => i % 500 == 3 ? "[table]" : $"line {i}")));
            Assert.InRange(s.CaretRect.Y, 26_000_000, 40_000_000); // the end, far from what is on screen
            s.MoveVertically(-3, false);
            Assert.Equal(1996ul, s.Caret.Paragraph);
            s.MoveVerticallyBy(-700_000, true);
            Assert.False(s.HasFormat(TextFormat.Bold));
            s.SelectAll();
            s.ToggleFormat(TextFormat.Bold);
            Assert.True(s.HasFormat(TextFormat.Bold));
            s.Point(100_000, 15_000_000, false);
            s.MoveToLineEdge(true, false);
            Assert.Equal(1, s.CaretRun.b);
            var text = new AccessibleText(s);
            foreach (var unit in Enum.GetValues<AccessibleUnit>())
            {
                var range = new AccessibleRange(() => text, text.Length / 2, text.Length / 2);
                range.Expand(unit);
                Assert.NotEqual(range.Start, range.End);
                range.Move(unit, 2);
                range.Move(unit, -3);
                Assert.Equal(1, range.Attribute(s, r => r.b, "mixed"));
            }
            Assert.Equal(1, new AccessibleRange(() => text, 0, text.Length).Attribute(s, r => r.b, "mixed"));
        }
        finally { nl_fake_refuse_whole_layout(0); }
    }

    [Fact]
    public void RefusedEditsChangeNothing()
    {
        using var host = new DocumentHost();
        host.Open(Encoding.UTF8.GetBytes("short\n" + string.Join(' ', Enumerable.Repeat("long", 30))), "/tmp/a.docx");
        nl_fake_paragraph_limit(100);
        try { EditorTests.RefusedEditsChangeNothing(host); }
        finally { nl_fake_paragraph_limit(0); }
    }

    /// <summary>The core has then already undone and closed the transaction. RealCoreTests does it with a real file; this is for all kinds of edits.</summary>
    [Fact]
    public void ARefusedCommitChangesNothingAndIsNotAborted()
    {
        const string message = "This change can't be saved correctly, so it was not made. Nothing was changed.";
        using var host = new DocumentHost();
        host.Open("one\ntwo"u8.ToArray(), "/tmp/a.docx");
        var s = host.Session;
        s.Insert("x");
        s.Insert("y");
        s.Undo();
        var aborts = nl_fake_stray_aborts();
        nl_fake_refuse_commit(1);
        try
        {
            EditorTests.Refused(s, new(1, 1), new(1, 1), message, () => s.Insert("z"));
            EditorTests.Refused(s, new(1, 2), new(0, 1), message, () => s.Insert("z\nz"));
            EditorTests.Refused(s, new(1, 2), new(0, 1), message, () => s.Erase(BoundaryDirection.Previous));
            EditorTests.Refused(s, new(1, 0), new(1, 0), message, () => s.Erase(BoundaryDirection.Previous));
            EditorTests.Refused(s, new(0, 1), new(1, 2), message, () => s.ToggleFormat(TextFormat.Bold));
            s.MoveTo(new(1, 1));
            s.ToggleFormat(TextFormat.Italic);
            EditorTests.RefusedHere(s, message, () => s.Insert("z"));
        }
        finally { nl_fake_refuse_commit(0); }
        Assert.Equal(aborts, nl_fake_stray_aborts());

        // The pending format goes in with the text at the next try, and older steps are still there.
        s.Insert("z");
        s.Select(new(1, 1), new(1, 2));
        Assert.Equal("z", s.SelectedText());
        Assert.True(s.HasFormat(TextFormat.Italic));
        Assert.True(s.Undo());
        Assert.True(s.Undo());
        Assert.False(s.Undo());
        Assert.False(host.HasUnsavedChanges);
    }

    // ---- Placeholders (v1.1) ----

    [Fact]
    public void PlaceholderBlocksReachTheShell()
    {
        using var host = new DocumentHost();
        host.Session.Insert("before\n[table]\nafter");
        var block = Assert.Single(EditorTests.Whole(host.Session).Display.blocks!);
        Assert.Equal(("table", 1, 24_000), (block.kind, block.para_after, block.h));
        Assert.Contains("not editable", block.label);
        // The box has the core's label and is as wide as the text, whatever the zoom.
        foreach (var zoom in new[] { 1.0, 1.5 })
        {
            var view = new PageView(EditorTests.Whole(host.Session).Display, zoom);
            var (box, label) = Assert.Single(view.Placeholders());
            Assert.Equal(block.label, label);
            Assert.Equal((view.X(72_000), view.Y(block.y), 468_000 * view.Scale, 24_000 * view.Scale), (box.X, box.Y, box.Width, box.Height));
        }
        // A click in the box goes to the nearer line instead of failing.
        host.Session.Point(100_000, block.y + 20_000, false);
        Assert.Equal(2ul, host.Session.Caret.Paragraph);
    }

    // ---- SEC-10 ----

    [Fact]
    public void AMacroDocumentIsOnlySavedAsDocm() => UiThread.Run(async () =>
    {
        using var folder = new TempFolder();
        using var host = new DocumentHost();
        host.Open("has MACRO"u8.ToArray(), folder.File("a.docm"));
        Assert.Equal(".docm", host.Extension);
        await Assert.ThrowsAsync<InvalidOperationException>(() => host.SaveAsync(folder.File("a.docx")));
        Assert.Empty(Directory.GetFiles(folder.Path));
        await host.SaveAsync(folder.File("A.DOCM"));
        host.New();
        Assert.Equal(".docx", host.Extension);
        Assert.False(host.CanSaveAs("x.docm"));
    });

    // ---- WIN-17: exact ids, exact chords ----

    [Theory]
    [InlineData("F12", ShortcutModifiers.None, 0x7B)]
    [InlineData("Ctrl+B", ShortcutModifiers.Ctrl, 'B')]
    [InlineData("ctrl+shift+n", ShortcutModifiers.Ctrl | ShortcutModifiers.Shift, 'N')]
    [InlineData("Ctrl+Alt+1", ShortcutModifiers.Ctrl | ShortcutModifiers.Alt, '1')]
    public void ShortcutsParse(string text, ShortcutModifiers modifiers, int key) =>
        Assert.Equal(new Shortcut(modifiers, key), Shortcut.Parse(text));

    [Theory]
    [InlineData(null), InlineData(""), InlineData("Hyper+X"), InlineData("Ctrl+"), InlineData("Ctrl+F99")]
    public void UnknownShortcutsAreIgnored(string? text) => Assert.Null(Shortcut.Parse(text));

    [Fact]
    public void SaveAsIsNotSave()
    {
        using var host = new DocumentHost();
        Assert.Equal(CommandIds.SaveAs, host.Commands.Find(new(ShortcutModifiers.None, 0x7B)));
        Assert.Equal(CommandIds.Save, host.Commands.Find(new(ShortcutModifiers.Ctrl, 'S')));
        Assert.Equal(CommandIds.Close, host.Commands.Find(new(ShortcutModifiers.Ctrl, 'W')));
        Assert.Null(host.Commands.Find(new(ShortcutModifiers.Ctrl | ShortcutModifiers.Alt, 'S'))); // AltGr+S types a letter
        Assert.Equal("Ctrl+B", host.Commands.ShortcutText(CommandIds.Bold));
    }

    [Fact]
    public void BannerSaysPlaceholdersAreVisibleAndPreserved()
    {
        var report = new FidelityReport("docx", "F1", [], [new("w:tbl", 2, "placeholder-rendered", "word/document.xml")], false);
        Assert.Contains("visible as a placeholder and preserved on save", FidelityText.Banner(report));
        Assert.DoesNotContain("lose", FidelityText.Banner(report));
        Assert.Contains("w:tbl × 2", FidelityText.Details(report));
        Assert.DoesNotContain("saved file will not have it", FidelityText.Banner(report));
        Assert.Contains("saved file will not have it", FidelityText.Banner(report with { content_loss = true }));

        // Not a loss, but no banner may be empty.
        var credited = report with { unsupported = [new("w:ins-attribution", 1, "dropped-on-edit", "word/document.xml")] };
        Assert.StartsWith("You changed text in a tracked insertion.", FidelityText.Banner(credited));
        Assert.Contains("w:ins-attribution × 1: changed by you", FidelityText.Details(credited));

        // Text in a read-only control is shown, so it must not be listed as hidden.
        report = report with { unsupported = [new("w:sdt-read-only", 3, "preserved-verbatim", "word/document.xml")] };
        Assert.Equal("Some text is locked or linked to other data and can't be changed here.", FidelityText.Banner(report));
        Assert.Contains("w:sdt-read-only × 3: shown, can't be changed here", FidelityText.Details(report));
    }

    [Fact]
    public void AReadOnlyFolderFailsCleanly()
    {
        if (OperatingSystem.IsWindows()) return; // folder permissions work differently there; the replace hook test covers it
        using var folder = new TempFolder();
        var path = folder.File("a.docx");
        AtomicFile.Write(path, "old"u8);
        File.SetUnixFileMode(folder.Path, UnixFileMode.UserRead | UnixFileMode.UserExecute);
        try { Assert.Throws<UnauthorizedAccessException>(() => AtomicFile.Write(path, "new"u8)); }
        finally { File.SetUnixFileMode(folder.Path, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute); }
        Assert.Equal("old", File.ReadAllText(path));
        AtomicFile.Write(path, "new"u8);
        Assert.Equal("new", File.ReadAllText(path));
        Assert.Single(Directory.GetFiles(folder.Path));
    }
}

internal static class BridgeExceptionExtensions
{
    public static void ThrowIfLost(this BridgeException e) { if (e.ContextLost) throw e; }
}
