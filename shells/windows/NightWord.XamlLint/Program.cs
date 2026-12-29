// Checks NightWord's XAML against the real WinUI metadata, for hosts without the XAML compiler:
//   - every element, property, attached property, enum value, number and event exists; every handler has the event's signature
//   - every resource key exists, and has a type the property takes
//   - NightWord.TypeCheck/XamlStubs.cs declares exactly the x:Name elements, with their types
//   - the three themes define the same keys, and the page's colours have enough contrast
// It is a lint, not a compiler: XAML that passes can still fail to compile or load on Windows.
//
// usage: dotnet build NightWord.TypeCheck && dotnet run --project NightWord.XamlLint
using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text.RegularExpressions;
using System.Xml;
using System.Xml.Linq;

const string Ui = "http://schemas.microsoft.com/winfx/2006/xaml/presentation";
XNamespace x = "http://schemas.microsoft.com/winfx/2006/xaml";
var windows = args.Length > 0 ? args[0] : Path.GetFullPath(Path.Combine(ThisDirectory(), ".."));
var errors = new List<string>();
var checks = 0;

// The references TypeCheck was compiled with, and TypeCheck itself for the shell's own types.
var list = Directory.GetFiles(Path.Combine(windows, "NightWord.TypeCheck", "bin"), "references.txt", SearchOption.AllDirectories)
    .OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault() ?? throw new FileNotFoundException("Build NightWord.TypeCheck first.");
var references = File.ReadAllLines(list).Where(File.Exists).ToList();
using var metadata = new MetadataLoadContext(new PathAssemblyResolver(references.GroupBy(Path.GetFileName).Select(g => g.First())), "System.Runtime");
var types = new Dictionary<string, Type>();
foreach (var file in references)
{
    var name = Path.GetFileName(file);
    if (!name.StartsWith("Microsoft.") && !name.StartsWith("NightWord") && !name.StartsWith("WinRT")) continue;
    foreach (var type in metadata.LoadFromAssemblyPath(file).GetTypes()) if (type.FullName is { } full) types.TryAdd(full, type);
}
string[] uiNamespaces = ["Controls", "Controls.Primitives", "", "Shapes", "Media", "Documents", "Automation", "Input", "Media.Animation", "Media.Imaging"];

// Resource keys: WinUI's own, then the app's.
var winui = references.First(r => Path.GetFileName(r) == "Microsoft.WinUI.dll");
var resources = new Dictionary<string, XElement>();
foreach (var file in new[] { Path.Combine(Path.GetDirectoryName(winui)!, "Microsoft.WinUI", "Themes", "generic.xaml"), Path.Combine(windows, "NightWord", "App.xaml") })
    foreach (var e in XDocument.Load(file).Descendants())
        if (e.Attribute(x + "Key")?.Value is { } key) resources[key] = e;

var names = new Dictionary<string, SortedSet<string>>();
foreach (var file in Directory.GetFiles(Path.Combine(windows, "NightWord"), "*.xaml"))
{
    var document = XDocument.Load(file, LoadOptions.SetLineInfo);
    var owner = types[document.Root!.Attribute(x + "Class")!.Value];
    names[owner.Name] = new(document.Descendants().Where(e => e.Attribute(x + "Name") is not null).Select(e => $"{e.Name.LocalName} {e.Attribute(x + "Name")!.Value}"));
    Element(document.Root, owner, Path.GetFileName(file));
}
Stubs();
Themes();

foreach (var error in errors) Console.WriteLine($"error: {error}");
Console.WriteLine($"XAML lint: {errors.Count} errors, {checks} checks.");
return errors.Count == 0 ? 0 : 1;

static string ThisDirectory([CallerFilePath] string path = "") => Path.GetDirectoryName(path)!;

void Check(bool ok, XObject at, string file, string message)
{
    checks++;
    if (!ok) errors.Add($"{file}({((IXmlLineInfo)at).LineNumber}): {message}");
}

Type? Find(XNamespace ns, string name) =>
    ns.NamespaceName.StartsWith("using:") ? types.GetValueOrDefault($"{ns.NamespaceName[6..]}.{name}")
    : uiNamespaces.Select(n => types.GetValueOrDefault($"Microsoft.UI.Xaml{(n == "" ? "" : ".")}{n}.{name}")).FirstOrDefault(t => t is { IsPublic: true });

IEnumerable<Type> Bases(Type type) { for (var t = type; t is not null; t = t.BaseType) yield return t; }
PropertyInfo? Property(Type type, string name) => Bases(type).Select(t => t.GetProperty(name, BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly)).FirstOrDefault(p => p is not null);
EventInfo? Event(Type type, string name) => Bases(type).Select(t => t.GetEvent(name, BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly)).FirstOrDefault(e => e is not null);
bool Is(Type type, string fullName) => Bases(type).Any(t => t.FullName == fullName);

void Element(XElement e, Type owner, string file)
{
    if (e.Name == XName.Get("StaticResource", Ui))
    {
        Check(resources.ContainsKey(e.Attribute("ResourceKey")?.Value ?? ""), e, file, $"no resource {e.Attribute("ResourceKey")?.Value}");
        return;
    }
    var type = Find(e.Name.Namespace, e.Name.LocalName);
    Check(type is not null, e, file, $"unknown element {e.Name.LocalName}");
    if (type is null) return;
    if (e.Parent is not null) Check(!type.IsAbstract, e, file, $"{type.Name} cannot be created");

    foreach (var a in e.Attributes().Where(a => !a.IsNamespaceDeclaration && a.Name.Namespace != x)) Attribute(a, type, owner, file);

    var content = Bases(type).SelectMany(t => t.GetCustomAttributesData()).FirstOrDefault(d => d.AttributeType.Name == "ContentPropertyAttribute")?.NamedArguments[0].TypedValue.Value as string;
    var children = e.Elements().Where(c => !c.Name.LocalName.Contains('.')).ToList();
    if (children.Count > 0 && type.Name != "ResourceDictionary")
    {
        Check(content is not null, e, file, $"{type.Name} takes no content");
        if (content is not null && Property(type, content) is { } p) Children(p.PropertyType, children, e);
    }
    foreach (var c in children) Element(c, owner, file);
    foreach (var c in e.Elements().Where(c => c.Name.LocalName.Contains('.')))
    {
        var parts = c.Name.LocalName.Split('.');
        var property = Property(type, parts[1]);
        Check(property is not null && Bases(type).Any(t => t.Name == parts[0]), c, file, $"{type.Name} has no {c.Name.LocalName}");
        if (property is not null && parts[1] != "ThemeDictionaries") Children(property.PropertyType, [.. c.Elements()], c);
        foreach (var inner in c.Elements()) Element(inner, owner, file);
    }

    void Children(Type target, List<XElement> inner, XElement at)
    {
        var item = target.GetInterfaces().Append(target).FirstOrDefault(i => i.IsGenericType && i.Name is "IList`1")?.GetGenericArguments()[0];
        Check(item is not null || inner.Count <= 1, at, file, $"{at.Name.LocalName} takes one child, not {inner.Count}");
        foreach (var c in inner)
            if (Find(c.Name.Namespace, c.Name.LocalName) is { } t)
                Check(Takes(item ?? target, t), c, file, $"{at.Name.LocalName} cannot hold a {t.Name}");
    }
}

bool Takes(Type target, Type value) => target.FullName == "System.Object" || Is(value, target.FullName!) || value.GetInterfaces().Any(i => i.FullName == target.FullName);

void Attribute(XAttribute a, Type type, Type owner, string file)
{
    var name = a.Name.LocalName;
    if (name.Contains('.'))
    {
        var parts = name.Split('.');
        var setter = Find(a.Name.Namespace == XNamespace.None ? Ui : a.Name.Namespace, parts[0])?.GetMethod("Set" + parts[1], BindingFlags.Public | BindingFlags.Static);
        Check(setter is not null, a, file, $"no attached property {name}");
        if (setter is not null) Value(a, setter.GetParameters()[1].ParameterType, type, file);
        return;
    }
    if (Event(type, name) is { } ev)
    {
        var wanted = ev.EventHandlerType!.GetMethod("Invoke")!.GetParameters();
        var matches = owner.GetMethods(BindingFlags.NonPublic | BindingFlags.Public | BindingFlags.Instance).Where(m => m.Name == a.Value).Select(m => m.GetParameters())
            .Any(got => SameGeneric(ev, got) || (got.Length == wanted.Length && got.Zip(wanted).All(p => p.First.ParameterType.FullName == "System.Object" || Is(p.Second.ParameterType, p.First.ParameterType.FullName ?? ""))));
        Check(matches, a, file, $"{owner.Name} has no matching handler {a.Value} for {type.Name}.{name}");
        return;
    }
    var property = Property(type, name);
    Check(property?.SetMethod is { IsPublic: true }, a, file, $"{type.Name} has no settable property or event {name}");
    if (property is not null) Value(a, property.PropertyType, type, file);
}

// TypedEventHandler<TSender, TArgs>: the parameters are the type arguments.
bool SameGeneric(EventInfo ev, ParameterInfo[] all) =>
    ev.EventHandlerType!.GetGenericArguments().Select(t => t.FullName).SequenceEqual(all.Select(p => p.ParameterType.FullName));

void Value(XAttribute a, Type target, Type element, string file)
{
    var text = a.Value;
    if (Regex.Match(text, @"^\{(Theme|Static)Resource (\w+)\}$") is { Success: true } m)
    {
        var key = m.Groups[2].Value;
        // The system colours are supplied by the platform, not by a file.
        if (Regex.IsMatch(key, "^SystemColor(Window|WindowText|Highlight|HighlightText|HotLight|GrayText|ButtonFace|ButtonText)Color$")) { Check(target.Name == "Color", a, file, $"{key} is a colour"); return; }
        Check(resources.ContainsKey(key), a, file, $"no resource {key}");
        if (!resources.TryGetValue(key, out var resource)) return;
        while (resource.Name.LocalName == "StaticResource" && resources.TryGetValue(resource.Attribute("ResourceKey")!.Value, out var next)) resource = next;
        if (resource.Name.LocalName == "Style") Check(target.Name == "Style" && Bases(element).Any(t => t.Name == resource.Attribute("TargetType")!.Value.Split(':')[^1]), a, file, $"style {key} is not for {element.Name}");
        else if (Find(Ui, resource.Name.LocalName) is { } type) Check(Takes(target, type), a, file, $"{key} is a {type.Name}, not a {target.Name}");
        return;
    }
    if (text == "{x:Null}") { Check(!target.IsValueType, a, file, $"{a.Name.LocalName} cannot be null"); return; }
    Check(!text.StartsWith('{'), a, file, $"markup {text} is not known to this lint");
    if (target.IsEnum) Check(text.Split(',').All(v => target.GetField(v.Trim()) is not null), a, file, $"{target.Name} has no {text}");
    else switch (target.Name)
    {
        case "Boolean": Check(text is "True" or "False", a, file, $"{text} is not a boolean"); break;
        case "Double": Check(text == "Auto" || Number(text), a, file, $"{text} is not a number"); break;
        case "Int32": Check(int.TryParse(text, out _), a, file, $"{text} is not an integer"); break;
        case "GridLength": Check(text is "Auto" || Number(text.TrimEnd('*') is { Length: > 0 } n ? n : "1"), a, file, $"{text} is not a grid length"); break;
        case "Thickness" or "CornerRadius": Check(text.Split(',').Length is 1 or 2 or 4 && text.Split(',').All(Number), a, file, $"{text} is not a {target.Name}"); break;
        case "Color": Check(Regex.IsMatch(text, "^#([0-9A-F]{6}|[0-9A-F]{8})$"), a, file, $"{text} is not a colour"); break;
        case "Brush": Check(text == "Transparent" || text.StartsWith('#'), a, file, $"{text} is not a brush"); break;
        case "ImageSource":
            Check(text.StartsWith("ms-appx:///") && File.Exists(Path.Combine(windows, "NightWord", text[11..])), a, file, $"no file {text}"); break;
        case "String" or "Object": checks++; break;
        default: Check(false, a, file, $"cannot check a {target.Name} ({a.Name.LocalName}=\"{text}\")"); break;
    }
}

static bool Number(string text) => double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out _);

void Stubs()
{
    var source = File.ReadAllText(Path.Combine(windows, "NightWord.TypeCheck", "XamlStubs.cs"));
    var classes = Regex.Matches(source, @"partial class (\w+)\s*\{(.*?)\n\}", RegexOptions.Singleline)
        .ToDictionary(m => m.Groups[1].Value, m => new SortedSet<string>(Regex.Matches(m.Groups[2].Value, @"private (\w+) (\w+) = null!;").Select(f => $"{f.Groups[1].Value} {f.Groups[2].Value}")));
    foreach (var (name, inXaml) in names)
    {
        checks++;
        var stubs = classes.GetValueOrDefault(name) ?? [];
        foreach (var missing in inXaml.Except(stubs)) errors.Add($"XamlStubs.cs: {name} lacks '{missing}'");
        foreach (var extra in stubs.Except(inXaml)) errors.Add($"XamlStubs.cs: {name} has '{extra}', which the XAML does not");
    }
}

void Themes()
{
    var app = XDocument.Load(Path.Combine(windows, "NightWord", "App.xaml"));
    var themes = app.Descendants().Where(e => e.Name.LocalName == "ResourceDictionary" && e.Attribute(x + "Key") is not null).ToDictionary(e => e.Attribute(x + "Key")!.Value,
        e => e.Elements().ToDictionary(b => b.Attribute(x + "Key")!.Value, b => b.Attribute("Color")?.Value ?? ""));
    checks++;
    if (!themes.Keys.Order().SequenceEqual(["Dark", "HighContrast", "Light"])) errors.Add("App.xaml: needs the themes Light, Dark and HighContrast");
    foreach (var (name, brushes) in themes)
    {
        checks++;
        if (!brushes.Keys.Order().SequenceEqual(themes["Light"].Keys.Order())) errors.Add($"App.xaml: {name} and Light define different keys");
        foreach (var (front, back, least) in new[]
        {
            ("Ink", "Sheet", 4.5), ("SelectedInk", "Selection", 4.5), ("Ink", "Placeholder", 4.5), // text
            ("Ink", "Sheet", 3.0), // the caret, which is drawn in Ink
            ("PlaceholderBorder", "Sheet", 3.0), ("PlaceholderBorder", "Placeholder", 3.0), ("FocusRing", "Desk", 3.0), ("FocusRing", "Sheet", 3.0),
        })
        {
            checks++;
            if (!brushes.TryGetValue(front + "Brush", out var f) || !brushes.TryGetValue(back + "Brush", out var b)) { errors.Add($"App.xaml: {name} lacks {front} or {back}"); continue; }
            if (name == "HighContrast")
            {
                // The user picks these colours; only the pairs the system defines together are safe.
                var pair = (f.Replace("{ThemeResource SystemColor", ""), b.Replace("{ThemeResource SystemColor", ""));
                if (pair is not (("WindowTextColor}", "WindowColor}") or ("HighlightTextColor}", "HighlightColor}"))) errors.Add($"App.xaml: HighContrast {front} on {back} is not a system pair");
                continue;
            }
            var ratio = Contrast(f, b);
            Console.WriteLine($"  {name,-5} {front} on {back}: {ratio:0.00}:1 (needs {least:0.0})");
            if (ratio < least) errors.Add($"App.xaml: {name} {front} on {back} is {ratio:0.00}:1, needs {least}:1");
        }
    }
}

// WCAG 2.x contrast ratio of two opaque #AARRGGBB colours.
static double Contrast(string a, string b)
{
    var (la, lb) = (Luminance(a), Luminance(b));
    return (Math.Max(la, lb) + 0.05) / (Math.Min(la, lb) + 0.05);

    static double Luminance(string c)
    {
        if (!c.StartsWith("#FF") || c.Length != 9) throw new FormatException($"{c} is not an opaque colour");
        double Channel(int at) { var v = Convert.ToInt32(c.Substring(at, 2), 16) / 255.0; return v <= 0.04045 ? v / 12.92 : Math.Pow((v + 0.055) / 1.055, 2.4); }
        return 0.2126 * Channel(3) + 0.7152 * Channel(5) + 0.0722 * Channel(7);
    }
}
