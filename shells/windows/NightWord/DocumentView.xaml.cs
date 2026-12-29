using System.Numerics;
using System.Text;
using Microsoft.Graphics.Canvas;
using Microsoft.Graphics.Canvas.Text;
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI.Input;
using Microsoft.UI.Text;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Nightlife.Interop;
using NightWord.Editing;
using Windows.Foundation;
using Windows.System;
using Windows.UI;
using Windows.UI.Core;
using Windows.UI.ViewManagement;

namespace NightWord;

/// <summary>
/// The page: draws the core's display list with Win2D (DirectWrite), and turns keys, text input and the pointer into
/// <see cref="EditorSession"/> commands.
/// </summary>
/// <remarks>
/// Text input goes through <see cref="DocumentInputBox"/>, a real WinUI TextBox that is empty except while text is on its way
/// into the document. CoreTextServicesManager, the usual route for custom editors, is not an option here: Microsoft lists it
/// as supported in desktop apps only on Windows Insider Preview builds
/// (https://learn.microsoft.com/windows/apps/desktop/modernize/winrt-api-desktop-app-support#classes-with-an-xxxforcurrentview-method).
/// A TextBox brings dead keys, IMEs, the emoji panel and the touch keyboard on every Windows version WinUI 3 supports.
/// Consequence: an IME sees only the text being composed, not the document around it.
/// </remarks>
public sealed partial class DocumentView : UserControl
{
    private readonly UISettings _settings = new();
    private readonly DispatcherTimer _blink = new();
    private readonly Dictionary<TextFormat, CanvasTextFormat> _formats = [];
    private EditorSession? _session;
    private PageView? _page;
    private readonly Dictionary<Rune, bool> _inFont = [];
    private CanvasFontSet? _carlito;
    private DisplayGeometry? _placed;
    private AccessibleText? _accessible;
    private bool _dragging, _flushQueued;

    public DocumentView()
    {
        InitializeComponent();
        InputBox.View = this;
        ProtectedCursor = InputSystemCursor.Create(InputSystemCursorShape.IBeam);

        InputBox.PreviewKeyDown += OnPreviewKeyDown;
        InputBox.TextChanged += (_, _) => QueueCommit();
        InputBox.TextCompositionStarted += (_, _) => SetComposing(true);
        InputBox.TextCompositionEnded += (_, _) => { SetComposing(false); QueueCommit(); };
        InputBox.GotFocus += (_, _) => { FocusRing.Visibility = Visibility.Visible; ShowCaret(); };
        InputBox.LostFocus += (_, _) => { FocusRing.Visibility = Visibility.Collapsed; ShowCaret(); };

        Surface.PointerPressed += OnPointerPressed;
        Surface.PointerMoved += OnPointerMoved;
        Surface.PointerReleased += (_, e) => EndDrag(e);
        Surface.PointerCaptureLost += (_, _) => _dragging = false;
        Surface.Tapped += OnTapped;
        Surface.DoubleTapped += OnDoubleTapped;

        Scroller.ViewChanged += (_, _) => Guard(() => ShowPlaceholders());
        Scroller.SizeChanged += (_, _) => Guard(() => ShowPlaceholders());
        _blink.Tick += (_, _) => CaretMark.Opacity = 1 - CaretMark.Opacity;
        _settings.TextScaleFactorChanged += (_, _) => DispatcherQueue.TryEnqueue(() => Guard(Rearrange));
        Unloaded += (_, _) => _blink.Stop();
    }

    public event Action<EditorChange>? Changed;

    /// <summary>An error while handling input or drawing. The view stays usable unless the core's context is lost.</summary>
    public event Action<Exception>? Failed;

    // ---- Theme. Set from XAML with ThemeResource, so they change with the theme. ----

    public static readonly DependencyProperty DeskProperty = Theme(nameof(Desk));
    public static readonly DependencyProperty SheetProperty = Theme(nameof(Sheet));
    public static readonly DependencyProperty SheetBorderProperty = Theme(nameof(SheetBorder));
    public static readonly DependencyProperty InkProperty = Theme(nameof(Ink));
    public static readonly DependencyProperty SelectionFillProperty = Theme(nameof(SelectionFill));
    public static readonly DependencyProperty SelectedInkProperty = Theme(nameof(SelectedInk));
    public static readonly DependencyProperty PlaceholderFillProperty = Theme(nameof(PlaceholderFill));
    public static readonly DependencyProperty PlaceholderBorderProperty = Theme(nameof(PlaceholderBorder));

    public Brush? Desk { get => (Brush?)GetValue(DeskProperty); set => SetValue(DeskProperty, value); }
    public Brush? Sheet { get => (Brush?)GetValue(SheetProperty); set => SetValue(SheetProperty, value); }
    public Brush? SheetBorder { get => (Brush?)GetValue(SheetBorderProperty); set => SetValue(SheetBorderProperty, value); }
    public Brush? Ink { get => (Brush?)GetValue(InkProperty); set => SetValue(InkProperty, value); }
    public Brush? SelectionFill { get => (Brush?)GetValue(SelectionFillProperty); set => SetValue(SelectionFillProperty, value); }
    public Brush? SelectedInk { get => (Brush?)GetValue(SelectedInkProperty); set => SetValue(SelectedInkProperty, value); }
    public Brush? PlaceholderFill { get => (Brush?)GetValue(PlaceholderFillProperty); set => SetValue(PlaceholderFillProperty, value); }
    public Brush? PlaceholderBorder { get => (Brush?)GetValue(PlaceholderBorderProperty); set => SetValue(PlaceholderBorderProperty, value); }

    private static DependencyProperty Theme(string name) => DependencyProperty.Register(name, typeof(Brush), typeof(DocumentView),
        new PropertyMetadata(null, (view, _) => ((DocumentView)view).Redraw()));

    private static Color ColorOf(Brush? brush) => brush is SolidColorBrush solid ? solid.Color : default;

    /// <summary>Repaints in the current theme. Needed as well when a contrast theme changes its colours but not the brushes.</summary>
    public void Redraw()
    {
        CaretMark.Fill = Ink;
        PageCanvas.Invalidate();
        foreach (var child in PlaceholderLayer.Children)
            if (child is Border { Child: TextBlock label } box) (box.Background, box.BorderBrush, label.Foreground) = (PlaceholderFill, PlaceholderBorder, Ink);
    }

    // ---- Document ----

    public string DocumentName
    {
        get => AutomationProperties.GetName(InputBox);
        set
        {
            AutomationProperties.SetName(InputBox, value);
            AutomationProperties.SetHelpText(InputBox, "Document text. Press F6 to go to the ribbon.");
        }
    }

    public void Attach(EditorSession session)
    {
        Detach();
        _page = null;
        _session = session;
        session.Changed += OnSessionChanged;
        Guard(Rearrange);
        Scroller.ChangeView(0, 0, null, disableAnimation: true);
        Peer?.TextChanged();
    }

    /// <summary>Lets go of the session, for example because the core that holds it is gone.</summary>
    public void Detach()
    {
        if (_session is not null) _session.Changed -= OnSessionChanged;
        _session = null;
        _accessible = null;
    }

    /// <summary>
    /// Runs an editing command after any text still on its way in. Does nothing during an IME composition: moving the caret
    /// away would put the finished text in the wrong place.
    /// </summary>
    public void Edit(Action<EditorSession> command)
    {
        if (IsComposing) return;
        CommitTyping();
        Guard(() => { if (_session is { } session) command(session); });
    }

    private void Guard(Action action)
    {
        try { action(); }
        catch (Exception e)
        {
            if (e is BridgeException { ContextLost: true }) Detach();
            Failed?.Invoke(e);
        }
    }

    private void OnSessionChanged(EditorChange change)
    {
        if (change == EditorChange.Text) Rearrange();
        else PageCanvas.Invalidate();
        PlaceCaret();
        ScrollToCaret();
        if (change == EditorChange.Text) Peer?.TextChanged();
        Peer?.SelectionChanged();
        Changed?.Invoke(change);
    }

    /// <summary>The layout of what the viewport shows now, or of the document's top before anything was shown.</summary>
    private DisplayGeometry? OnScreen()
    {
        if (_session is null) return null;
        if (_page is not { } page) return _session.Show(0, 1_000_000);
        return _session.Show(page.ToLayout(0, Scroller.VerticalOffset).Y, page.ToLayout(0, Scroller.VerticalOffset + Scroller.ViewportHeight).Y);
    }

    /// <summary>Sizes the canvas to the pages and lays the placeholders over them.</summary>
    private void Rearrange()
    {
        if (_session is null) return;
        var page = new PageView(OnScreen()!.Display, zoom: _settings.TextScaleFactor);
        if (_page?.Scale != page.Scale) ClearFormats();
        _page = page;
        Surface.Width = PageCanvas.Width = page.Width;
        Surface.Height = PageCanvas.Height = page.Height;

        ShowPlaceholders();
        Redraw();
        PlaceCaret();
    }

    /// <summary>The layout may cover only the surroundings of the viewport, so this follows it.</summary>
    private void ShowPlaceholders()
    {
        if (_page is not { } page || OnScreen() is not { } geometry || geometry == _placed) return;
        _placed = geometry;
        var display = geometry.Display;
        var (left, right) = (display.page.margin, display.page.margins?.right ?? display.page.margin);
        PlaceholderLayer.Children.Clear();
        foreach (var block in display.blocks ?? [])
        {
            var r = page.Rect(new(left, block.y, display.page.w - left - right, block.h));
            var name = block.label ?? $"{block.kind} — not editable in this version";
            var label = new TextBlock
            {
                Text = name, Foreground = Ink, FontSize = 12 * page.Scale / PointToDip, IsTextScaleFactorEnabled = false,
                TextTrimming = TextTrimming.CharacterEllipsis, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
            };
            var box = new Border { Width = r.Width, Height = r.Height, BorderThickness = new Thickness(1), Background = PlaceholderFill, BorderBrush = PlaceholderBorder, Child = label };
            Canvas.SetLeft(box, r.X);
            Canvas.SetTop(box, r.Y);
            PlaceholderLayer.Children.Add(box);
        }
    }

    /// <summary>96/72000: device-independent pixels per milli-point at 100 %.</summary>
    private const double PointToDip = 96.0 / 72_000;

    // ---- Drawing ----

    private void PageCanvas_RegionsInvalidated(CanvasVirtualControl sender, CanvasRegionsInvalidatedEventArgs args) => Guard(() =>
    {
        foreach (var region in args.InvalidatedRegions)
        {
            using var ds = sender.CreateDrawingSession(region);
            Draw(ds, region);
        }
    });

    private void Draw(CanvasDrawingSession ds, Rect region)
    {
        ds.Clear(ColorOf(Desk));
        if (_session is null || _page is not { } page) return;
        foreach (var sheet in page.Sheets())
        {
            var r = new Rect(sheet.X, sheet.Y, sheet.Width, sheet.Height);
            ds.FillRectangle(r, ColorOf(Sheet));
            ds.DrawRectangle(r, ColorOf(SheetBorder), 1);
        }
        var geometry = _session.Covering(page.ToLayout(0, region.Top).Y, page.ToLayout(0, region.Bottom).Y + 1);
        var lines = geometry.Display.lines;
        var selected = geometry.Rectangles(_session.Selection).ToDictionary(r => r.Y);
        var last = page.ToLayout(0, region.Bottom).Y;
        for (var i = Math.Max(0, geometry.LineAtY(page.ToLayout(0, region.Top).Y) - 1); i < lines.Length && lines[i].y <= last; i++)
        {
            DrawLine(ds, page, lines[i], ColorOf(Ink));
            if (!selected.TryGetValue(lines[i].y, out var selection)) continue;
            // Selected text has its own colour, so it is drawn a second time inside the selection.
            var v = page.Rect(selection);
            var clip = new Rect(v.X, v.Y, v.Width, v.Height);
            using var layer = ds.CreateLayer(1, clip);
            ds.FillRectangle(clip, ColorOf(SelectionFill));
            DrawLine(ds, page, lines[i], ColorOf(SelectedInk));
        }
    }

    private void DrawLine(CanvasDrawingSession ds, PageView page, DisplayLine line, Color ink)
    {
        foreach (var run in line.runs)
        {
            // The core gives tabs runs of their own and has already advanced past them.
            if (run.text.Length == 0 || run.text == "\t") continue;
            foreach (var (text, x) in DrawnText.Pieces(run, FontHas)) DrawPiece(ds, page, run, line.baseline, text, x, ink);
        }
    }

    private void DrawPiece(CanvasDrawingSession ds, PageView page, DisplayRun run, long baseline, string text, long x, Color ink)
    {
        using var layout = new CanvasTextLayout(ds, text, FormatFor(run, page), 0, 0);
        // The core adds up plain advances, so nothing may change a glyph's width.
        using var typography = new CanvasTypography();
        typography.AddFeature(CanvasTypographyFeatureName.Kerning, 0);
        typography.AddFeature(CanvasTypographyFeatureName.StandardLigatures, 0);
        typography.AddFeature(CanvasTypographyFeatureName.ContextualLigatures, 0);
        layout.SetTypography(0, text.Length, typography);
        if (run.u != 0) layout.SetUnderline(0, text.Length, true);
        var top = page.Y(baseline) - layout.LineMetrics[0].Baseline;
        ds.DrawTextLayout(layout, new Vector2((float)page.X(x), (float)top), ink);
    }

    /// <summary>The four faces cover the same characters, so the regular one answers for all.</summary>
    private bool FontHas(Rune rune)
    {
        if (_inFont.TryGetValue(rune, out var known)) return known;
        _carlito ??= new CanvasFontSet(new Uri(CarlitoFile(TextFormat.None)));
        return _inFont[rune] = _carlito.Fonts.Count > 0 && _carlito.Fonts[0].HasCharacter((uint)rune.Value);
    }

    /// <summary>
    /// Each Carlito face is loaded from its own packaged file, so DirectWrite never has to fake bold or italic, which would
    /// change the widths. https://microsoft.github.io/Win2D/WinUI3/html/P_Microsoft_Graphics_Canvas_Text_CanvasTextFormat_FontFamily.htm
    /// </summary>
    private CanvasTextFormat FormatFor(DisplayRun run, PageView page)
    {
        var style = EditorSession.FormatOf(run) & ~TextFormat.Underline;
        if (_formats.TryGetValue(style, out var known) && Math.Abs(known.FontSize - run.size * page.Scale) < 0.001) return known;
        known?.Dispose();
        return _formats[style] = new CanvasTextFormat
        {
            FontFamily = CarlitoFile(style) + "#Carlito",
            FontSize = (float)(run.size * page.Scale),
            FontWeight = style.HasFlag(TextFormat.Bold) ? FontWeights.Bold : FontWeights.Normal,
            FontStyle = style.HasFlag(TextFormat.Italic) ? Windows.UI.Text.FontStyle.Italic : Windows.UI.Text.FontStyle.Normal,
            WordWrapping = CanvasWordWrapping.NoWrap,
        };
    }

    private static string CarlitoFile(TextFormat style) => "ms-appx:///Assets/Fonts/Carlito-" + style switch
    {
        TextFormat.Bold => "Bold",
        TextFormat.Italic => "Italic",
        TextFormat.Bold | TextFormat.Italic => "BoldItalic",
        _ => "Regular",
    } + ".ttf";

    /// <summary>
    /// A wrong font URI does not fail, it silently draws in another font whose widths do not match the core's. So check.
    /// </summary>
    public static bool FontsAreInstalled()
    {
        foreach (var style in new[] { TextFormat.None, TextFormat.Bold, TextFormat.Italic, TextFormat.Bold | TextFormat.Italic })
        {
            using var fonts = new CanvasFontSet(new Uri(CarlitoFile(style)));
            if (fonts.Fonts.Count == 0 || !fonts.Fonts[0].FamilyNames.Values.Contains("Carlito")) return false;
        }
        return true;
    }

    private void ClearFormats()
    {
        foreach (var format in _formats.Values) format.Dispose();
        _formats.Clear();
    }

    // ---- Caret ----

    private void PlaceCaret()
    {
        if (_session is null || _page is not { } page) return;
        var caret = page.Rect(_session.CaretRect);
        CaretMark.Width = Math.Max(1.5, _settings.CaretWidth);
        CaretMark.Height = InputBox.Height = caret.Height;
        InputBox.FontSize = _session.CaretRun.size * page.Scale;
        InputBox.Width = Math.Max(48, page.Width - 2 * PageView.Gap - caret.X);
        Canvas.SetLeft(CaretMark, caret.X);
        Canvas.SetTop(CaretMark, caret.Y);
        Canvas.SetLeft(InputBox, caret.X);
        Canvas.SetTop(InputBox, caret.Y);
        ShowCaret();
    }

    private void ShowCaret()
    {
        var visible = HasInputFocus && !IsComposing && _session?.Selection.IsEmpty == true;
        CaretMark.Visibility = visible ? Visibility.Visible : Visibility.Collapsed;
        CaretMark.Opacity = 1;
        _blink.Stop();
        // The system uses 0 or the largest value for "do not blink".
        if (!visible || _settings.CaretBlinkRate is 0 or > 10_000) return;
        _blink.Interval = TimeSpan.FromMilliseconds(_settings.CaretBlinkRate);
        _blink.Start();
    }

    private void ScrollToCaret()
    {
        if (_session is null || _page is not { } page) return;
        var caret = page.Rect(_session.CaretRect);
        ScrollTo(caret.X, caret.Y, caret.Height);
    }

    private void ScrollTo(double x, double y, double height)
    {
        const double room = 16;
        // Surface is centred when the window is wider than the page; then there is nothing to scroll sideways.
        var left = Fit(Scroller.HorizontalOffset, Scroller.ViewportWidth, x, 0);
        var top = Fit(Scroller.VerticalOffset, Scroller.ViewportHeight, y, height);
        if (left != Scroller.HorizontalOffset || top != Scroller.VerticalOffset) Scroller.ChangeView(left, top, null, disableAnimation: true);

        static double Fit(double offset, double viewport, double at, double size) =>
            viewport <= 0 || (at - room >= offset && at + size + room <= offset + viewport) ? offset
            : at - room < offset ? Math.Max(0, at - room)
            : at + size + room - viewport;
    }

    // ---- Focus and text input ----

    public bool HasInputFocus => InputBox.FocusState != FocusState.Unfocused;

    public bool IsComposing { get; private set; }

    public void FocusInput(FocusState how = FocusState.Programmatic) => InputBox.Focus(how);

    /// <summary>
    /// While an IME composes, the box itself shows the composition over the page, with the IME's own underlines. Nothing of
    /// that reaches the document; the finished text does, as one undo step. The text after the caret does not move aside.
    /// </summary>
    private void SetComposing(bool composing)
    {
        IsComposing = composing;
        InputBox.Opacity = composing ? 1 : 0;
        ShowCaret();
    }

    /// <summary>Not at once: during its own events a TextBox must not be changed.</summary>
    private void QueueCommit()
    {
        if (IsComposing || _flushQueued || InputBox.Text.Length == 0) return;
        _flushQueued = DispatcherQueue.TryEnqueue(() => { _flushQueued = false; CommitTyping(); });
    }

    /// <summary>Moves text the box has received into the document. Called before every command, so the order of input is kept.</summary>
    public void CommitTyping()
    {
        if (IsComposing || InputBox.Text is not { Length: > 0 } text) return;
        InputBox.Text = "";
        InputBox.ClearUndoRedoHistory();
        Guard(() => _session?.Insert(text));
    }

    private void OnPreviewKeyDown(object sender, KeyRoutedEventArgs e)
    {
        // During a composition the keys belong to the IME. With Alt (or AltGr) they are characters or access keys.
        var modifiers = Keys.Modifiers();
        if (IsComposing || modifiers.HasFlag(ShortcutModifiers.Alt)) return;
        var (ctrl, shift) = (modifiers.HasFlag(ShortcutModifiers.Ctrl), modifiers.HasFlag(ShortcutModifiers.Shift));
        Action<EditorSession>? command = e.Key switch
        {
            VirtualKey.Left => s => s.MoveHorizontally(BoundaryDirection.Previous, shift, ctrl),
            VirtualKey.Right => s => s.MoveHorizontally(BoundaryDirection.Next, shift, ctrl),
            VirtualKey.Up => s => s.MoveVertically(-1, shift),
            VirtualKey.Down => s => s.MoveVertically(1, shift),
            VirtualKey.PageUp => s => s.MoveVerticallyBy(-PageStep(), shift),
            VirtualKey.PageDown => s => s.MoveVerticallyBy(PageStep(), shift),
            VirtualKey.Home => s => { if (ctrl) s.MoveToDocumentEdge(false, shift); else s.MoveToLineEdge(false, shift); },
            VirtualKey.End => s => { if (ctrl) s.MoveToDocumentEdge(true, shift); else s.MoveToLineEdge(true, shift); },
            VirtualKey.Back => s => s.Erase(BoundaryDirection.Previous, ctrl),
            VirtualKey.Delete when !shift => s => s.Erase(BoundaryDirection.Next, ctrl),
            VirtualKey.Enter when !ctrl => s => s.Insert(shift ? "\v" : "\n"),
            VirtualKey.Tab when !ctrl && !shift => s => s.Insert("\t"),
            _ => null,
        };
        if (command is null) return;
        e.Handled = true;
        Edit(command);
    }

    private long PageStep() => (long)(Scroller.ViewportHeight * 0.9 / (_page?.Scale ?? PointToDip));

    // ---- Pointer ----

    private void PointAt(Point at, bool extend)
    {
        if (_page is not { } page) return;
        var (x, y) = page.ToLayout(at.X, at.Y);
        Edit(s => s.Point(x, y, extend));
    }

    private void OnPointerPressed(object sender, PointerRoutedEventArgs e)
    {
        // Touch scrolls when it moves and places the caret when it taps.
        if (e.Pointer.PointerDeviceType == PointerDeviceType.Touch) return;
        var point = e.GetCurrentPoint(Surface);
        if (!point.Properties.IsLeftButtonPressed) return;
        FocusInput(FocusState.Pointer);
        PointAt(point.Position, e.KeyModifiers.HasFlag(VirtualKeyModifiers.Shift));
        _dragging = Surface.CapturePointer(e.Pointer);
        e.Handled = true;
    }

    private void OnPointerMoved(object sender, PointerRoutedEventArgs e)
    {
        if (!_dragging) return;
        PointAt(e.GetCurrentPoint(Surface).Position, extend: true);
        e.Handled = true;
    }

    private void EndDrag(PointerRoutedEventArgs e)
    {
        if (!_dragging) return;
        _dragging = false;
        Surface.ReleasePointerCapture(e.Pointer);
        e.Handled = true;
    }

    private void OnTapped(object sender, TappedRoutedEventArgs e)
    {
        if (e.PointerDeviceType != PointerDeviceType.Touch) return;
        FocusInput(FocusState.Pointer); // brings up the touch keyboard
        PointAt(e.GetPosition(Surface), extend: false);
        e.Handled = true;
    }

    private void OnDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        PointAt(e.GetPosition(Surface), extend: false);
        Edit(s => s.SelectWord(s.Caret));
        e.Handled = true;
    }

    // ---- For the automation peer ----

    private DocumentAutomationPeer? Peer => FrameworkElementAutomationPeer.FromElement(InputBox) as DocumentAutomationPeer;

    internal EditorSession? Session => _session;

    /// <summary>The scrolling part of the view, which is what the document looks like to a screen reader.</summary>
    internal FrameworkElement Viewport => Scroller;

    internal AccessibleText? Accessible =>
        _session is null ? null
        : _accessible?.Revision == _session.Revision ? _accessible
        : _accessible = new(_session);

    /// <summary>Document positions on screen now: the top and bottom lines of the viewport.</summary>
    internal TextRange? VisibleRange()
    {
        if (_page is not { } page || OnScreen() is not { LineCount: > 0 } geometry) return null;
        var first = geometry.LineAtY(page.ToLayout(0, Scroller.VerticalOffset).Y);
        var last = geometry.LineAtY(page.ToLayout(0, Scroller.VerticalOffset + Scroller.ViewportHeight).Y);
        return new TextRange(geometry.LineStart(first), geometry.LineEnd(last));
    }

    /// <summary>The range's rectangles in physical screen pixels, cut to the viewport, as UI Automation wants them.</summary>
    internal IEnumerable<Windows.Graphics.RectInt32> ScreenRectangles(TextRange range)
    {
        if (_page is not { } page || OnScreen() is not { } geometry) yield break;
        var toWindow = Surface.TransformToVisual(null);
        var view = Scroller.TransformToVisual(null).TransformBounds(new(0, 0, Scroller.ViewportWidth, Scroller.ViewportHeight));
        foreach (var rect in geometry.Rectangles(range))
        {
            var v = page.Rect(rect);
            var r = toWindow.TransformBounds(new(v.X, v.Y, v.Width, v.Height));
            r.Intersect(view);
            if (!r.IsEmpty) yield return XamlRoot.CoordinateConverter.ConvertLocalToScreen(r);
        }
    }

    internal TextPosition PositionFromScreen(Point screen)
    {
        var inWindow = XamlRoot.CoordinateConverter.ConvertScreenToLocal(new Windows.Graphics.PointInt32((int)screen.X, (int)screen.Y));
        var at = Surface.TransformToVisual(null).Inverse.TransformPoint(inWindow);
        var (x, y) = _page!.ToLayout(at.X, at.Y);
        return _session!.HitTest(x, y).Position;
    }

    internal void ScrollTo(TextPosition position)
    {
        if (_session is null || _page is not { } page) return;
        var r = page.Rect(_session.Around(new(position, position)).CaretAt(position));
        ScrollTo(r.X, r.Y, r.Height);
    }
}

internal static class Keys
{
    public static ShortcutModifiers Modifiers() =>
        (IsDown(VirtualKey.Control) ? ShortcutModifiers.Ctrl : 0)
        | (IsDown(VirtualKey.Shift) ? ShortcutModifiers.Shift : 0)
        | (IsDown(VirtualKey.Menu) ? ShortcutModifiers.Alt : 0);

    private static bool IsDown(VirtualKey key) => InputKeyboardSource.GetKeyStateForCurrentThread(key).HasFlag(CoreVirtualKeyStates.Down);
}
