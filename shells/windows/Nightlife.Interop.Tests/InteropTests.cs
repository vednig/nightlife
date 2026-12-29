using Nightlife.Interop;
using Xunit;

public class InteropTests
{
    [Fact] public void OpenEditSaveRoundTrip()
    {
        using var ctx = new NightlifeContext(); using var doc = ctx.OpenDocx("seed"u8.ToArray());
        using (var txn = doc.BeginTransaction()) { txn.InsertText(0, 4, " edited"); txn.Commit(); }
        Assert.Equal("seed edited", doc.ParagraphText(0)); Assert.True(doc.IsDirty);
        using var reopened = ctx.OpenDocx(doc.SaveDocx()); Assert.Equal("seed edited", reopened.ParagraphText(0));
    }
    [Fact] public void BadHandleMapsToBridgeException() { using var ctx = new NightlifeContext(); Assert.Throws<BridgeException>(() => ctx.Check(1)); }
    [Fact] public void SecondTransactionIsRejected() { using var ctx = new NightlifeContext(); using var doc = ctx.NewDocument(); using var tx = doc.BeginTransaction(); Assert.Throws<BridgeException>(() => doc.BeginTransaction()); }
    [Fact] public void InvalidUtf8IsRejected() { using var ctx = new NightlifeContext(); Assert.Throws<BridgeException>(() => ctx.OpenDocx(new byte[]{0xff})); }
    [Fact] public void TransactionStateMapsToBridgeException() { using var ctx = new NightlifeContext(); Assert.Throws<BridgeException>(() => ctx.Check(6)); }
}
