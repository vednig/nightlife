// Stands in for the code the XAML compiler generates on Windows: InitializeComponent and one field per x:Name.
// Only for NightWord.TypeCheck; never part of the app. Checked against the XAML by ../NightWord.XamlLint.
#pragma warning disable CS0414 // not every named element is used in code
using Microsoft.Graphics.Canvas.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Shapes;

namespace NightWord;

public partial class App
{
    private void InitializeComponent() { }
}

public partial class MainWindow
{
    private void InitializeComponent() { }
    private Grid Root = null!;
    private Grid TitleRow = null!;
    private ColumnDefinition LeftInset = null!;
    private ColumnDefinition RightInset = null!;
    private StackPanel QuickAccess = null!;
    private Button QuickSaveButton = null!;
    private Button UndoButton = null!;
    private Button RedoButton = null!;
    private TextBlock TitleText = null!;
    private Grid Workspace = null!;
    private Button FileButton = null!;
    private SelectorBar RibbonTabs = null!;
    private Button PasteButton = null!;
    private Button CutButton = null!;
    private Button CopyButton = null!;
    private ToggleButton BoldButton = null!;
    private ToggleButton ItalicButton = null!;
    private ToggleButton UnderlineButton = null!;
    private InfoBar FidelityBanner = null!;
    private DocumentView Document = null!;
    private Grid Backstage = null!;
    private Button BackButton = null!;
    private Button NewButton = null!;
    private Button OpenButton = null!;
    private Button SaveButton = null!;
    private Button SaveAsButton = null!;
    private Button CloseButton = null!;
    private TextBlock InfoName = null!;
    private TextBlock InfoPath = null!;
    private TextBlock InfoFidelity = null!;
}

public partial class DocumentView
{
    private void InitializeComponent() { }
    private ScrollViewer Scroller = null!;
    private Grid Surface = null!;
    private CanvasVirtualControl PageCanvas = null!;
    private Canvas PlaceholderLayer = null!;
    private Rectangle CaretMark = null!;
    private DocumentInputBox InputBox = null!;
    private Border FocusRing = null!;
}
