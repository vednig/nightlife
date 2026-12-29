/// <summary>Plants one mistake at a time in the real files and checks that the lint reports it, for the right reason.</summary>
public static class SelfTest
{
    private const string Main = "MainWindow.xaml", View = "DocumentView.xaml", App = "App.xaml";

    /// <summary>Where new elements go: the start of the page's outer grid, and the start of the app's light theme.</summary>
    private const string InPage = "<Grid x:Name=\"TitleRow\">", InTheme = "<ResourceDictionary x:Key=\"Light\">";

    private static string Template(string content, string type = "") => $"<ContentControl><ContentControl.ContentTemplate><DataTemplate{type}>{content}</DataTemplate></ContentControl.ContentTemplate></ContentControl>";

    /// <summary>File, text to find, replacement, and a part of the message expected.</summary>
    private static readonly (string File, string Find, string Replace, string Error)[] Mistakes =
    [
        // Names
        (Main, InPage, "<Grid x:Name=\"Root\" />" + InPage, "the name Root is used twice in this file"), // WIN-26, the critic's probe
        (Main, InPage, "<Button x:Name=\"Root\" />" + InPage, "the name Root is used twice in this file"),
        (Main, InPage, "<Grid Name=\"Root\" />" + InPage, "the name Root is used twice in this file"),
        (View, "<Canvas x:Name=\"PlaceholderLayer\"", "<Canvas x:Name=\"Surface\"", "the name Surface is used twice in this file"),
        (Main, InPage, Template("<Grid x:Name=\"A\"><Border x:Name=\"A\" /></Grid>") + InPage, "the name A is used twice in this template"),
        (Main, "x:Name=\"RedoButton\"", "x:Name=\"RedoButton\" Name=\"Other\"", "both x:Name and Name"),
        (Main, "x:Name=\"RedoButton\"", "x:Name=\"Redo-Button\"", "'Redo-Button' is not a valid name"),
        (Main, "x:Name=\"RedoButton\"", "x:Name=\"RedoButon\"", "XamlStubs.cs lacks 'Button RedoButon'"),
        (Main, "x:Name=\"RedoButton\" ", "", "XamlStubs.cs has MainWindow.RedoButton"),
        // Classes
        (Main, "x:Class=\"NightWord.MainWindow\"", "x:Class=\"NightWord.MainWindw\"", "x:Class NightWord.MainWindw does not exist"),
        (Main, "x:Class=\"NightWord.MainWindow\"", "", "no x:Class"),
        (Main, "x:Class=\"NightWord.MainWindow\"", "x:Class=\"NightWord.App\"", "x:Class NightWord.App is used by another file too"),
        (Main, "x:Class=\"NightWord.MainWindow\"", "x:Class=\"NightWord.DocumentInputBox\"", "derives from TextBox, not Window"),
        (Main, InPage, "<Grid x:Class=\"NightWord.App\" />" + InPage, "x:Class belongs on the root"),
        // Elements, content and properties
        (Main, InPage, "<InfoBox />" + InPage, "unknown element InfoBox"),
        (Main, InPage, "<local:Nothing />" + InPage, "unknown element Nothing"),
        (Main, InPage, "<Panel />" + InPage, "Panel cannot be created"),
        (Main, InPage, "<Border><Grid /><Grid /></Border>" + InPage, "Border takes one child, not 2"),
        (Main, InPage, "<Grid><RowDefinition /></Grid>" + InPage, "Grid cannot hold a RowDefinition"),
        (Main, InPage, "<Grid>words</Grid>" + InPage, "Grid takes no text"),
        (Main, InPage, "<Button Content=\"a\">b</Button>" + InPage, "Button.Content is set twice"),
        (Main, InPage, "<Grid Background=\"Transparent\"><Grid.Background><SolidColorBrush /></Grid.Background></Grid>" + InPage, "Grid.Background is set twice"),
        (Main, InPage, "<Grid Row=\"1\" />" + InPage, "Grid has no settable property or event Row"),
        (Main, InPage, "<Grid ActualWidth=\"1\" />" + InPage, "Grid has no settable property or event ActualWidth"),
        (Main, "AutomationProperties.HeadingLevel", "AutomationProperties.HeadingLvl", "no attached property AutomationProperties.HeadingLvl"),
        (Main, InPage, "<Grid Width=\"1\" Width=\"2\" />" + InPage, "duplicate attribute"),
        (Main, "</Window>", "", "Unexpected end of file"),
        // Values
        (Main, "Symbol=\"Save\"", "Symbol=\"SaveAs\"", "Symbol has no SaveAs"),
        (Main, "Severity=\"Warning\"", "Severity=\"Warn\"", "InfoBarSeverity has no Warn"),
        (Main, "Orientation=\"Horizontal\"", "Orientation=\"Horizontal,Vertical\"", "Orientation takes one value"),
        (View, "TextWrapping=\"NoWrap\"", "TextWrapping=\"None\"", "TextWrapping has no None"),
        (Main, "Spacing=\"2\"", "Spacing=\"two\"", "two is not a number"),
        (Main, "Height=\"48\"", "Height=\"48px\"", "48px is not a grid length"),
        (Main, "Padding=\"8,0\"", "Padding=\"8,0,1\"", "8,0,1 is not a Thickness"),
        (View, "AcceptsReturn=\"False\"", "AcceptsReturn=\"No\"", "No is not a boolean"),
        (Main, "SmallLogo.png", "Small.png", "no file ms-appx:///Assets/Small.png"),
        (Main, "Spacing=\"2\"", "Spacing=\"{x:Null}\"", "Spacing cannot be null"),
        // Event handlers
        (Main, "Click=\"Undo_Click\"", "Click=\"Undo_Clicked\"", "MainWindow has no handler Undo_Clicked that fits Button.Click"),
        (Main, "Click=\"Undo_Click\"", "Click=\"ShowDocument\"", "MainWindow has no handler ShowDocument that fits Button.Click"),
        (View, "\"PageCanvas_RegionsInvalidated\"", "\"OnTapped\"", "DocumentView has no handler OnTapped that fits CanvasVirtualControl.RegionsInvalidated"),
        (Main, "Click=\"Undo_Click\"", "Click=\"{x:Bind Undone}\"", "MainWindow has no handler Undone that fits Button.Click"),
        // Resources
        (Main, "{ThemeResource InkBrush}", "{ThemeResource InkBrsh}", "no resource InkBrsh"),
        (Main, "{ThemeResource AccentButtonStyle}", "{ThemeResource TitleTextBlockStyle}", "style TitleTextBlockStyle is not for Button"),
        (Main, "{ThemeResource InkBrush}", "{ThemeResource AccentButtonStyle}", "style AccentButtonStyle is not for DocumentView"),
        (App, InTheme, InTheme + "<SolidColorBrush x:Key=\"InkBrush\" />", "the key InkBrush is used twice"),
        (App, InTheme, InTheme + "<SolidColorBrush />", "SolidColorBrush in a resource dictionary has no x:Key"),
        (App, InTheme, InTheme + "<StaticResource x:Key=\"Early\" ResourceKey=\"InkBrush\" />", "StaticResource InkBrush is defined only further down"),
        (Main, InPage, "<Grid x:Key=\"K\" />" + InPage, "x:Key outside a resource dictionary"),
        (App, "x:Key=\"Dark\"", "x:Key=\"Light\"", "the key Light is used twice"),
        (App, "x:Key=\"Dark\"", "x:Key=\"Night\"", "needs the themes Light, Dark and HighContrast"),
        // x:Bind
        (Main, InPage, "<TextBlock Text=\"{x:Bind Document.DocumentNme}\" />" + InPage, "DocumentView has no property or field DocumentNme"),
        (Main, InPage, "<TextBlock Text=\"{x:Bind Nothing.DocumentName}\" />" + InPage, "MainWindow has no property or field Nothing"),
        (Main, InPage, "<TextBlock Text=\"{x:Bind Document._session}\" />" + InPage, "DocumentView has no property or field _session"),
        (Main, InPage, "<TextBlock Text=\"{x:Bind Describe()}\" />" + InPage, "MainWindow has no method Describe"),
        (Main, InPage, "<Grid Background=\"{x:Bind Document.IsComposing}\" />" + InPage, "Document.IsComposing is a Boolean, not a Brush"),
        (Main, InPage, "<CheckBox IsChecked=\"{x:Bind Document.HasInputFocus, Mode=TwoWay}\" />" + InPage, "HasInputFocus cannot be written"),
        (Main, InPage, "<TextBlock Text=\"{x:Bind Title, Mode=Often}\" />" + InPage, "x:Bind has no mode Often"),
        (Main, InPage, Template("<TextBlock Text=\"{x:Bind Text}\" />") + InPage, "x:Bind in a template needs x:DataType"),
        (Main, InPage, Template("<TextBlock Text=\"{x:Bind Title}\" />", " x:DataType=\"local:DocumentView\"") + InPage, "DocumentView has no property or field Title"),
        (Main, InPage, Template("<Grid />", " x:DataType=\"local:Nothing\"") + InPage, "x:DataType local:Nothing does not exist"),
        // What the lint cannot check must not pass
        (Main, InPage, "<TextBlock Text=\"{Binding Title}\" />" + InPage, "markup {Binding Title} is not known"),
        (Main, InPage, "<TextBlock Text=\"{x:Bind Titles[0]}\" />" + InPage, "{x:Bind Titles[0]} is not known"),
        (Main, InPage, "<Grid x:Load=\"False\" />" + InPage, "x:Load is not known"),
        // Contrast
        (App, "#FF252735", "#FFE0E0E0", "Dark Ink on Sheet is"),
        (App, "Color=\"{ThemeResource SystemColorHighlightTextColor}\"", "Color=\"{ThemeResource SystemColorWindowTextColor}\"", "SelectedInk on Selection is not a system pair"),
    ];

    /// <summary>Valid XAML near the rules above. The lint must not complain.</summary>
    private static readonly (string File, string Find, string Replace, string What)[] Valid =
    [
        (Main, InPage, Template("<Grid x:Name=\"Root\" />") + Template("<Grid x:Name=\"Root\" />") + InPage, "templates have namescopes of their own"),
        (Main, InPage, Template("<TextBlock Text=\"{x:Bind DocumentName}\" />", " x:DataType=\"local:DocumentView\"") + InPage, "x:Bind to x:DataType"),
        (Main, InPage, "<TextBlock Text=\"{x:Bind Document.DocumentName, Mode=OneWay}\" />" + InPage, "x:Bind through a named element"),
        (Main, InPage, "<Grid Visibility=\"{x:Bind Document.IsComposing}\" />" + InPage, "x:Bind turns a bool into Visibility"),
        (Main, InPage, "<Button Click=\"{x:Bind Undo_Click}\">Undo</Button>" + InPage, "an x:Bind handler, and text as content"),
        (Main, InPage, "<Button Click=\"{x:Bind ShowDocument}\" />" + InPage, "an x:Bind handler without parameters"),
        (Main, InPage, "<Grid><Grid.Resources><SolidColorBrush x:Key=\"Local\" /></Grid.Resources><Grid Background=\"{StaticResource Local}\" /></Grid>" + InPage, "a resource of an element around"),
        (Main, InPage, "<Button><ToolTipService.ToolTip><ToolTip Content=\"a\" /></ToolTipService.ToolTip></Button>" + InPage, "an attached property as an element"),
    ];

    public static bool Run(Linter linter)
    {
        var failed = 0;
        foreach (var (file, find, replace, expected) in Mistakes)
        {
            var errors = linter.Run(Changed(linter, file, find, replace)).Errors;
            var hit = errors.FirstOrDefault(e => e.Contains(expected));
            Report(hit is not null, hit is not null ? $"caught  {hit}" : $"MISSED  {expected} [{string.Join("; ", errors)}]");
        }
        foreach (var (file, find, replace, what) in Valid)
        {
            var errors = linter.Run(Changed(linter, file, find, replace)).Errors;
            Report(errors.Count == 0, errors.Count == 0 ? $"passed  {what}" : $"WRONGLY REPORTED  {what} [{string.Join("; ", errors)}]");
        }
        Console.WriteLine($"Self-test: {Mistakes.Length} mistakes and {Valid.Length} valid cases, {failed} failed.");
        return failed == 0;

        void Report(bool ok, string line)
        {
            if (!ok) failed++;
            Console.WriteLine($"  {line}");
        }
    }

    private static Dictionary<string, string> Changed(Linter linter, string file, string find, string replace)
    {
        var text = File.ReadAllText(linter.PathOf(file));
        var at = text.IndexOf(find, StringComparison.Ordinal);
        if (at < 0) throw new InvalidOperationException($"{file} no longer contains {find}; update the self-test.");
        return new() { [file] = text[..at] + replace + text[(at + find.Length)..] };
    }
}
