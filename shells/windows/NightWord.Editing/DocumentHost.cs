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
    private int _fidelityRevision;
    // What the recovery point's bytes no longer have, and what had gone before the last recovery. The core cannot know:
    // to it, such a document was opened that way.
    private UnsupportedConstruct[] _recoveryLosses = [], _earlierLosses = [];
    // The report says of a loss only what kind it is and how many there are. Those counts never go down but by an undo, so as
    // long as there was none, the same counts are the same losses. After one they may be others, and the agreement is void.
    private (string Loss, int Rewinds)? _agreedLoss;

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

    /// <summary>
    /// What the core cannot show or edit, and what saving loses, as of the last <see cref="RefreshFidelity"/>. Edits change it.
    /// </summary>
    public FidelityReport Fidelity { get; private set; }

    /// <summary>
    /// Reads the report again if the text has changed. Not for every key: on a document of 150,000 paragraphs it takes 0.2 s.
    /// </summary>
    public FidelityReport RefreshFidelity()
    {
        if (_fidelityRevision == Session.Revision) return Fidelity;
        var report = Session.Document.Fidelity();
        if (_earlierLosses.Length > 0) report = report with { content_loss = true, unsupported = [.. report.unsupported ?? [], .. _earlierLosses] };
        (Fidelity, _fidelityRevision) = (report, Session.Revision);
        return report;
    }

    /// <summary>
    /// Goes before every save. When saving would lose content that the file had, asks with a text that says what; a loss the
    /// user has agreed to is not asked about again until there is another one or an undo or redo, after which it may be another.
    /// </summary>
    /// <returns>False when the user does not want to save.</returns>
    public async Task<bool> ConfirmLossAsync(Func<string, Task<bool>> ask)
    {
        var session = Session;
        while (LossToConfirm() is { } loss)
        {
            if (!await ask(FidelityText.LossWarning(Fidelity)) || session != Session) return false;
            _agreedLoss = loss;
        }
        return true;
    }

    private (string Loss, int Rewinds)? LossToConfirm() =>
        FidelityText.Loss(RefreshFidelity()) is { } loss && (loss, Session.Rewinds) != _agreedLoss ? (loss, Session.Rewinds) : null;

    private static UnsupportedConstruct[] Losses(FidelityReport report) => !report.content_loss ? []
        : FidelityText.Lost(report) is { Length: > 0 } lost ? lost : [new("content", 1, FidelityText.Dropped, null)];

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
        (_fidelityRevision, _recoveryLosses, _earlierLosses, _agreedLoss) = (session.Revision, [], [], null);
    }

    /// <summary>
    /// Writes the document to <paramref name="path"/>. The core is told only once the bytes are on disk, so after a failure
    /// the document is still dirty and the old file is intact. Ask <see cref="ConfirmLossAsync"/> first: a loss the user has
    /// not agreed to is not written.
    /// </summary>
    public async Task SaveAsync(string path, Action<string, string>? replace = null)
    {
        if (!CanSaveAs(path)) throw new InvalidOperationException($"This document must be saved as a {Extension} file.");
        if (LossToConfirm() is not null) throw new InvalidOperationException("Saving would lose content. Save again to see what.");
        var losses = Losses(Fidelity);
        var session = Session;
        var revision = session.Revision;
        var bytes = session.Document.SaveDocx();
        await Task.Run(() => AtomicFile.Write(path, bytes, replace));
        if (session != Session) return;
        FilePath = path;
        // Edits made while the file was being written are not in it.
        if (revision != session.Revision) return;
        session.Document.MarkSaved();
        (_recoveryPoint, _recoveryRevision, _recoveryLosses, _recoveredUnsaved) = (bytes, revision, losses, false);
    }

    /// <summary>Remembers the document's current state for <see cref="Recover"/>. Cheap when nothing changed.</summary>
    public void CaptureRecoveryPoint()
    {
        if (_recoveryRevision == Session.Revision) return;
        var losses = Losses(RefreshFidelity());
        _recoveryPoint = Session.Document.SaveDocx(); // leaves the dirty state alone
        (_recoveryRevision, _recoveryLosses) = (Session.Revision, losses);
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
        Session = new(document);
        if (bytes is null) _recoveryLosses = [];
        _earlierLosses = _recoveryLosses;
        _agreedLoss = null; // what was agreed to may have come after the recovery point
        _fidelityRevision = -1;
        RefreshFidelity();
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

    /// <summary>Tracked insertions whose text was changed here. The text is kept, so the core does not count it as a loss.</summary>
    private const string Attribution = "w:ins-attribution";

    internal const string Dropped = "dropped-on-edit";

    internal static UnsupportedConstruct[] Lost(FidelityReport report) =>
        [.. (report.unsupported ?? []).Where(c => c.handling == Dropped && c.construct != Attribution)];

    /// <summary>What saving loses, as a text to compare with; null when nothing is lost.</summary>
    internal static string? Loss(FidelityReport report) =>
        report.content_loss ? string.Join("\n", Lost(report).Select(c => $"{c.construct} {c.count} {c.location}")) : null;

    /// <summary>The question before a save that loses content.</summary>
    public static string LossWarning(FidelityReport report)
    {
        var text = new StringBuilder("Your changes removed something from the original file that can't be kept:").AppendLine().AppendLine();
        foreach (var c in Lost(report)) text.AppendLine($"•  {Name(c.construct)} × {c.count}");
        if (Lost(report).Length == 0) text.AppendLine("•  content that this version does not know");
        return text.AppendLine().Append("If you save, it is gone from the file. To keep the original, save a copy, or cancel and undo the change.").ToString();
    }

    private static string Name(string? construct) => construct switch
    {
        "w:pPrChange" => "Tracked change of a paragraph's format (w:pPrChange)",
        "w:rPrChange" => "Tracked change of a text's format (w:rPrChange)",
        "digital-signature" => "Digital signature",
        _ => construct ?? "Unknown content",
    };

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
        if (report.content_loss) parts.Add("Your changes removed something from the original file that can't be kept. A saved file will not have it.");
        if (constructs.Any(c => c.construct == Attribution))
            parts.Add("You changed text in a tracked insertion. It is still marked as written by the insertion's author.");
        return string.Join(" ", parts);
    }

    public static string Details(FidelityReport report)
    {
        if (!NeedsBanner(report)) return "Everything in this document can be shown and edited.";
        var text = new StringBuilder(Banner(report)).AppendLine().AppendLine();
        foreach (var c in report.unsupported ?? [])
            text.AppendLine($"{c.construct} × {c.count}: {Handling(c)}{(c.location is null ? "" : $" ({c.location})")}");
        return text.ToString().TrimEnd();
    }

    private static string Handling(UnsupportedConstruct c) => c.construct switch
    {
        ReadOnlyControl => "shown, can't be changed here, preserved on save",
        Attribution => "changed by you, still marked as written by the insertion's author",
        _ => Handling(c.handling),
    };

    private static string Handling(string? handling) => handling switch
    {
        "placeholder-rendered" => "visible as a placeholder and preserved on save",
        "preserved-verbatim" => "not shown, preserved on save",
        "not-rendered" => "drawn without this formatting, preserved on save",
        Dropped => "removed by your changes, not in a saved file",
        _ => handling ?? "unknown",
    };
}
