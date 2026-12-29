using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Nightlife.Interop;

public sealed class BridgeException(int status, string message) : Exception(message)
{
    public int Status { get; } = status;
}

public sealed class NightlifeContext : IDisposable
{
    private ulong _handle;
    public NightlifeContext()
    {
        Check(Native.BloodThreadEnter());
        Check(0, Native.CtxNew(1, 0, out _handle));
        if ((_handle == 0)) throw new InvalidOperationException("Core returned a null context handle.");
    }
    internal ulong Handle => _handle != 0 ? _handle : throw new ObjectDisposedException(nameof(NightlifeContext));
    public void Check(int status)
    {
        var trap = Native.BloodLastTrapCode();
        if (trap != 0) throw new BridgeException(10, $"Blood trap {trap} (NL_E_TRAP).");
        if (status == 0) return;
        string message = $"Nightlife bridge error {status}.";
        if (_handle != 0 && Native.CtxLastError(_handle, out var b) == 0 && b != 0)
        {
            try { message = ReadBuffer(b); } catch { /* retain status if diagnostic retrieval itself failed */ }
        }
        throw new BridgeException(status, message);
    }
    internal unsafe void Check(int ignoredCtx, int status) => Check(status);
    public NightlifeDocument NewDocument() { Check(Native.DocNew(Handle, out var d)); return new(this, d); }
    public NightlifeDocument OpenDocx(ReadOnlySpan<byte> data)
    {
        unsafe { fixed (byte* p = data) { Check(Native.DocOpen(Handle, p, (nuint)data.Length, out var d)); return new(this, d); } }
    }
    public IReadOnlyList<CommandInfo> Commands()
    {
        Check(Native.CommandList(Handle, out var b));
        var registry = JsonSerializer.Deserialize(ReadBuffer(b), JsonContext.Default.CommandRegistry) ?? new(1, []);
        return registry.commands ?? [];
    }
    internal string ReadBuffer(ulong b)
    {
        Check(Native.BufLen(Handle, b, out var n));
        if (n > int.MaxValue) throw new InvalidDataException("Bridge buffer exceeds supported size.");
        var bytes = new byte[(int)n];
        unsafe { fixed (byte* p = bytes) Check(Native.BufCopy(Handle, b, p, (nuint)bytes.Length)); }
        Check(Native.BufFree(Handle, b));
        return new UTF8Encoding(false, true).GetString(bytes);
    }
    internal byte[] ReadBytes(ulong b)
    {
        Check(Native.BufLen(Handle, b, out var n));
        if (n > int.MaxValue) throw new InvalidDataException("Bridge buffer exceeds supported size.");
        var bytes = new byte[(int)n];
        unsafe { fixed (byte* p = bytes) Check(Native.BufCopy(Handle, b, p, (nuint)bytes.Length)); }
        Check(Native.BufFree(Handle, b)); return bytes;
    }
    public void Dispose() { if (_handle == 0) return; Check(Native.CtxFree(_handle)); _handle = 0; Native.BloodThreadLeave(); GC.SuppressFinalize(this); }
}

public sealed class NightlifeDocument : IDisposable
{
    private readonly NightlifeContext _context;
    private ulong _handle;
    internal NightlifeDocument(NightlifeContext context, ulong handle) { _context = context; _handle = handle; }
    internal ulong Handle => _handle != 0 ? _handle : throw new ObjectDisposedException(nameof(NightlifeDocument));
    public int ParagraphCount { get { _context.Check(Native.ParagraphCount(_context.Handle, Handle, out var n)); return checked((int)n); } }
    public string ParagraphText(int paragraph) { _context.Check(Native.ParagraphText(_context.Handle, Handle, checked((ulong)paragraph), out var b)); return _context.ReadBuffer(b); }
    public byte[] SaveDocx() { _context.Check(Native.DocSave(_context.Handle, Handle, out var b)); return _context.ReadBytes(b); }
    public bool IsDirty { get { _context.Check(Native.IsDirty(_context.Handle, Handle, out var dirty)); return dirty != 0; } }
    public void MarkSaved() => _context.Check(Native.DocMarkSaved(_context.Handle, Handle));
    public ulong Boundary(ulong paragraph, ulong byteOffset, uint kind, uint direction)
    { _context.Check(Native.DocBoundary(_context.Handle, Handle, paragraph, byteOffset, kind, direction, out var result)); return result; }
    public FidelityReport Fidelity { get { _context.Check(Native.Fidelity(_context.Handle, Handle, out var b)); return JsonSerializer.Deserialize(_context.ReadBuffer(b), JsonContext.Default.FidelityReport) ?? new(); } }
    public DisplayList Layout(uint widthMilliPt) { _context.Check(Native.Layout(_context.Handle, Handle, widthMilliPt, out var b)); return JsonSerializer.Deserialize(_context.ReadBuffer(b), JsonContext.Default.DisplayList) ?? new(); }
    public NightlifeTransaction BeginTransaction() { _context.Check(Native.TxnBegin(_context.Handle, Handle, out var t)); return new(_context, t); }
    public bool Undo() { _context.Check(Native.Undo(_context.Handle, Handle, out var did)); return did != 0; }
    public bool Redo() { _context.Check(Native.Redo(_context.Handle, Handle, out var did)); return did != 0; }
    public void Dispose() { if (_handle == 0) return; _context.Check(Native.DocClose(_context.Handle, _handle)); _handle = 0; GC.SuppressFinalize(this); }
}

public sealed class NightlifeTransaction : IDisposable
{
    private readonly NightlifeContext _context; private ulong _handle;
    internal NightlifeTransaction(NightlifeContext context, ulong handle) { _context = context; _handle = handle; }
    private ulong Handle => _handle != 0 ? _handle : throw new ObjectDisposedException(nameof(NightlifeTransaction));
    public unsafe void InsertText(ulong paragraph, ulong byteOffset, string text)
    { var bytes = new UTF8Encoding(false, true).GetBytes(text); fixed (byte* p = bytes) _context.Check(Native.InsertText(_context.Handle, Handle, paragraph, byteOffset, p, (nuint)bytes.Length)); }
    public void DeleteText(ulong paragraph, ulong byteOffset, ulong byteLength) => _context.Check(Native.DeleteText(_context.Handle, Handle, paragraph, byteOffset, byteLength));
    public void SetFormat(ulong paragraph, ulong offset, ulong length, uint mask, uint values) => _context.Check(Native.SetFormat(_context.Handle, Handle, paragraph, offset, length, mask, values));
    public void Commit() { _context.Check(Native.TxnCommit(_context.Handle, Handle)); _handle = 0; }
    public void Abort() { _context.Check(Native.TxnAbort(_context.Handle, Handle)); _handle = 0; }
    public void Dispose() { if (_handle == 0) return; try { Abort(); } catch { _handle = 0; } }
}

public sealed record CommandRegistry(int v, CommandInfo[]? commands);
public sealed record CommandInfo(string? id, string? label, CommandShortcut? shortcut, string? owner);
public sealed record CommandShortcut(string? @default, string? apple);
public sealed record FidelityReport(string? format = null, string? level = null, string[]? preserved_parts = null, UnsupportedConstruct[]? unsupported = null, bool content_loss = false);
public sealed record UnsupportedConstruct(string? construct, int count, string? handling, string? location);
public sealed record DisplayList(int v = 1, DisplayPage? page = null, DisplayLine[]? lines = null);
public sealed record DisplayPage(int w, int h, int margin);
public sealed record DisplayLine(int para, int y, int baseline, int h, DisplayRun[]? runs);
public sealed record DisplayRun(int x, int w, string? text, int byte_start, string? font, int size, int b, int i, int u, int[]? advances);
[JsonSourceGenerationOptions(PropertyNameCaseInsensitive = true)]
[JsonSerializable(typeof(CommandRegistry))]
[JsonSerializable(typeof(FidelityReport))]
[JsonSerializable(typeof(DisplayList))]
internal partial class JsonContext : JsonSerializerContext { }
