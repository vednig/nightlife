using Microsoft.UI.Composition.SystemBackdrops;
using Microsoft.UI.Input;
using Microsoft.UI.System;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Nightlife.Interop;
using NightWord.Editing;
using Windows.ApplicationModel.DataTransfer;
using Windows.Graphics;
using Windows.Storage.Pickers;
using Windows.System;
using WinRT.Interop;

namespace NightWord;

/// <summary>The window: title bar, ribbon, File view, dialogs, and the commands of the shared registry.</summary>
public sealed partial class MainWindow : Window
{
    private readonly SemaphoreSlim _dialogs = new(1, 1);
    private readonly DispatcherTimer _recoveryTimer = new() { Interval = TimeSpan.FromSeconds(3) };
    private readonly ThemeSettings _theme;
    private DocumentHost? _host;
    private FidelityReport? _shownFidelity;
    private bool _busy, _reporting, _closeConfirmed;

    public MainWindow()
    {
        InitializeComponent();
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(TitleRow);
        AppWindow.TitleBar.PreferredHeightOption = TitleBarHeightOption.Tall; // 48, the height of TitleRow
        TitleRow.SizeChanged += (_, _) => ArrangeTitleBar();
        QuickAccess.SizeChanged += (_, _) => ArrangeTitleBar();

        _theme = ThemeSettings.CreateForWindowId(AppWindow.Id);
        _theme.Changed += (_, _) => DispatcherQueue.TryEnqueue(ApplyTheme);
        Root.ActualThemeChanged += (_, _) => ApplyTheme();
        ApplyTheme();

        Root.PreviewKeyDown += OnPreviewKeyDown;
        Root.Loaded += (_, _) => Start();
        Document.Changed += OnDocumentChanged;
        Document.Failed += Report;
        _recoveryTimer.Tick += (_, _) => CaptureRecoveryPoint();
        AppWindow.Closing += OnClosing;
        Closed += (_, _) =>
        {
            _recoveryTimer.Stop();
            Document.Detach();
            _host?.Dispose();
        };
    }

    private async void Start()
    {
        if (_host is not null) return;
        try { _host = new DocumentHost(); }
        catch (Exception e)
        {
            // Without the core there is nothing to edit with, so say why and leave.
            await MessageAsync("NightWord can't start", e is BridgeException ? e.Message : $"{NlStatus.Text(NlStatus.Version)} {e.Message}");
            _closeConfirmed = true;
            Close();
            return;
        }
        LabelCommands(_host.Commands);
        ShowDocument();
        if (!DocumentView.FontsAreInstalled())
            await MessageAsync("The document font is missing", "Text will look wrong, but documents are not affected. Installing NightWord again should fix this.");
    }

    // ---- Appearance ----

    private void ApplyTheme()
    {
        // Mica needs Windows 11 and is off in high contrast; elsewhere the window gets a solid background.
        var mica = MicaController.IsSupported() && !_theme.HighContrast;
        if (mica != SystemBackdrop is MicaBackdrop) SystemBackdrop = mica ? new MicaBackdrop() : null;
        Root.Background = mica ? null : (Brush)Application.Current.Resources["SolidBackgroundFillColorBaseBrush"];
        Document.Redraw();
    }

    /// <summary>
    /// Keeps clear of the caption buttons and lets clicks through to the quick access buttons.
    /// https://learn.microsoft.com/windows/apps/develop/title-bar
    /// </summary>
    private void ArrangeTitleBar()
    {
        if (TitleRow.XamlRoot is not { } root) return;
        var scale = root.RasterizationScale;
        LeftInset.Width = new GridLength(AppWindow.TitleBar.LeftInset / scale);
        RightInset.Width = new GridLength(AppWindow.TitleBar.RightInset / scale);
        var r = QuickAccess.TransformToVisual(null).TransformBounds(new(0, 0, QuickAccess.ActualWidth, QuickAccess.ActualHeight));
        InputNonClientPointerSource.GetForWindowId(AppWindow.Id).SetRegionRects(NonClientRegionKind.Passthrough,
            [new RectInt32((int)(r.X * scale), (int)(r.Y * scale), (int)Math.Ceiling(r.Width * scale), (int)Math.Ceiling(r.Height * scale))]);
    }

    /// <summary>Names, tooltips and shortcut texts come from the shared registry.</summary>
    private void LabelCommands(CommandTable commands)
    {
        foreach (var (button, id) in new (Control, string)[]
        {
            (QuickSaveButton, CommandIds.Save), (UndoButton, CommandIds.Undo), (RedoButton, CommandIds.Redo),
            (PasteButton, CommandIds.Paste), (CutButton, CommandIds.Cut), (CopyButton, CommandIds.Copy),
            (BoldButton, CommandIds.Bold), (ItalicButton, CommandIds.Italic), (UnderlineButton, CommandIds.Underline),
            (NewButton, CommandIds.New), (OpenButton, CommandIds.Open), (SaveButton, CommandIds.Save),
            (SaveAsButton, CommandIds.SaveAs), (CloseButton, CommandIds.Close),
        })
        {
            var (label, shortcut) = (commands.Label(id), commands.ShortcutText(id));
            AutomationProperties.SetName(button, label);
            AutomationProperties.SetAcceleratorKey(button, shortcut);
            ToolTipService.SetToolTip(button, shortcut.Length > 0 ? $"{label} ({shortcut})" : label);
            if (button is Button { Content: null } plain) plain.Content = label;
        }
    }

    // ---- Document state on screen ----

    private void ShowDocument()
    {
        if (_host is null) return;
        FidelityBanner.IsOpen = false;
        ShowFidelity(opened: true);
        CloseBackstage();
        Document.Attach(_host.Session);
        UpdateChrome();
        Document.FocusInput();
    }

    /// <summary>The banner as the report is now. One the user closed comes back only when an edit starts to lose content.</summary>
    private void ShowFidelity(bool opened = false)
    {
        if (_host is null) return;
        var before = _shownFidelity;
        var report = _shownFidelity = _host.RefreshFidelity();
        FidelityBanner.Message = FidelityText.Banner(report);
        InfoFidelity.Text = FidelityText.Details(report);
        if (!FidelityText.NeedsBanner(report)) FidelityBanner.IsOpen = false;
        else if (opened || (report.content_loss && before is not { content_loss: true })) FidelityBanner.IsOpen = true;
    }

    private void OnDocumentChanged(EditorChange change)
    {
        UpdateChrome();
        // Not restarted while it runs: someone who types without a pause needs recovery points most.
        if (change == EditorChange.Text && !_recoveryTimer.IsEnabled) _recoveryTimer.Start();
    }

    private void UpdateChrome()
    {
        if (_host is null) return;
        try
        {
            BoldButton.IsChecked = _host.Session.HasFormat(TextFormat.Bold);
            ItalicButton.IsChecked = _host.Session.HasFormat(TextFormat.Italic);
            UnderlineButton.IsChecked = _host.Session.HasFormat(TextFormat.Underline);
            var name = _host.HasUnsavedChanges ? $"{_host.DisplayName} (unsaved changes)" : _host.DisplayName;
            Title = TitleText.Text = $"{name} – NightWord";
            Document.DocumentName = _host.DisplayName;
            InfoName.Text = name;
            InfoPath.Text = _host.FilePath ?? "Not saved yet";
        }
        catch (Exception e) { Report(e); }
    }

    private void CaptureRecoveryPoint()
    {
        _recoveryTimer.Stop();
        if (_host is null) return;
        try
        {
            ShowFidelity(); // an edit can cost content; say so within seconds, not only when saving
            _host.CaptureRecoveryPoint();
        }
        catch (BridgeException e) when (!e.ContextLost) { } // no recovery point this time; saving will tell the user why
        catch (Exception e) { Report(e); }
    }

    // ---- Keyboard ----

    /// <summary>
    /// All shortcuts, wherever the focus is. PreviewKeyDown comes before a text box's own Ctrl+Z, Ctrl+B and so on; the
    /// documentation names it as the way to override them:
    /// https://learn.microsoft.com/windows/apps/develop/input/keyboard-accelerators#override-default-keyboard-behavior
    /// </summary>
    private void OnPreviewKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (_host is null || Document.IsComposing) return;
        var modifiers = Keys.Modifiers();
        var backstage = Backstage.Visibility == Visibility.Visible;
        if (e.Key == VirtualKey.Escape && backstage)
        {
            CloseBackstage();
            Document.FocusInput();
            e.Handled = true;
        }
        else if (e.Key == VirtualKey.F6 && !backstage && (modifiers & ~ShortcutModifiers.Shift) == 0)
        {
            // The document keeps Tab for itself, so F6 is the way out of it and back.
            if (Document.HasInputFocus) FileButton.Focus(FocusState.Keyboard);
            else Document.FocusInput(FocusState.Keyboard);
            e.Handled = true;
        }
        else if (_host.Commands.Find(new(modifiers, (int)e.Key)) is { } id && (!backstage || id.StartsWith("file.", StringComparison.Ordinal)))
        {
            Execute(id);
            e.Handled = true;
        }
    }

    // ---- Commands ----

    private void Execute(string id)
    {
        switch (id)
        {
            case CommandIds.New: Run(NewAsync); break;
            case CommandIds.Open: Run(OpenAsync); break;
            case CommandIds.Save: Run(() => SaveAsync(chooseFile: false)); break;
            case CommandIds.SaveAs: Run(() => SaveAsync(chooseFile: true)); break;
            case CommandIds.Close: Run(CloseAsync); break;
            case CommandIds.Undo: Document.Edit(s => s.Undo()); break;
            case CommandIds.Redo: Document.Edit(s => s.Redo()); break;
            case CommandIds.Cut: Document.Edit(s => { if (Copy(s)) s.Erase(BoundaryDirection.Previous); }); break;
            case CommandIds.Copy: Document.Edit(s => Copy(s)); break;
            case CommandIds.Paste: Run(PasteAsync); break;
            case CommandIds.SelectAll: Document.Edit(s => s.SelectAll()); break;
            case CommandIds.Bold: Document.Edit(s => s.ToggleFormat(TextFormat.Bold)); break;
            case CommandIds.Italic: Document.Edit(s => s.ToggleFormat(TextFormat.Italic)); break;
            case CommandIds.Underline: Document.Edit(s => s.ToggleFormat(TextFormat.Underline)); break;
        }
        // A toggle button flips itself when clicked; show what the document says instead.
        UpdateChrome();
    }

    /// <summary>The checked way to run anything that waits: one at a time, and every error ends in a message.</summary>
    private async void Run(Func<Task> command)
    {
        if (_busy || _host is null) return;
        _busy = true;
        try
        {
            Document.CommitTyping();
            await command();
        }
        catch (Exception e) { Report(e); }
        finally { _busy = false; }
        UpdateChrome();
    }

    private async Task NewAsync()
    {
        if (!await ConfirmDiscardAsync()) return;
        _host!.New();
        ShowDocument();
    }

    private async Task OpenAsync()
    {
        var picker = new FileOpenPicker();
        InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
        picker.FileTypeFilter.Add(".docx");
        picker.FileTypeFilter.Add(".docm");
        if (await picker.PickSingleFileAsync() is not { } file) return;
        try
        {
            var bytes = await File.ReadAllBytesAsync(file.Path);
            // Last, so that nothing typed while the file was being read is thrown away unasked.
            if (!await ConfirmDiscardAsync()) return;
            _host!.Open(bytes, file.Path);
        }
        catch (Exception e) when (IsExpected(e))
        {
            await MessageAsync($"Can't open {file.Name}", e.Message);
            return;
        }
        ShowDocument();
    }

    /// <returns>True when the document is on disk.</returns>
    private async Task<bool> SaveAsync(bool chooseFile)
    {
        var host = _host!;
        // Before the file picker, which makes an empty file at a new name even if nothing is saved in the end.
        if (!await host.ConfirmLossAsync(AskAboutLossAsync)) return false;
        var path = chooseFile || host.FilePath is null || !host.CanSaveAs(host.FilePath) ? await ChooseFileAsync() : host.FilePath;
        // Asks again only if there is another loss since.
        if (path is null || !await host.ConfirmLossAsync(AskAboutLossAsync)) return false;
        try { await host.SaveAsync(path); }
        catch (Exception e) when (IsExpected(e))
        {
            await MessageAsync($"Can't save {Path.GetFileName(path)}", $"{e.Message}\n\nYour changes are still open here, and a file that was there before has not been changed.");
            return false;
        }
        ShowFidelity();
        return true;

        async Task<bool> AskAboutLossAsync(string text)
        {
            ShowFidelity();
            var copy = !chooseFile && host.FilePath is not null;
            var answer = await AskAsync("Saving will lose content", text, "Save anyway", "Cancel", copy ? "Save a copy" : null, ContentDialogButton.Close);
            chooseFile |= answer == ContentDialogResult.Secondary;
            return answer != ContentDialogResult.None;
        }
    }

    private async Task<string?> ChooseFileAsync()
    {
        var host = _host!;
        while (true)
        {
            var picker = new FileSavePicker { SuggestedFileName = Path.GetFileNameWithoutExtension(host.DisplayName), DefaultFileExtension = host.Extension };
            InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
            picker.FileTypeChoices.Add(host.Fidelity.HasMacros ? "Macro-enabled document" : "Document", new List<string> { host.Extension });
            if (await picker.PickSaveFileAsync() is not { } file) return null;
            if (host.CanSaveAs(file.Path)) return file.Path;
            var why = host.Fidelity.HasMacros
                ? "This document contains macros. NightWord never runs them but keeps them, and other programs refuse such a file unless its name ends in .docm."
                : "This document's name has to end in .docx.";
            if (await AskAsync("Choose another file name", why, "Choose again", "Cancel") != ContentDialogResult.Primary) return null;
        }
    }

    private async Task CloseAsync()
    {
        if (!await ConfirmDiscardAsync()) return;
        _closeConfirmed = true;
        Close();
    }

    private void OnClosing(AppWindow sender, AppWindowClosingEventArgs args)
    {
        if (_closeConfirmed || _host is null) return;
        // Ask in a command, where dialogs are allowed to wait. While another one runs, its dialog comes first.
        args.Cancel = true;
        Run(CloseAsync);
    }

    private async Task<bool> ConfirmDiscardAsync()
    {
        if (!_host!.HasUnsavedChanges) return true;
        return await AskAsync("Save changes?", $"{_host.DisplayName} has unsaved changes.", "Save", "Cancel", "Don't save") switch
        {
            ContentDialogResult.Primary => await SaveAsync(chooseFile: false),
            ContentDialogResult.Secondary => true,
            _ => false,
        };
    }

    private static bool Copy(EditorSession session)
    {
        if (session.Selection.IsEmpty) return false;
        var package = new DataPackage { RequestedOperation = DataPackageOperation.Copy };
        package.SetText(session.SelectedText(Environment.NewLine));
        Clipboard.SetContent(package);
        return true;
    }

    /// <summary>Plain text only in G1.</summary>
    private async Task PasteAsync()
    {
        var content = Clipboard.GetContent();
        if (!content.Contains(StandardDataFormats.Text)) return;
        var text = await content.GetTextAsync();
        Document.Edit(s => s.Insert(text));
    }

    // ---- Errors and dialogs ----

    /// <summary>What a user can run into with a good core: a bad file, a full disk, a missing permission.</summary>
    private static bool IsExpected(Exception e) => e is IOException or UnauthorizedAccessException or BridgeException { ContextLost: false };

    /// <summary>Shows an error that no command handled itself, and brings the document back if the core went down.</summary>
    internal async void Report(Exception error)
    {
        if (_reporting) return;
        _reporting = true;
        try
        {
            if (error is BridgeException { ContextLost: true } && _host is not null)
            {
                Document.Detach();
                var text = _host.Recover() == Recovery.Restored
                    ? "The document was restored to its state a few seconds before the error. Save it now to be safe."
                    : "The document could not be restored. If it has a file, open it again to go back to the last saved version.";
                ShowDocument();
                await MessageAsync("Something went wrong in this document", text);
            }
            // Refused, not failed: too large, or locked, or a kind of file the core does not read. Its sentence says which.
            else if (error is BridgeException { Status: NlStatus.Unsupported }) await MessageAsync("NightWord can't do that", error.Message);
            else await MessageAsync("Something went wrong", error.Message);
        }
        catch (Exception)
        {
            // Not even recovery worked. The window stays up so the text can still be read; nothing is written to disk.
            FidelityBanner.Severity = InfoBarSeverity.Error;
            FidelityBanner.Message = "NightWord can't continue. Close the window and start it again.";
            FidelityBanner.IsOpen = true;
            _closeConfirmed = true; // asking to save would fail as well
        }
        finally { _reporting = false; }
    }

    private Task MessageAsync(string title, string text) => AskAsync(title, text, primary: null, close: "OK");

    /// <summary>The only place that opens a dialog. WinUI allows one per window at a time, so they queue.</summary>
    private async Task<ContentDialogResult> AskAsync(string title, string text, string? primary, string close, string? secondary = null, ContentDialogButton? standard = null)
    {
        await _dialogs.WaitAsync();
        try
        {
            return await new ContentDialog
            {
                Title = title,
                Content = new ScrollViewer { Content = new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, IsTextSelectionEnabled = true } },
                PrimaryButtonText = primary ?? "",
                SecondaryButtonText = secondary ?? "",
                CloseButtonText = close,
                DefaultButton = standard is { } button ? button : primary is null ? ContentDialogButton.Close : ContentDialogButton.Primary,
                XamlRoot = Root.XamlRoot,
            }.ShowAsync();
        }
        finally { _dialogs.Release(); }
    }

    private void CloseBackstage()
    {
        Backstage.Visibility = Visibility.Collapsed;
        Workspace.Visibility = Visibility.Visible;
    }

    // ---- Buttons ----

    private void File_Click(object sender, RoutedEventArgs e)
    {
        Document.CommitTyping();
        UpdateChrome();
        try { ShowFidelity(); }
        catch (Exception error)
        {
            Report(error);
            return;
        }
        Workspace.Visibility = Visibility.Collapsed;
        Backstage.Visibility = Visibility.Visible;
        BackButton.Focus(FocusState.Programmatic);
    }

    private void Back_Click(object sender, RoutedEventArgs e)
    {
        CloseBackstage();
        Document.FocusInput();
    }

    private void FidelityDetails_Click(object sender, RoutedEventArgs e) =>
        Run(() => MessageAsync("Document fidelity", FidelityText.Details(_host!.RefreshFidelity())));

    private void New_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.New);
    private void Open_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Open);
    private void Save_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Save);
    private void SaveAs_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.SaveAs);
    private void Close_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Close);
    private void Undo_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Undo);
    private void Redo_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Redo);
    private void Cut_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Cut);
    private void Copy_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Copy);
    private void Paste_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Paste);
    private void Bold_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Bold);
    private void Italic_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Italic);
    private void Underline_Click(object sender, RoutedEventArgs e) => Execute(CommandIds.Underline);
}
