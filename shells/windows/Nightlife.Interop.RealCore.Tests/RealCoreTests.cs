using Nightlife.Interop;
using System.IO.Compression;
using System.Text;
using Xunit;

public class RealCoreTests
{
    private static string Corpus(string name) => Path.Combine(AppContext.BaseDirectory, "corpus", name);
    private static byte[] Bytes(string name) => File.ReadAllBytes(Corpus(name));

    [Fact] public void TableSurvivesAnEditAndSave()
    {
        using var ctx = new NightlifeContext(); using var doc = ctx.OpenDocx(Bytes("03-table.docx"));
        using (var tx = doc.BeginTransaction()) { tx.InsertText(0, 0, "Edited "); tx.Commit(); }
        var saved = doc.SaveDocx();
        using var zip = new ZipArchive(new MemoryStream(saved), ZipArchiveMode.Read);
        using var reader = new StreamReader(zip.GetEntry("word/document.xml")!.Open(), Encoding.UTF8);
        Assert.Contains("<w:tbl", reader.ReadToEnd());
    }

    [Fact] public void MacroDocumentReportsMacros()
    {
        using var ctx = new NightlifeContext(); using var doc = ctx.OpenDocx(Bytes("10-macros.docm"));
        var report = System.Text.Json.JsonSerializer.Serialize(doc.Fidelity);
        Assert.Contains("vbaProject.bin", report, StringComparison.OrdinalIgnoreCase);
    }

    [Fact] public void CorruptDocxReturnsFormatStatus()
    {
        using var ctx = new NightlifeContext();
        var ex = Assert.Throws<BridgeException>(() => ctx.OpenDocx(Bytes("90-corrupt.docx")));
        Assert.Equal(4, ex.Status);
    }

    [Fact] public void EncryptedDocxReturnsUnsupportedStatus()
    {
        using var ctx = new NightlifeContext();
        var ex = Assert.Throws<BridgeException>(() => ctx.OpenDocx(Bytes("92-encrypted.docx")));
        Assert.Equal(5, ex.Status);
    }
}
