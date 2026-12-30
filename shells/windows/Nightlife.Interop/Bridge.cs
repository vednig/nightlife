using System.Text;
using System.Text.Json;

namespace Nightlife.Interop;

/// <summary>NL_* status codes (docs/BRIDGE.md).</summary>
public static class NlStatus
{
    public const int InvalidHandle = 1, InvalidArg = 2, Utf8 = 3, Format = 4, Unsupported = 5, TxnState = 6,
        Range = 7, Version = 8, Thread = 9, Trap = 10, Internal = 11;

    /// <summary>What to tell the user when the core has nothing better. Copy of nl_status_text in nightlife.h; keep in step.</summary>
    public static string Text(int status) => status switch
    {
        0 => "",
        Format => "This file is damaged or is not a DOCX document, so it cannot be opened.",
        Unsupported => "This kind of document is not supported.",
        Utf8 => "The text contains characters that cannot be read.",
        Version => "Parts of the app do not fit together. Reinstall the app.",
        TxnState => "Another change is still in progress. Try again.",
        Trap => "Something went wrong in this document. Close it and open it again; changes since the last save may be lost.",
        Internal => "Something went wrong. Save your work under another name and restart the app.",
        _ => "That did not work. Try again.",
    };
}

[Flags]
public enum TextFormat : uint { None = 0, Bold = 1, Italic = 2, Underline = 4 }

/// <summary>
/// NL_BOUNDARY_*. <see cref="Word"/> stops at every UAX #29 boundary, so on both sides of a space; <see cref="WordStart"/> and
/// <see cref="WordEnd"/> (v1.3) only at words that have a letter or digit.
/// </summary>
public enum BoundaryKind : uint { Grapheme = 1, Word = 2, WordStart = 3, WordEnd = 4 }

public enum BoundaryDirection : uint { Previous = 0, Next = 1 }

/// <summary>A failed call. <see cref="Exception.Message"/> is for the user, <see cref="Detail"/> for developers.</summary>
public sealed class BridgeException(int status, string? detail, bool contextLost = false) : Exception(UserText(status, detail))
{
    public int Status { get; } = status;
    public string? Detail { get; } = detail;

    /// <summary>
    /// True after a trap: the context and its documents are gone. NL_E_INTERNAL alone does not mean that; the core also
    /// returns it for a failed save, with the document still open and intact.
    /// </summary>
    public bool ContextLost { get; } = contextLost;

    // nl_ctx_last_error is a sentence for users only for these three; otherwise it is a note about a mistake in the shell.
    private static string UserText(int status, string? detail) =>
        status is NlStatus.Format or NlStatus.Unsupported or NlStatus.Internal && detail is { Length: > 0 } ? detail : NlStatus.Text(status);

    public override string ToString() => $"NL status {Status} ({Detail})\n{base.ToString()}";
}

/// <summary>
/// One core context. Contexts belong to the thread that created them, so there is no finalizer: a finalizer thread
/// could not free one. Always dispose. After a trap nothing but nl_ctx_free is called any more, not even to free a buffer.
/// </summary>
public sealed class NightlifeContext : IDisposable
{
    public const uint AbiMajor = 1, AbiMinor = 1;

    private static readonly UTF8Encoding StrictUtf8 = new(false, true);
    private readonly int _thread = Environment.CurrentManagedThreadId;
    private ulong _handle;
    private bool _lost;

    /// <summary>Version of the loaded core: (major, minor).</summary>
    public static (uint Major, uint Minor) CoreVersion
    {
        get
        {
            var v = Native.AbiVersion();
            if (Native.BloodLastTrapCode() is var trap and not 0) throw Trapped(trap);
            return (v >> 16, v & 0xffff);
        }
    }

    /// <summary>nl_doc_layout_range exists since v1.2. The app works without it, only slower on long documents.</summary>
    public static bool HasLayoutRange => CoreVersion is (AbiMajor, >= 2);

    /// <summary><see cref="BoundaryKind.WordStart"/> and <see cref="BoundaryKind.WordEnd"/> exist since v1.3.</summary>
    public static bool HasWordStops => CoreVersion is (AbiMajor, >= 3);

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
                throw new BridgeException(status, $"needs core {AbiMajor}.{clientMinor}, found {major}.{minor}");
            }
            Check(status);
            if (_handle == 0) throw new BridgeException(NlStatus.Internal, null);
        }
        catch
        {
            Native.BloodThreadLeave();
            throw;
        }
    }

    /// <summary>Every call takes the handle from here, so none reaches the core from another thread or after a trap.</summary>
    internal ulong Handle
    {
        get
        {
            if (_handle == 0) throw new ObjectDisposedException(nameof(NightlifeContext));
            if (Environment.CurrentManagedThreadId != _thread) throw new BridgeException(NlStatus.Thread, "The document core was used from another thread.");
            return !_lost ? _handle : throw new BridgeException(NlStatus.Trap, "called after a trap", contextLost: true);
        }
    }

    /// <summary>False once disposed (the core freed all children with the context) or after a trap.</summary>
    internal bool IsAlive => _handle != 0 && !_lost;

    private static BridgeException Trapped(int code) => new(NlStatus.Trap, $"trap {code}", contextLost: true);

    /// <summary>
    /// The one checked helper every call goes through. Must run directly after the call, on the same thread:
    /// a trapped export returns 0, so only the trap code tells it from success.
    /// </summary>
    internal void Check(int status)
    {
        if (Native.BloodLastTrapCode() is var trap and not 0)
        {
            _lost = true;
            throw Trapped(trap);
        }
        if (status == 0) return;
        throw new BridgeException(status, LastError());
    }

    /// <summary>For clean-up calls: nothing to throw to, but a trap must still be noticed.</summary>
    internal void Release(int status)
    {
        _ = status;
        if (Native.BloodLastTrapCode() != 0) _lost = true;
    }

    private string? LastError()
    {
        if (!IsAlive) return null;
        var status = Native.CtxLastError(_handle, out var buffer);
        Release(status);
        if (_lost || status != 0 || buffer == 0) return null;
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

    /// <summary>Copies a core buffer and frees it, also when the copy fails; unless it trapped, then nl_ctx_free does.</summary>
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
        finally { if (IsAlive) Release(Native.BufFree(_handle, buffer)); }
    }

    /// <summary>Frees the context and everything in it. The one call the core allows after a trap.</summary>
    public void Dispose()
    {
        if (_handle == 0) return;
        if (Environment.CurrentManagedThreadId != _thread) throw new BridgeException(NlStatus.Thread, "The document core must be closed on the thread that opened it.");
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

    /// <summary>
    /// The whole document. Since v1.3 the core refuses this when the reply would be over 64 MiB, so it is only for cores
    /// without <see cref="LayoutRange"/>.
    /// </summary>
    /// <param name="pageWidth">Width of the page, margins included, in milli-points; 0 takes it from the document (v1.1).</param>
    public DisplayList Layout(uint pageWidth)
    {
        _context.Check(Native.Layout(_context.Handle, Handle, pageWidth, out var buffer));
        return _context.Parse(buffer, JsonContext.Default.DisplayList);
    }

    /// <summary>Only the lines and blocks that touch [yFrom, yTo). Needs <see cref="NightlifeContext.HasLayoutRange"/>.</summary>
    public DisplayList LayoutRange(uint pageWidth, ulong yFrom, ulong yTo)
    {
        _context.Check(Native.LayoutRange(_context.Handle, Handle, pageWidth, yFrom, yTo, out var buffer));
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
        if (_context.IsAlive) _context.Release(Native.DocClose(_context.Handle, _handle));
        _handle = 0;
    }
}

/// <summary>
/// One undo step. Disposing without <see cref="Commit"/> restores the document. Since v1.3 every change may be refused with
/// NL_E_UNSUPPORTED, when the document or the paragraph is too large for it; so may the commit.
/// </summary>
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

    /// <summary>
    /// Refused with NL_E_UNSUPPORTED when the result could not be saved correctly. The core has then undone everything and
    /// closed the transaction, so it must not be aborted as well.
    /// </summary>
    public void Commit()
    {
        var status = Native.TxnCommit(_context.Handle, Handle);
        if (status is 0 or NlStatus.Unsupported) _handle = 0;
        _context.Check(status);
    }

    public void Dispose()
    {
        if (_handle == 0) return;
        if (_context.IsAlive) _context.Release(Native.TxnAbort(_context.Handle, _handle));
        _handle = 0;
    }
}
