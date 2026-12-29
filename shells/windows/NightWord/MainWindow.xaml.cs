using Microsoft.Graphics.Canvas;
using Microsoft.Graphics.Canvas.Text;
using Microsoft.UI;
using Microsoft.UI.Input;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Automation.Provider;
using Microsoft.UI.Xaml.Automation.Text;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Nightlife.Interop;
using System.Globalization;
using System.Text;
using Windows.Storage;
using Windows.Storage.Pickers;
using Windows.UI.Core;
using Windows.UI.Text.Core;
using WinRT.Interop;

namespace NightWord;

public sealed partial class MainWindow : Window
{
    private const float MilliPointToDip = 96f / 72000f;
    private readonly NightlifeContext _ctx = new();
    private NightlifeDocument? _doc;
    private DisplayList? _layout;
    private string? _path;
    private bool _writeFailed;
    private ulong _caretPara;
    private ulong _caretByte;
    private ulong _selectionAnchor;
    private bool _shiftSelecting;
    private CoreTextInput? _ime;
    private DocumentAutomationPeer? _automationPeer;

    public MainWindow()
    {
        InitializeComponent();
        ExtendsContentIntoTitleBar = true;
        SetTitleBar(TitleRow);
        AppWindow.TitleBar.PreferredHeightOption = TitleBarHeightOption.Tall;
        _ime = new CoreTextInput(Root, ReadImeText, ReadImeSelection, CommitImeText, SetImeSelection,
            (start, length, underline) => ApplyImeFormat(start, length, underline));
        var accessibilitySurface = new DocumentAccessibilitySurface(
            ReadAccessibleText, ReadAccessibleSelection, SetAccessibleSelection, SetAccessibleValue)
        { IsHitTestVisible = false };
        Grid.SetRow(accessibilitySurface, 2); Root.Children.Add(accessibilitySurface);
        _automationPeer = accessibilitySurface.Peer;
        AppWindow.Closing += OnAppWindowClosing;
        Closed += (_, _) => { _doc?.Dispose(); _ctx.Dispose(); };
        Root.KeyDown += KeyDown;
        DocumentCanvas.PointerPressed += CanvasPointerPressed;
        DocumentCanvas.SizeChanged += (_, _) => Relayout();
        InstallRegistryAccelerators();
    }

    private void SetDoc(NightlifeDocument doc)
    {
        _doc?.Dispose(); _doc = doc; _path = null; _writeFailed = false;
        _caretPara = _caretByte = _selectionAnchor = 0; Refresh();
    }

    private void Refresh()
    {
        if (_doc is null) return;
        _layout = _doc.Layout((uint)Math.Max(36000, DocumentCanvas.ActualWidth / MilliPointToDip));
        var fidelity = _doc.Fidelity;
        FidelityBanner.IsOpen = (fidelity.unsupported?.Length ?? 0) > 0;
        DocumentCanvas.Invalidate();
        _automationPeer?.RaiseTextChanged();
        _ime?.NotifySelectionChanged();
    }

    private void Relayout() => Refresh();

    private void DocumentCanvas_Draw(CanvasControl sender, CanvasDrawEventArgs args)
    {
        if (_layout?.lines is null) return;
        foreach (var line in _layout.lines)
        foreach (var run in line.runs ?? [])
        {
            var selection = SelectionRange();
            var runStart = (ulong)run.byte_start;
            var runEnd = runStart + (ulong)Encoding.UTF8.GetByteCount(run.text ?? "");
            var selectedStart = Math.Max(selection.start, runStart); var selectedEnd = Math.Min(selection.start + selection.length, runEnd);
            if (selection.length > 0 && (ulong)line.para == _caretPara && selectedEnd > selectedStart && run.advances is not null)
            {
                var boundaries = RuneByteBoundaries(run.text ?? "");
                var from = Array.IndexOf(boundaries, checked((int)(selectedStart - runStart)));
                var to = Array.IndexOf(boundaries, checked((int)(selectedEnd - runStart)));
                if (from >= 0 && to > from)
                {
                    var before = run.advances.Take(Math.Min(from, run.advances.Length)).Sum();
                    var width = run.advances.Skip(Math.Min(from, run.advances.Length)).Take(Math.Min(to - from, run.advances.Length)).Sum();
                    args.DrawingSession.FillRectangle((run.x + before) * MilliPointToDip, (line.baseline - line.h) * MilliPointToDip, width * MilliPointToDip, line.h * MilliPointToDip, Color.FromArgb(100, 70, 90, 200));
                }
            }
            using var format = new CanvasTextFormat
            {
                FontFamily = run.font ?? "Carlito", FontSize = run.size * MilliPointToDip,
                FontWeight = run.b != 0 ? Windows.UI.Text.FontWeights.Bold : Windows.UI.Text.FontWeights.Normal,
                FontStyle = run.i != 0 ? CanvasFontStyle.Italic : CanvasFontStyle.Normal
            };
            using var typography = new CanvasTypography();
            typography.AddFeature(CanvasTypographyFeatureName.Kerning, 0);
            typography.AddFeature(CanvasTypographyFeatureName.StandardLigatures, 0);
            typography.AddFeature(CanvasTypographyFeatureName.ContextualLigatures, 0);
            using var textLayout = new CanvasTextLayout(sender, run.text ?? "", format, Math.Max(run.w * MilliPointToDip, 1), Math.Max(line.h * MilliPointToDip * 2, 1));
            textLayout.SetTypography(0, (run.text ?? "").Length, typography);
            args.DrawingSession.DrawTextLayout(textLayout, run.x * MilliPointToDip, (line.baseline - run.size) * MilliPointToDip, Colors.Black);
        }
        DrawCaret(args.DrawingSession);
    }

    private void DrawCaret(CanvasDrawingSession ds)
    {
        if (_layout?.lines is null) return;
        var point = CaretPosition();
        if (point is null) return;
        ds.DrawLine((float)point.Value.X, (float)point.Value.Y - 15, (float)point.Value.X, (float)point.Value.Y + 3, Colors.Black, 1.25f);
    }

    private Windows.Foundation.Point? CaretPosition()
    {
        foreach (var line in _layout?.lines ?? [])
        foreach (var run in line.runs ?? [])
        {
            if ((ulong)line.para != _caretPara || run.advances is null) continue;
            var boundaries = RuneByteBoundaries(run.text ?? "");
            var byteInRun = _caretByte >= (ulong)run.byte_start ? _caretByte - (ulong)run.byte_start : ulong.MaxValue;
            var index = Array.IndexOf(boundaries, checked((int)Math.Min(byteInRun, int.MaxValue)));
            if (index < 0) continue;
            var advance = run.advances.Take(Math.Min(index, run.advances.Length)).Sum();
            return new Windows.Foundation.Point((run.x + advance) * MilliPointToDip, line.baseline * MilliPointToDip);
        }
        return null;
    }

    private void CanvasPointerPressed(object sender, PointerRoutedEventArgs e)
    {
        DocumentCanvas.Focus(FocusState.Pointer);
        var p = e.GetCurrentPoint(DocumentCanvas).Position;
        var bestDistance = double.MaxValue; (ulong para, ulong offset)? best = null;
        foreach (var line in _layout?.lines ?? [])
        foreach (var run in line.runs ?? [])
        {
            if (run.advances is null) continue;
            var baseline = line.baseline * MilliPointToDip;
            var verticalDistance = Math.Abs(p.Y - baseline);
            var boundaries = RuneByteBoundaries(run.text ?? "");
            var widths = run.advances;
            var cumulative = 0;
            for (var i = 0; i < Math.Min(boundaries.Length, widths.Length + 1); i++)
            {
                var x = (run.x + cumulative) * MilliPointToDip;
                var distance = verticalDistance * verticalDistance + Math.Pow(p.X - x, 2);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = ((ulong)line.para, (ulong)(run.byte_start + boundaries[i]));
                }
                if (i < widths.Length) cumulative += widths[i];
            }
        }
        if (best is { } hit)
        {
            _caretPara = hit.para; _caretByte = hit.offset;
            if (!e.KeyModifiers.HasFlag(VirtualKeyModifiers.Shift)) _selectionAnchor = _caretByte;
            _shiftSelecting = e.KeyModifiers.HasFlag(VirtualKeyModifiers.Shift);
            Refresh();
        }
        e.Handled = true;
    }

    private static int[] RuneByteBoundaries(string text)
    {
        var result = new List<int> { 0 }; var offset = 0;
        foreach (var rune in text.EnumerateRunes()) { offset += rune.Utf8SequenceLength; result.Add(offset); }
        return result.ToArray();
    }

    private async void File_Click(object sender, RoutedEventArgs e) => await ShowBackstageAsync();

    private async Task ShowBackstageAsync()
    {
        var view = new NavigationView { IsBackButtonVisible = NavigationViewBackButtonVisible.Collapsed, IsSettingsVisible = false, PaneDisplayMode = NavigationViewPaneDisplayMode.Left, Width = 540, Height = 420 };
        view.MenuItems.Add(new NavigationViewItem { Content = "New", Tag = "new", Icon = new SymbolIcon(Symbol.Document) });
        view.MenuItems.Add(new NavigationViewItem { Content = "Open", Tag = "open", Icon = new SymbolIcon(Symbol.OpenFile) });
        view.MenuItems.Add(new NavigationViewItem { Content = "Save", Tag = "save", Icon = new SymbolIcon(Symbol.Save) });
        view.MenuItems.Add(new NavigationViewItem { Content = "Save As", Tag = "saveas", Icon = new SymbolIcon(Symbol.SaveAs) });
        view.MenuItems.Add(new NavigationViewItem { Content = "Info", Tag = "info", Icon = new SymbolIcon(Symbol.Help) });
        var content = new StackPanel { Spacing = 12, Padding = new Thickness(16) };
        var info = new TextBlock { TextWrapping = TextWrapping.Wrap };
        content.Children.Add(info); view.Content = content;
        view.SelectionChanged += async (_, args) =>
        {
            if (args.SelectedItem is not NavigationViewItem item) return;
            switch ((string)item.Tag)
            {
                case "new": if (await ConfirmDiscardAsync()) SetDoc(_ctx.NewDocument()); break;
                case "open": if (await ConfirmDiscardAsync()) await OpenAsync(); break;
                case "save": await SaveAsync(); break;
                case "saveas": await SaveAsync(true); break;
                case "info": info.Text = FidelityText(); break;
            }
        };
        var dialog = new ContentDialog { Title = "File", Content = view, CloseButtonText = "Close", XamlRoot = Root.XamlRoot };
        await dialog.ShowAsync();
    }

    private string FidelityText()
    {
        if (_doc is null) return "No document is open.";
        var report = _doc.Fidelity;
        var lines = new List<string> { $"Format: {report.format ?? "unknown"}", $"Fidelity: {report.level ?? "unknown"}", $"Content loss on save: {report.content_loss}" };
        lines.AddRange(report.unsupported?.Select(x => $"{x.construct} — {x.handling} ({x.location})") ?? []);
        return string.Join(Environment.NewLine, lines);
    }

    private async Task<bool> ConfirmDiscardAsync()
    {
        if (_doc?.IsDirty != true && !_writeFailed) return true;
        var dialog = new ContentDialog { Title = "Save changes?", Content = "This document has unsaved changes.", PrimaryButtonText = "Save", SecondaryButtonText = "Discard", CloseButtonText = "Cancel", XamlRoot = Root.XamlRoot };
        var choice = await dialog.ShowAsync();
        if (choice == ContentDialogResult.Primary) { await SaveAsync(); return _doc?.IsDirty != true && !_writeFailed; }
        return choice == ContentDialogResult.Secondary;
    }

    private async void OnAppWindowClosing(AppWindow sender, AppWindowClosingEventArgs args)
    {
        if (_doc?.IsDirty != true && !_writeFailed) return;
        args.Cancel = true;
        var dialog = new ContentDialog { Title = "Save changes?", Content = "This document has unsaved changes.", PrimaryButtonText = "Save", SecondaryButtonText = "Discard", CloseButtonText = "Cancel", XamlRoot = Root.XamlRoot };
        var choice = await dialog.ShowAsync();
        if (choice == ContentDialogResult.Primary)
        {
            await SaveAsync();
            if (_doc?.IsDirty != true && !_writeFailed) Close();
        }
        else if (choice == ContentDialogResult.Secondary) Close();
    }

    private async Task OpenAsync()
    {
        var picker = new FileOpenPicker(); InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this)); picker.FileTypeFilter.Add(".docx"); picker.FileTypeFilter.Add(".docm");
        var file = await picker.PickSingleFileAsync(); if (file is null) return;
        SetDoc(_ctx.OpenDocx(await FileIO.ReadBytesAsync(file))); _path = file.Path;
    }

    private async Task SaveAsync(bool saveAs = false)
    {
        if (_doc is null) return;
        if (_doc.Fidelity.content_loss)
        {
            var warn = new ContentDialog { Title = "Possible content loss", Content = "Saving may remove unsupported document content. Continue?", PrimaryButtonText = "Continue", CloseButtonText = "Cancel", XamlRoot = Root.XamlRoot };
            if (await warn.ShowAsync() != ContentDialogResult.Primary) return;
        }
        StorageFile? file = null;
        if (!saveAs && _path is not null) file = await StorageFile.GetFileFromPathAsync(_path);
        else
        {
            var picker = new FileSavePicker(); InitializeWithWindow.Initialize(picker, WindowNative.GetWindowHandle(this));
            picker.FileTypeChoices.Add("Document", new List<string> { ".docx" }); picker.SuggestedFileName = "Document"; file = await picker.PickSaveFileAsync();
        }
        if (file is null) return;
        var bytes = _doc.SaveDocx(); // ABI currently clears dirty here; retain a shell-side failed-write flag until replacement succeeds.
        var temp = await ApplicationData.Current.TemporaryFolder.CreateFileAsync(Guid.NewGuid() + ".tmp", CreationCollisionOption.ReplaceExisting);
        try
        {
            await FileIO.WriteBytesAsync(temp, bytes);
            await temp.MoveAndReplaceAsync(file);
            _doc.MarkSaved(); _path = file.Path; _writeFailed = false;
        }
        catch { _writeFailed = true; throw; }
    }

    private async void Undo_Click(object sender, RoutedEventArgs e) { _doc?.Undo(); Refresh(); }
    private async void Redo_Click(object sender, RoutedEventArgs e) { _doc?.Redo(); Refresh(); }
    private async void FidelityDetails_Click(InfoBar sender, RoutedEventArgs e)
    {
        var dialog = new ContentDialog { Title = "Document fidelity", Content = FidelityText(), CloseButtonText = "Close", XamlRoot = Root.XamlRoot };
        await dialog.ShowAsync();
    }

    private void InstallRegistryAccelerators()
    {
        foreach (var command in _ctx.Commands())
        {
            if (!TryParseShortcut(command.shortcut?.@default, out var key, out var modifiers)) continue;
            var accelerator = new KeyboardAccelerator { Key = key, Modifiers = modifiers };
            accelerator.Invoked += (sender, args) =>
            {
                switch ((command.id ?? "").ToLowerInvariant())
                {
                    case "file.new": _ = NewFromShortcutAsync(); args.Handled = true; break;
                    case "file.open": _ = OpenFromShortcutAsync(); args.Handled = true; break;
                    case "file.save_as": _ = SaveAsync(true); args.Handled = true; break;
                    case "file.save": _ = SaveAsync(); args.Handled = true; break;
                    case "edit.undo": _doc?.Undo(); Refresh(); args.Handled = true; break;
                    case "edit.redo": _doc?.Redo(); Refresh(); args.Handled = true; break;
                    case "format.bold": SetFormat(1, !SelectionHasFormat(1)); args.Handled = true; break;
                    case "format.italic": SetFormat(2, !SelectionHasFormat(2)); args.Handled = true; break;
                    case "format.underline": SetFormat(4, !SelectionHasFormat(4)); args.Handled = true; break;
                }
            };
            Root.KeyboardAccelerators.Add(accelerator);
        }
    }

    private static bool TryParseShortcut(string? shortcut, out VirtualKey key, out VirtualKeyModifiers modifiers)
    {
        key = VirtualKey.None; modifiers = VirtualKeyModifiers.None;
        if (string.IsNullOrWhiteSpace(shortcut)) return false;
        var pieces = shortcut.Replace("⌘", "Ctrl", StringComparison.Ordinal).Split('+', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
        foreach (var piece in pieces[..^1])
        {
            if (piece.Equals("Ctrl", StringComparison.OrdinalIgnoreCase) || piece.Equals("Control", StringComparison.OrdinalIgnoreCase)) modifiers |= VirtualKeyModifiers.Control;
            else if (piece.Equals("Shift", StringComparison.OrdinalIgnoreCase)) modifiers |= VirtualKeyModifiers.Shift;
            else if (piece.Equals("Alt", StringComparison.OrdinalIgnoreCase)) modifiers |= VirtualKeyModifiers.Menu;
        }
        var token = pieces[^1];
        if (token.Length == 1 && char.IsLetterOrDigit(token[0])) key = Enum.Parse<VirtualKey>(token, true);
        else if (token.StartsWith("F", StringComparison.OrdinalIgnoreCase) && int.TryParse(token[1..], out var f) && f is >= 1 and <= 24) key = (VirtualKey)((int)VirtualKey.F1 + f - 1);
        else if (token.Equals("Delete", StringComparison.OrdinalIgnoreCase)) key = VirtualKey.Delete;
        return key != VirtualKey.None;
    }

    private async Task NewFromShortcutAsync() { if (await ConfirmDiscardAsync()) SetDoc(_ctx.NewDocument()); }
    private async Task OpenFromShortcutAsync() { if (await ConfirmDiscardAsync()) await OpenAsync(); }

    private void KeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (_doc is null) return;
        var shift = InputKeyboardSource.GetKeyStateForCurrentThread(VirtualKey.Shift).HasFlag(CoreVirtualKeyStates.Down);
        if (e.Key == VirtualKey.Back) { DeleteSelectionOrAdjacent(backward: true); e.Handled = true; }
        else if (e.Key == VirtualKey.Delete) { DeleteSelectionOrAdjacent(backward: false); e.Handled = true; }
        else if (e.Key == VirtualKey.Enter) { ReplaceSelection(shift ? "\u000B" : "\n"); e.Handled = true; }
        else if (e.Key is VirtualKey.Left or VirtualKey.Right) { MoveCaret(e.Key == VirtualKey.Left ? -1 : 1, shift); e.Handled = true; }
        else if (e.Key is VirtualKey.Up or VirtualKey.Down) { MoveVertical(e.Key == VirtualKey.Up ? -1 : 1, shift); e.Handled = true; }
    }

    private void MoveCaret(int direction, bool extend)
    {
        var text = _doc!.ParagraphText((int)_caretPara); var boundaries = RuneByteBoundaries(text); var current = Array.IndexOf(boundaries, checked((int)_caretByte));
        if (current < 0) current = 0;
        if (direction < 0 && current == 0 && _caretPara > 0)
        {
            _caretPara--; var previous = _doc.ParagraphText((int)_caretPara); _caretByte = (ulong)Encoding.UTF8.GetByteCount(previous);
            if (!extend) _selectionAnchor = _caretByte; Refresh(); return;
        }
        if (direction > 0 && current == boundaries.Length - 1 && _caretPara + 1 < (ulong)_doc.ParagraphCount)
        {
            _caretPara++; _caretByte = 0; if (!extend) _selectionAnchor = 0; Refresh(); return;
        }
        var next = Math.Clamp(current + direction, 0, boundaries.Length - 1);
        if (!extend) _selectionAnchor = (ulong)boundaries[next]; else _shiftSelecting = true;
        _caretByte = (ulong)boundaries[next]; Refresh();
    }

    private void MoveVertical(int direction, bool extend)
    {
        if (_layout?.lines is null) return;
        var current = _layout.lines.Select((line, index) => (line, index)).FirstOrDefault(x => (ulong)x.line.para == _caretPara && (x.line.runs ?? []).Any(r => _caretByte >= (ulong)r.byte_start && _caretByte <= (ulong)(r.byte_start + Encoding.UTF8.GetByteCount(r.text ?? ""))));
        if (current.line is null) return;
        var targetIndex = Math.Clamp(current.index + direction, 0, _layout.lines.Length - 1); var target = _layout.lines[targetIndex];
        var caretX = CaretPosition()?.X ?? 0; var best = (ulong)target.para; var bestOffset = 0UL; var distance = double.MaxValue;
        foreach (var run in target.runs ?? [])
        {
            if (run.advances is null) continue; var bounds = RuneByteBoundaries(run.text ?? ""); var x = run.x;
            for (var i = 0; i < Math.Min(bounds.Length, run.advances.Length + 1); i++)
            {
                var d = Math.Abs(caretX - x * MilliPointToDip);
                if (d < distance) { distance = d; bestOffset = (ulong)(run.byte_start + bounds[i]); best = (ulong)target.para; }
                if (i < run.advances.Length) x += run.advances[i];
            }
        }
        _caretPara = best; _caretByte = bestOffset; if (!extend) _selectionAnchor = bestOffset; Refresh();
    }

    private (ulong start, ulong length) SelectionRange() => (_caretByte <= _selectionAnchor ? _caretByte : _selectionAnchor, _caretByte <= _selectionAnchor ? _selectionAnchor - _caretByte : _caretByte - _selectionAnchor);

    private void DeleteSelectionOrAdjacent(bool backward)
    {
        var range = SelectionRange();
        if (range.length == 0)
        {
            var text = _doc!.ParagraphText((int)_caretPara); var bounds = RuneByteBoundaries(text); var ix = Array.IndexOf(bounds, checked((int)_caretByte));
            if (ix < 0) return;
            if (backward && ix == 0)
            {
                if (_caretPara == 0) return;
                var previous = _doc!.ParagraphText((int)_caretPara - 1); var previousBytes = Encoding.UTF8.GetByteCount(previous);
                using var join = _doc.BeginTransaction(); join.DeleteText(_caretPara - 1, (ulong)previousBytes, 1); join.Commit();
                _caretPara--; _caretByte = _selectionAnchor = (ulong)previousBytes; Refresh(); return;
            }
            if (!backward && ix >= bounds.Length - 1)
            {
                if (_caretPara + 1 >= (ulong)_doc!.ParagraphCount) return;
                using var join = _doc.BeginTransaction(); join.DeleteText(_caretPara, (ulong)Encoding.UTF8.GetByteCount(text), 1); join.Commit(); Refresh(); return;
            }
            var a = backward ? bounds[ix - 1] : bounds[ix]; var b = backward ? bounds[ix] : bounds[ix + 1]; range = ((ulong)a, (ulong)(b - a));
            if (backward) _caretByte = (ulong)a;
        }
        using var tx = _doc!.BeginTransaction(); tx.DeleteText(_caretPara, range.start, range.length); tx.Commit(); _selectionAnchor = _caretByte = range.start; Refresh();
    }

    private void ReplaceSelection(string text)
    {
        var range = SelectionRange(); using var tx = _doc!.BeginTransaction();
        if (range.length > 0) tx.DeleteText(_caretPara, range.start, range.length);
        tx.InsertText(_caretPara, range.start, text); tx.Commit();
        _caretByte = range.start + (ulong)Encoding.UTF8.GetByteCount(text); _selectionAnchor = _caretByte; Refresh();
    }

    private void ApplyFormat(string id)
    {
        var range = SelectionRange(); if (range.length == 0) return;
        var bit = id.Contains("bold") ? 1u : id.Contains("italic") ? 2u : 4u;
        using var tx = _doc!.BeginTransaction(); tx.SetFormat(_caretPara, range.start, range.length, bit, bit); tx.Commit(); Refresh();
    }

    private void Bold_Click(object sender, RoutedEventArgs e) => SetFormat(1, BoldButton.IsChecked == true);
    private void Italic_Click(object sender, RoutedEventArgs e) => SetFormat(2, ItalicButton.IsChecked == true);
    private void Underline_Click(object sender, RoutedEventArgs e) => SetFormat(4, UnderlineButton.IsChecked == true);
    private void SetFormat(uint bit, bool enabled)
    {
        var range = SelectionRange(); if (_doc is null || range.length == 0) return;
        using var tx = _doc.BeginTransaction(); tx.SetFormat(_caretPara, range.start, range.length, bit, enabled ? bit : 0); tx.Commit(); Refresh();
    }
    private bool SelectionHasFormat(uint bit)
    {
        var selection = SelectionRange();
        var line = _layout?.lines?.FirstOrDefault(x => (ulong)x.para == _caretPara);
        return line?.runs?.Any(x => x.b != 0 && bit == 1 || x.i != 0 && bit == 2 || x.u != 0 && bit == 4) == true && selection.length > 0;
    }

    private void ApplyImeFormat(int start, int length, CoreTextFormatUpdatingEventArgs e)
    {
        var text = _doc?.ParagraphText((int)_caretPara) ?? "";
        var startByte = (ulong)Encoding.UTF8.GetByteCount(text.AsSpan(0, Math.Clamp(start, 0, text.Length)));
        var lengthByte = (ulong)Encoding.UTF8.GetByteCount(text.AsSpan(Math.Clamp(start, 0, text.Length), Math.Clamp(length, 0, text.Length - Math.Clamp(start, 0, text.Length))));
        if (lengthByte == 0) return;
        var bit = e.UnderlineType == CoreTextUnderlineType.None ? 4u : 4u;
        using var tx = _doc!.BeginTransaction(); tx.SetFormat(_caretPara, startByte, lengthByte, bit, e.UnderlineType == CoreTextUnderlineType.None ? 0u : bit); tx.Commit(); Refresh();
    }

    private string ReadImeText() => _doc?.ParagraphText((int)_caretPara) ?? "";
    private CoreTextRange ReadImeSelection()
    {
        var text = ReadImeText();
        return new CoreTextRange(ByteToUtf16(text, _selectionAnchor), ByteToUtf16(text, _caretByte));
    }
    private void CommitImeText(CoreTextRange range, string text)
    {
        if (_doc is null) return;
        var current = ReadImeText();
        var start = Math.Clamp(range.Start, 0, current.Length); var end = Math.Clamp(range.End, start, current.Length);
        var byteStart = (ulong)Encoding.UTF8.GetByteCount(current.AsSpan(0, start)); var byteLength = (ulong)Encoding.UTF8.GetByteCount(current.AsSpan(start, end - start));
        using var tx = _doc.BeginTransaction(); if (byteLength > 0) tx.DeleteText(_caretPara, byteStart, byteLength); tx.InsertText(_caretPara, byteStart, text); tx.Commit();
        _caretByte = _selectionAnchor = byteStart + (ulong)Encoding.UTF8.GetByteCount(text); Refresh();
    }
    private void SetImeSelection(CoreTextRange range)
    {
        if (_doc is null) return; var text = _doc.ParagraphText((int)_caretPara);
        var a = Math.Clamp(range.Start, 0, text.Length); var b = Math.Clamp(range.End, 0, text.Length);
        _selectionAnchor = (ulong)Encoding.UTF8.GetByteCount(text.AsSpan(0, a)); _caretByte = (ulong)Encoding.UTF8.GetByteCount(text.AsSpan(0, b)); Refresh();
    }

    private static int ByteToUtf16(string text, ulong byteOffset)
    {
        var bytes = 0; var chars = 0;
        foreach (var rune in text.EnumerateRunes())
        {
            if ((ulong)bytes >= byteOffset) break;
            bytes += rune.Utf8SequenceLength; chars += rune.Utf16SequenceLength;
        }
        return chars;
    }

    private string ReadAccessibleText()
    {
        if (_doc is null) return "";
        return string.Join("\n", Enumerable.Range(0, _doc.ParagraphCount).Select(_doc.ParagraphText));
    }

    private CoreTextRange ReadAccessibleSelection()
    {
        if (_doc is null) return new CoreTextRange(0, 0);
        return new CoreTextRange(GlobalUtf16Offset(_selectionAnchor), GlobalUtf16Offset(_caretByte));
    }

    private int GlobalUtf16Offset(ulong byteOffset)
    {
        if (_doc is null) return 0;
        var total = 0;
        for (var p = 0; p < (int)_caretPara; p++) total += _doc.ParagraphText(p).Length + 1;
        return total + ByteToUtf16(_doc.ParagraphText((int)_caretPara), byteOffset);
    }

    private void SetAccessibleSelection(CoreTextRange range)
    {
        if (_doc is null) return;
        SetGlobalCaret(range.Start, out var anchorPara, out var anchorByte);
        SetGlobalCaret(range.End, out var caretPara, out var caretByte);
        // G1 selection formatting/edit commands require a single paragraph range.
        if (anchorPara != caretPara) { caretPara = anchorPara; caretByte = anchorByte; }
        _caretPara = (ulong)caretPara; _selectionAnchor = (ulong)anchorByte; _caretByte = (ulong)caretByte; Refresh();
    }

    private void SetGlobalCaret(int utf16Offset, out int paragraph, out int byteOffset)
    {
        paragraph = 0; byteOffset = 0; if (_doc is null) return;
        var left = Math.Max(0, utf16Offset);
        while (paragraph + 1 < _doc.ParagraphCount)
        {
            var text = _doc.ParagraphText(paragraph);
            if (left <= text.Length) { byteOffset = Encoding.UTF8.GetByteCount(text.AsSpan(0, left)); return; }
            left -= text.Length + 1; paragraph++;
        }
        var last = _doc.ParagraphText(paragraph); left = Math.Clamp(left, 0, last.Length); byteOffset = Encoding.UTF8.GetByteCount(last.AsSpan(0, left));
    }

    private void SetAccessibleValue(string value)
    {
        if (_doc is null || _doc.ParagraphCount == 0) return;
        var current = ReadAccessibleText();
        using var tx = _doc.BeginTransaction();
        if (current.Length > 0) tx.DeleteText(0, 0, (ulong)Encoding.UTF8.GetByteCount(current));
        tx.InsertText(0, 0, value); tx.Commit();
        _caretPara = (ulong)(value.Count(c => c == '\n')); var last = value.LastIndexOf('\n');
        _caretByte = _selectionAnchor = (ulong)Encoding.UTF8.GetByteCount(value[(last + 1)..]); Refresh();
    }

}

internal sealed class CoreTextInput
{
    private readonly CoreTextEditContext _context;
    private readonly Func<string> _getText;
    private readonly Func<CoreTextRange> _getSelection;
    private readonly Action<CoreTextRange, string> _commitText;
    private readonly Action<CoreTextRange> _setSelection;
    private readonly Action<int, int, CoreTextFormatUpdatingEventArgs> _format;
    public CoreTextInput(FrameworkElement element, Func<string> getText, Func<CoreTextRange> getSelection, Action<CoreTextRange, string> commitText, Action<CoreTextRange> setSelection, Action<int, int, CoreTextFormatUpdatingEventArgs> format)
    {
        _getText = getText; _getSelection = getSelection; _commitText = commitText; _setSelection = setSelection; _format = format;
        _context = CoreTextServicesManager.GetForCurrentView().CreateEditContext(); _context.InputScope = CoreTextInputScope.Text;
        _context.TextRequested += (_, e) => { e.Request.Text = _getText(); e.Request.Selection = _getSelection(); };
        _context.SelectionRequested += (_, e) => e.Request.Selection = _getSelection();
        _context.TextUpdating += (_, e) => { _commitText(e.Range, e.Text); _context.NotifyTextChanged(e.Range, e.Text.Length); _context.NotifySelectionChanged(_getSelection()); };
        _context.SelectionUpdating += (_, e) => _setSelection(e.Selection);
        _context.FormatUpdating += (_, e) => _format(e.Range.Start, e.Range.End - e.Range.Start, e);
        _context.CompositionCompleted += (_, _) => _context.NotifyTextChanged(new CoreTextRange(0, _getText().Length), _getText().Length);
        _context.FocusRemoved += (_, _) => { };
        element.GotFocus += (_, _) => _context.NotifyFocusEnter(); element.LostFocus += (_, _) => _context.NotifyFocusLeave();
    }
    public void NotifySelectionChanged() => _context.NotifySelectionChanged(_getSelection());
}

internal sealed class DocumentAccessibilitySurface : FrameworkElement
{
    public DocumentAutomationPeer Peer { get; }
    public DocumentAccessibilitySurface(Func<string> text, Func<CoreTextRange> selection, Action<CoreTextRange> setSelection, Action<string> setValue)
    { Peer = new DocumentAutomationPeer(this, text, selection, setSelection, setValue); }
    protected override AutomationPeer OnCreateAutomationPeer() => Peer;
}

internal sealed class DocumentAutomationPeer : FrameworkElementAutomationPeer, ITextProvider, IValueProvider
{
    private readonly Func<string> _text; private readonly Func<CoreTextRange> _selection; private readonly Action<CoreTextRange> _setSelection; private readonly Action<string> _setValue;
    public DocumentAutomationPeer(FrameworkElement owner, Func<string> text, Func<CoreTextRange> selection, Action<CoreTextRange> setSelection, Action<string> setValue) : base(owner) { _text = text; _selection = selection; _setSelection = setSelection; _setValue = setValue; }
    protected override string GetClassNameCore() => "NightWordDocument";
    protected override AutomationControlType GetAutomationControlTypeCore() => AutomationControlType.Edit;
    protected override object? GetPatternCore(PatternInterface patternInterface) => patternInterface switch { PatternInterface.Text => this, PatternInterface.Value => this, _ => base.GetPatternCore(patternInterface) };
    public string Value => _text(); public bool IsReadOnly => false; public void SetValue(string value) => _setValue(value);
    public ITextRangeProvider DocumentRange => new DocumentTextRange(this, 0, _text().Length);
    public SupportedTextSelection SupportedTextSelection => SupportedTextSelection.Single;
    public ITextRangeProvider[] GetSelection() { var s = _selection(); return [new DocumentTextRange(this, s.Start, s.End)]; }
    public ITextRangeProvider[] GetVisibleRanges() => [DocumentRange];
    public ITextRangeProvider RangeFromChild(AutomationElement childElement) => DocumentRange;
    public ITextRangeProvider RangeFromPoint(Windows.Foundation.Point screenLocation) => DocumentRange;
    internal string Text => _text();
    internal IRawElementProviderSimple RawProvider => ProviderFromPeer(this);
    internal void Select(int start, int end) => _setSelection(new CoreTextRange(start, end));
    internal void RaiseTextChanged() { RaisePropertyChangedEvent(ValuePatternIdentifiers.ValueProperty, "", _text()); }
}

internal sealed class DocumentTextRange : ITextRangeProvider
{
    private readonly DocumentAutomationPeer _peer; private int _start; private int _end;
    public DocumentTextRange(DocumentAutomationPeer peer, int start, int end) { _peer = peer; _start = start; _end = end; }
    public ITextRangeProvider Clone() => new DocumentTextRange(_peer, _start, _end);
    public bool Compare(ITextRangeProvider range) => range is DocumentTextRange r && r._peer == _peer && r._start == _start && r._end == _end;
    public int CompareEndpoints(TextPatternRangeEndpoint endpoint, ITextRangeProvider targetRange, TextPatternRangeEndpoint targetEndpoint)
    { if (targetRange is not DocumentTextRange r) throw new ArgumentException(nameof(targetRange)); return Endpoint(endpoint).CompareTo(r.Endpoint(targetEndpoint)); }
    private int Endpoint(TextPatternRangeEndpoint endpoint) => endpoint == TextPatternRangeEndpoint.Start ? _start : _end;
    public void ExpandToEnclosingUnit(TextUnit unit) { if (unit == TextUnit.Document) { _start = 0; _end = _peer.Text.Length; } else if (unit == TextUnit.Character) _end = Math.Min(_peer.Text.Length, Math.Max(_start + 1, _end)); }
    public ITextRangeProvider? FindAttribute(int attributeId, object value, bool backward) => null;
    public ITextRangeProvider? FindText(string text, bool backward, bool ignoreCase)
    { var source = GetText(-1); var comparison = ignoreCase ? StringComparison.CurrentCultureIgnoreCase : StringComparison.CurrentCulture; var i = backward ? source.LastIndexOf(text, comparison) : source.IndexOf(text, comparison); return i < 0 ? null : new DocumentTextRange(_peer, _start + i, _start + i + text.Length); }
    public object GetAttributeValue(int attributeId) => AutomationElement.NotSupported;
    public double[] GetBoundingRectangles() => [];
    public IRawElementProviderSimple[] GetChildren() => [];
    public IRawElementProviderSimple GetEnclosingElement() => _peer.RawProvider;
    public string GetText(int maxLength) { var s = _peer.Text; if (_start > s.Length) return ""; var t = s.Substring(_start, Math.Min(_end, s.Length) - _start); return maxLength >= 0 ? t[..Math.Min(maxLength, t.Length)] : t; }
    public int Move(TextUnit unit, int count) { var old = _start; ExpandToEnclosingUnit(unit); _start = Math.Clamp(_start + count, 0, _peer.Text.Length); _end = _start; return _start - old; }
    public int MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit, int count) { var p = Math.Clamp(Endpoint(endpoint) + count, 0, _peer.Text.Length); if (endpoint == TextPatternRangeEndpoint.Start) _start = Math.Min(p, _end); else _end = Math.Max(p, _start); return count; }
    public void MoveEndpointByRange(TextPatternRangeEndpoint endpoint, ITextRangeProvider targetRange, TextPatternRangeEndpoint targetEndpoint)
    { if (targetRange is not DocumentTextRange r) throw new ArgumentException(nameof(targetRange)); var p = r.Endpoint(targetEndpoint); if (endpoint == TextPatternRangeEndpoint.Start) _start = Math.Min(p, _end); else _end = Math.Max(p, _start); }
    public void Select() => _peer.Select(_start, _end);
    public void AddToSelection() => Select();
    public void RemoveFromSelection() => _peer.Select(_start, _start);
}
