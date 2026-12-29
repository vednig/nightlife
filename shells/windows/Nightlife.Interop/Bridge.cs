using System.Text;
using System.Text.Json;

namespace Nightlife.Interop;

/// <summary>NL_* status codes (docs/BRIDGE.md).</summary>
public static class NlStatus
{
    public const int InvalidHandle = 1, InvalidArg = 2, Utf8 = 3, Format = 4, Unsupported = 5, TxnState = 6,
        Range = 7, Version = 8, Thread = 9, Trap = 10, Internal = 11;
}

[Flags]
public enum TextFormat : uint { None = 0, Bold = 1, Italic = 2, Underline = 4 }

public enum BoundaryKind : uint { Grapheme = 1, Word = 2 }

public enum BoundaryDirection : uint { Previous = 0, Next = 1 }

public sealed class BridgeException(int status, string message) : Exception(message)
{
    public int Status { get; } = status;
    /// <summary>True when the core context can no longer be used (a trap, or a call after one).</summary>
    public bool ContextLost => Status is NlStatus.Trap or NlStatus.Internal;
}

/// <summary>
/// One core context. Contexts belong to the thread that created them, so there is no finalizer: a finalizer thread
/// could not free one. Always dispose.
/// </summary>
public sealed class NightlifeContext : IDisposable
{
    public const uint AbiMajor = 1, AbiMinor = 1;

    private static readonly UTF8Encoding StrictUtf8 = new(false, true);
    private ulong _handle;

    /// <summary>Version of the loaded core: (major, minor).</summary>
    public static (uint Major, uint Minor) CoreVersion
    {
        get { var v = Native.AbiVersion(); return (v >> 16, v & 0xffff); }
    }

    public NightlifeContext() : this(AbiMinor) { }

    /// <param name="clientMinor">Lowest core minor version the caller can work with. The app needs 1.1.</param>
    public NightlifeContext(uint clientMinor)
    {
        // nightlife.h: a thread the core did not create must enter before its first nl_* call.
        var entered = Native.BloodThreadEnter();
        if (entered != 0) throw new BridgeException(NlStatus.Thread, $"The document core refused this thread ({entered}).");
        try
        {
            var status = Native.CtxNew(AbiMajor, clientMinor, out _handle);
            if (Native.BloodLastTrapCode() == 0 && status == NlStatus.Version)
            {
                var (major, minor) = CoreVersion;
                throw new BridgeException(status, $"This app needs document core {AbiMajor}.{clientMinor}, but {major}.{minor} is installed.");
            }
            Check(status);
            if (_handle == 0) throw new BridgeException(NlStatus.Internal, "The document core returned no context.");
        }
        catch
        {
            Native.BloodThreadLeave();
            throw;
        }
    }

    internal ulong Handle => _handle != 0 ? _handle : throw new ObjectDisposedException(nameof(NightlifeContext));

    /// <summary>False once disposed; the core freed all children with the context.</summary>
    internal bool IsAlive => _handle != 0;

    /// <summary>
    /// The one checked helper every call goes through. Must run directly after the call, on the same thread:
    /// a trapped export returns 0, so only the trap code tells it from success.
    /// </summary>
    internal void Check(int status)
    {
        if (Native.BloodLastTrapCode() is var trap and not 0)
            throw new BridgeException(NlStatus.Trap, $"The document core stopped unexpectedly (trap {trap}).");
        if (status == 0) return;
        throw new BridgeException(status, LastError() is { Length: > 0 } message ? message : $"The document core reported error {status}.");
    }

    private string? LastError()
    {
        if (_handle == 0) return null;
        var status = Native.CtxLastError(_handle, out var buffer);
        if (Native.BloodLastTrapCode() != 0 || status != 0 || buffer == 0) return null;
        try { return ReadString(buffer); }
        catch (Exception e) when (e is BridgeException or DecoderFallbackException) { return null; }
    }

    public NightlifeDocument NewDocument()
    {
        Check(Native.DocNew(Handle, out var doc));
        return new(this, doc);
    }

    public unsafe NightlifeDocument OpenDocx(ReadOnlySpan<byte> data)
    {
        fixed (byte* p = data)
        {
            Check(Native.DocOpen(Handle, p, (nuint)data.Length, out var doc));
            return new(this, doc);
        }
    }

    /// <summary>The shared command registry: {"v":1,"commands":[{id,label,shortcut:{default,apple},owner}]}.</summary>
    public IReadOnlyList<CommandInfo> Commands()
    {
        Check(Native.CommandList(Handle, out var buffer));
        return Parse(buffer, JsonContext.Default.CommandRegistry).commands ?? [];
    }

    internal T Parse<T>(ulong buffer, System.Text.Json.Serialization.Metadata.JsonTypeInfo<T> type) where T : class =>
        JsonSerializer.Deserialize(ReadBytes(buffer), type) ?? throw new InvalidDataException("The document core returned an empty reply.");

    internal string ReadString(ulong buffer) => StrictUtf8.GetString(ReadBytes(buffer));

    /// <summary>Copies a core buffer and frees it, also when the copy fails.</summary>
    internal unsafe byte[] ReadBytes(ulong buffer)
    {
        try
        {
            Check(Native.BufLen(Handle, buffer, out var length));
            if (length > (ulong)Array.MaxLength) throw new InvalidDataException("The document core returned more data than this app can hold.");
            var bytes = new byte[(int)length];
            fixed (byte* p = bytes) Check(Native.BufCopy(Handle, buffer, p, (nuint)bytes.Length));
            return bytes;
        }
        finally { _ = Native.BufFree(Handle, buffer); }
    }

    /// <summary>Frees the context and everything in it. Never throws: after a trap the core only allows this call.</summary>
    public void Dispose()
    {
        if (_handle == 0) return;
        _ = Native.CtxFree(_handle);
        _handle = 0;
        Native.BloodThreadLeave();
    }
}

public sealed class NightlifeDocument : IDisposable
{
    private readonly NightlifeContext _context;
    private ulong _handle;

    internal NightlifeDocument(NightlifeContext context, ulong handle) { _context = context; _handle = handle; }

    private ulong Handle => _handle != 0 ? _handle : throw new ObjectDisposedException(nameof(NightlifeDocument));

    public ulong ParagraphCount
    {
        get { _context.Check(Native.ParagraphCount(_context.Handle, Handle, out var n)); return n; }
    }

    public string ParagraphText(ulong paragraph)
    {
        _context.Check(Native.ParagraphText(_context.Handle, Handle, paragraph, out var buffer));
        return _context.ReadString(buffer);
    }

    /// <summary>The document as DOCX. Since v1.1 this leaves it dirty; call <see cref="MarkSaved"/> once the bytes are on disk.</summary>
    public byte[] SaveDocx()
    {
        _context.Check(Native.DocSave(_context.Handle, Handle, out var buffer));
        return _context.ReadBytes(buffer);
    }

    public void MarkSaved() => _context.Check(Native.DocMarkSaved(_context.Handle, Handle));

    public bool IsDirty
    {
        get { _context.Check(Native.IsDirty(_context.Handle, Handle, out var dirty)); return dirty != 0; }
    }

    /// <summary>Nearest boundary in the paragraph, or <paramref name="offset"/> itself at the paragraph's edge.</summary>
    public ulong Boundary(ulong paragraph, ulong offset, BoundaryKind kind, BoundaryDirection direction)
    {
        _context.Check(Native.DocBoundary(_context.Handle, Handle, paragraph, offset, (uint)kind, (uint)direction, out var result));
        return result;
    }

    public FidelityReport Fidelity()
    {
        _context.Check(Native.Fidelity(_context.Handle, Handle, out var buffer));
        return _context.Parse(buffer, JsonContext.Default.FidelityReport);
    }

    /// <param name="pageWidth">Width of the page, margins included, in milli-points.</param>
    public DisplayList Layout(uint pageWidth)
    {
        _context.Check(Native.Layout(_context.Handle, Handle, pageWidth, out var buffer));
        return _context.Parse(buffer, JsonContext.Default.DisplayList);
    }

    public NightlifeTransaction BeginTransaction()
    {
        _context.Check(Native.TxnBegin(_context.Handle, Handle, out var txn));
        return new(_context, txn);
    }

    public bool Undo() { _context.Check(Native.Undo(_context.Handle, Handle, out var did)); return did != 0; }

    public bool Redo() { _context.Check(Native.Redo(_context.Handle, Handle, out var did)); return did != 0; }

    public void Dispose()
    {
        if (_handle == 0) return;
        if (_context.IsAlive) _ = Native.DocClose(_context.Handle, _handle);
        _handle = 0;
    }
}

/// <summary>One undo step. Disposing without <see cref="Commit"/> restores the document.</summary>
public sealed class NightlifeTransaction : IDisposable
{
    private readonly NightlifeContext _context;
    private ulong _handle;

    internal NightlifeTransaction(NightlifeContext context, ulong handle) { _context = context; _handle = handle; }

    private ulong Handle => _handle != 0 ? _handle : throw new ObjectDisposedException(nameof(NightlifeTransaction));

    public unsafe void InsertText(ulong paragraph, ulong offset, ReadOnlySpan<byte> utf8)
    {
        fixed (byte* p = utf8) _context.Check(Native.InsertText(_context.Handle, Handle, paragraph, offset, p, (nuint)utf8.Length));
    }

    /// <summary>A paragraph break counts as one byte, so a range may run on into the following paragraphs.</summary>
    public void DeleteText(ulong paragraph, ulong offset, ulong length) =>
        _context.Check(Native.DeleteText(_context.Handle, Handle, paragraph, offset, length));

    /// <summary>The range must stay inside one paragraph.</summary>
    public void SetFormat(ulong paragraph, ulong offset, ulong length, TextFormat mask, TextFormat values) =>
        _context.Check(Native.SetFormat(_context.Handle, Handle, paragraph, offset, length, (uint)mask, (uint)values));

    public void Commit()
    {
        _context.Check(Native.TxnCommit(_context.Handle, Handle));
        _handle = 0;
    }

    public void Dispose()
    {
        if (_handle == 0) return;
        if (_context.IsAlive) _ = Native.TxnAbort(_context.Handle, _handle);
        _handle = 0;
    }
}
