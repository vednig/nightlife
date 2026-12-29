using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Automation.Peers;
using Microsoft.UI.Xaml.Automation.Provider;
using Microsoft.UI.Xaml.Automation.Text;
using Microsoft.UI.Xaml.Controls;
using Nightlife.Interop;
using NightWord.Editing;
using Windows.Foundation;

namespace NightWord;

/// <summary>The focusable element of <see cref="DocumentView"/>. Its automation peer describes the document, not the box.</summary>
public sealed partial class DocumentInputBox : TextBox
{
    internal DocumentView? View { get; set; }

    protected override AutomationPeer OnCreateAutomationPeer() => View is null ? base.OnCreateAutomationPeer() : new DocumentAutomationPeer(this, View);
}

/// <summary>
/// The document for UI Automation: text with caret and selection (TextPattern, TextPattern2) and a read-only value.
/// The value is read-only because setting it would replace a formatted document with plain text; assistive tools can select
/// text and type instead.
/// </summary>
internal sealed partial class DocumentAutomationPeer(DocumentInputBox owner, DocumentView view)
    : FrameworkElementAutomationPeer(owner), ITextProvider, ITextProvider2, IValueProvider
{
    internal DocumentView View => view;

    protected override string GetClassNameCore() => "NightWordDocument";
    protected override AutomationControlType GetAutomationControlTypeCore() => AutomationControlType.Document;
    protected override IList<AutomationPeer> GetChildrenCore() => [];
    protected override bool IsOffscreenCore() => false; // the box is transparent, the document is not
    protected override Rect GetBoundingRectangleCore() => CreatePeerForElement(view.Viewport).GetBoundingRectangle();

    protected override object? GetPatternCore(PatternInterface pattern) => pattern switch
    {
        PatternInterface.Text or PatternInterface.Text2 or PatternInterface.Value => this,
        _ => null, // not the TextBox's own patterns: they would describe the empty box
    };

    internal void TextChanged() => RaiseAutomationEvent(AutomationEvents.TextPatternOnTextChanged);
    internal void SelectionChanged() => RaiseAutomationEvent(AutomationEvents.TextPatternOnTextSelectionChanged);

    internal IRawElementProviderSimple Provider => ProviderFromPeer(this);

    internal AccessibleText Text => view.Accessible ?? throw new ElementNotAvailableException();

    private DocumentTextRange Range(int start, int end) => new(this, new AccessibleRange(() => Text, start, end));
    private DocumentTextRange Range(TextRange range) => Range(Text.OffsetOf(range.Start), Text.OffsetOf(range.End));

    public string Value => view.Accessible?.Text ?? "";
    public bool IsReadOnly => true;
    public void SetValue(string value) => throw new InvalidOperationException("The document's value is read-only.");

    public SupportedTextSelection SupportedTextSelection => SupportedTextSelection.Single;
    public ITextRangeProvider DocumentRange => Range(0, Text.Length);
    public ITextRangeProvider[] GetSelection() => view.Session is { } session ? [Range(session.Selection)] : [];
    public ITextRangeProvider[] GetVisibleRanges() => view.VisibleRange() is { } visible ? [Range(visible)] : [];
    public ITextRangeProvider RangeFromChild(IRawElementProviderSimple childElement) => throw new ArgumentException("The document has no children.", nameof(childElement));

    public ITextRangeProvider RangeFromPoint(Point screenLocation)
    {
        var offset = Text.OffsetOf(view.PositionFromScreen(screenLocation));
        return Range(offset, offset);
    }

    public ITextRangeProvider GetCaretRange(out bool isActive)
    {
        isActive = view.HasInputFocus;
        var offset = view.Session is { } session ? Text.OffsetOf(session.Caret) : 0;
        return Range(offset, offset);
    }

    public ITextRangeProvider RangeFromAnnotation(IRawElementProviderSimple annotationElement) => throw new ArgumentException("The document has no annotations.", nameof(annotationElement));
}

/// <summary>Connects an <see cref="AccessibleRange"/>, which has all the rules, to the WinUI interface.</summary>
internal sealed partial class DocumentTextRange(DocumentAutomationPeer peer, AccessibleRange range) : ITextRangeProvider
{
    private AccessibleRange Range => range;

    private static AccessibleRange Of(ITextRangeProvider other) =>
        other is DocumentTextRange r ? r.Range : throw new ArgumentException("The range belongs to another document.", nameof(other));

    private static AccessibleUnit Unit(TextUnit unit) => unit switch
    {
        TextUnit.Character => AccessibleUnit.Character,
        TextUnit.Format => AccessibleUnit.Format,
        TextUnit.Word => AccessibleUnit.Word,
        TextUnit.Line => AccessibleUnit.Line,
        TextUnit.Paragraph => AccessibleUnit.Paragraph,
        TextUnit.Page => AccessibleUnit.Page,
        _ => AccessibleUnit.Document,
    };

    private static bool IsStart(TextPatternRangeEndpoint endpoint) => endpoint == TextPatternRangeEndpoint.Start;

    private TextRange Positions => new(range.Text.PositionOf(range.Start), range.Text.PositionOf(range.End));

    public ITextRangeProvider Clone() => new DocumentTextRange(peer, range.Clone());
    public bool Compare(ITextRangeProvider textRangeProvider) => Of(textRangeProvider) is var o && o.Start == range.Start && o.End == range.End;

    public int CompareEndpoints(TextPatternRangeEndpoint endpoint, ITextRangeProvider textRangeProvider, TextPatternRangeEndpoint targetEndpoint)
    {
        var other = Of(textRangeProvider);
        return (IsStart(endpoint) ? range.Start : range.End) - (IsStart(targetEndpoint) ? other.Start : other.End);
    }

    public void ExpandToEnclosingUnit(TextUnit unit) => range.Expand(Unit(unit));
    public int Move(TextUnit unit, int count) => range.Move(Unit(unit), count);
    public int MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit, int count) => range.MoveEndpoint(IsStart(endpoint), Unit(unit), count);

    public void MoveEndpointByRange(TextPatternRangeEndpoint endpoint, ITextRangeProvider textRangeProvider, TextPatternRangeEndpoint targetEndpoint)
    {
        var other = Of(textRangeProvider);
        range.SetEndpoint(IsStart(endpoint), IsStart(targetEndpoint) ? other.Start : other.End);
    }

    public string GetText(int maxLength) => range.GetText(maxLength);

    public ITextRangeProvider? FindText(string text, bool backward, bool ignoreCase) =>
        range.Find(text, backward, ignoreCase) is { } found ? new DocumentTextRange(peer, found) : null;

    /// <summary>Not implemented in G1: reports "not found", which clients handle.</summary>
    public ITextRangeProvider? FindAttribute(int attributeId, object value, bool backward) => null;

    /// <summary>
    /// XAML's conventions, as Windows Terminal documents them: UnsetValue for a mixed value, and an exception with
    /// XAML_E_NOT_SUPPORTED (the HRESULT of NotSupportedException) for an unknown attribute; null makes clients stop reading.
    /// https://github.com/microsoft/terminal/blob/main/src/cascadia/TerminalControl/XamlUiaTextRange.cpp
    /// </summary>
    public object GetAttributeValue(int attributeId)
    {
        Func<DisplayRun, object> value = (AutomationTextAttributesEnum)attributeId switch
        {
            AutomationTextAttributesEnum.FontNameAttribute => r => r.font,
            AutomationTextAttributesEnum.FontSizeAttribute => r => r.size / 1000.0,
            AutomationTextAttributesEnum.FontWeightAttribute => r => r.b != 0 ? 700 : 400,
            AutomationTextAttributesEnum.IsItalicAttribute => r => r.i != 0,
            AutomationTextAttributesEnum.UnderlineStyleAttribute => r => (int)(r.u != 0 ? AutomationTextDecorationLineStyle.Single : AutomationTextDecorationLineStyle.None),
            AutomationTextAttributesEnum.IsReadOnlyAttribute => _ => false,
            _ => throw new NotSupportedException(),
        };
        return peer.View.Session is { } session ? range.Attribute(session.Around(Positions), value, DependencyProperty.UnsetValue) : DependencyProperty.UnsetValue;
    }

    public void GetBoundingRectangles(out double[] returnValue) =>
        returnValue = [.. peer.View.ScreenRectangles(Positions).SelectMany(r => new double[] { r.X, r.Y, r.Width, r.Height })];

    public IRawElementProviderSimple GetEnclosingElement() => peer.Provider;
    public IRawElementProviderSimple[] GetChildren() => [];

    public void Select()
    {
        var at = Positions;
        peer.View.Edit(s => s.Select(at.Start, at.End));
    }

    public void AddToSelection() => throw new InvalidOperationException("The document has one selection.");
    public void RemoveFromSelection() => throw new InvalidOperationException("The document has one selection.");
    public void ScrollIntoView(bool alignToTop) => peer.View.ScrollTo(alignToTop ? Positions.Start : Positions.End);
}
