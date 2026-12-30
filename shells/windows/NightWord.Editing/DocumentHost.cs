using System.Text;
using Nightlife.Interop;

namespace NightWord.Editing;

public enum Recovery { Restored, StartedEmpty }

/// <summary>
/// Owns the core context and the open document, and does the file work. Use it from one thread; only the disk write of
/// <see cref="SaveAsync"/> runs elsewhere.
/// </summary>
public sealed class DocumentHost : IDisposable
{
    private NightlifeContext _context;
    private byte[]? _recoveryPoint;
    private int _recoveryRevision;
    private bool _recoveredUnsaved;

    public DocumentHost()
    {
        _context = new();
        try
        {
            Commands = new(_context.Commands());
            Session = new(_context.NewDocument());
            Fidelity = Session.Document.Fidelity();
        }
        catch
        {
            _context.Dispose();
            throw;
        }
    }

    public CommandTable Commands { get; }
    public EditorSession Session { get; private set; }

    /// <summary>What the core cannot show or edit, as of opening the document.</summary>
    public FidelityReport Fidelity { get; private set; }

    /// <summary>Null until the document has been opened from or saved to a file.</summary>
    public string? FilePath { get; private set; }
    public string DisplayName => FilePath is null ? "Untitled" : Path.GetFileName(FilePath);

    /// <summary>A package with a VBA project is only valid as .docm; other programs refuse it under .docx.</summary>
    public string Extension => Fidelity.HasMacros ? ".docm" : ".docx";

    public bool CanSaveAs(string path) => string.Equals(Path.GetExtension(path), Extension, StringComparison.OrdinalIgnoreCase);

    public bool HasUnsavedChanges => _recoveredUnsaved || Session.Document.IsDirty;

    public void New() => Show(_context.NewDocument(), null, null);

    /// <summary>Opens a document. When the core rejects it the current document stays open.</summary>
    public void Open(byte[] bytes, string path) => Show(_context.OpenDocx(bytes), path, bytes);

    private void Show(NightlifeDocument document, string? path, byte[]? bytes)
    {
        FidelityReport fidelity;
        EditorSession session;
        try
        {
            fidelity = document.Fidelity();
            session = new(document);
            _ = session.CaretRect; // fails here, not while drawing
        }
        catch
        {
            document.Dispose();
            throw;
        }
        Session.Document.Dispose();
        (Session, Fidelity, FilePath) = (session, fidelity, path);
        (_recoveryPoint, _recoveryRevision, _recoveredUnsaved) = (bytes, session.Revision, false);
    }

    /// <summary>
    /// Writes the document to <paramref name="path"/>. The core is told only once the bytes are on disk, so after a failure
    /// the document is still dirty and the old file is intact.
    /// </summary>
    public async Task SaveAsync(string path, Action<string, string>? replace = null)
    {
        if (!CanSaveAs(path)) throw new InvalidOperationException($"This document must be saved as a {Extension} file.");
        var session = Session;
        var revision = session.Revision;
        var bytes = session.Document.SaveDocx();
        await Task.Run(() => AtomicFile.Write(path, bytes, replace));
        if (session != Session) return;
        FilePath = path;
        // Edits made while the file was being written are not in it.
        if (revision != session.Revision) return;
        session.Document.MarkSaved();
        (_recoveryPoint, _recoveryRevision, _recoveredUnsaved) = (bytes, revision, false);
    }

    /// <summary>Remembers the document's current state for <see cref="Recover"/>. Cheap when nothing changed.</summary>
    public void CaptureRecoveryPoint()
    {
        if (_recoveryRevision == Session.Revision) return;
        _recoveryPoint = Session.Document.SaveDocx(); // leaves the dirty state alone since v1.1
        _recoveryRevision = Session.Revision;
    }

    /// <summary>
    /// After a trap the core's context is lost with all its documents. Starts a new one with the last recovery point.
    /// </summary>
    public Recovery Recover()
    {
        try { Restart(_recoveryPoint); }
        catch (BridgeException) when (_recoveryPoint is not null)
        {
            // The document itself brings the core down.
            Restart(null);
        }
        return _recoveryPoint is null ? Recovery.StartedEmpty : Recovery.Restored;
    }

    private void Restart(byte[]? bytes)
    {
        _context.Dispose();
        _context = new();
        var document = bytes is null ? _context.NewDocument() : _context.OpenDocx(bytes);
        Fidelity = document.Fidelity();
        Session = new(document);
        (_recoveryPoint, _recoveryRevision, _recoveredUnsaved) = (bytes, Session.Revision, bytes is not null);
        if (bytes is null) FilePath = null; // never let an empty document overwrite the file
    }

    public void Dispose() => _context.Dispose();
}

/// <summary>Wording for the fidelity banner and the Info page.</summary>
public static class FidelityText
{
    /// <summary>Content controls whose text is shown, but cannot be edited. Reported besides w:sdt.</summary>
    private const string ReadOnlyControl = "w:sdt-read-only";

    private static int Count(FidelityReport report) => report.unsupported?.Length ?? 0;

    public static bool NeedsBanner(FidelityReport report) => Count(report) > 0 || report.content_loss;

    public static string Banner(FidelityReport report)
    {
        var constructs = report.unsupported ?? [];
        var parts = new List<string>();
        if (constructs.Any(c => c.handling == "placeholder-rendered"))
            parts.Add("Some content is visible as a placeholder and preserved on save.");
        if (constructs.Any(c => c.construct == ReadOnlyControl))
            parts.Add("Some text is locked or linked to other data and can't be changed here.");
        if (constructs.Any(c => c.handling is "preserved-verbatim" or "not-rendered" && c.construct != ReadOnlyControl))
            parts.Add("Some content or formatting is not shown here, but preserved on save.");
        if (constructs.Any(c => c.handling == "dropped-on-edit"))
            parts.Add("Some content is lost if you edit the text around it.");
        if (report.content_loss) parts.Add("Saving will lose content from the original file.");
        return string.Join(" ", parts);
    }

    public static string Details(FidelityReport report)
    {
        if (!NeedsBanner(report)) return "Everything in this document can be shown and edited.";
        var text = new StringBuilder(Banner(report)).AppendLine().AppendLine();
        foreach (var c in report.unsupported ?? [])
            text.AppendLine($"{c.construct} × {c.count}: {(c.construct == ReadOnlyControl ? "shown, can't be changed here, preserved on save" : Handling(c.handling))}{(c.location is null ? "" : $" ({c.location})")}");
        return text.ToString().TrimEnd();
    }

    private static string Handling(string? handling) => handling switch
    {
        "placeholder-rendered" => "visible as a placeholder and preserved on save",
        "preserved-verbatim" => "not shown, preserved on save",
        "not-rendered" => "drawn without this formatting, preserved on save",
        "dropped-on-edit" => "lost if you edit the text around it",
        _ => handling ?? "unknown",
    };
}
