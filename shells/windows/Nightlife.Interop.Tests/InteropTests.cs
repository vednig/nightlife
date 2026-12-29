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
    [LibraryImport("nightlife_core")] private static partial int nl_fake_live_buffers();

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
        Assert.Equal("a transaction is already open", e.Message);
        Assert.False(e.ContextLost);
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
        var e = Assert.Throws<BridgeException>(() => new NightlifeContext(clientMinor: 9));
        Assert.Equal(NlStatus.Version, e.Status);
        Assert.Contains("1.9", e.Message);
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

    // ---- Placeholders (v1.1) ----

    [Fact]
    public void PlaceholderBlocksReachTheShell()
    {
        using var host = new DocumentHost();
        host.Session.Insert("before\n[table]\nafter");
        var block = Assert.Single(host.Session.Geometry.Display.blocks!);
        Assert.Equal(("table", 1, 24_000), (block.kind, block.para_after, block.h));
        Assert.Contains("not editable", block.label);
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
        Assert.Contains("lose content", FidelityText.Banner(report with { content_loss = true }));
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
