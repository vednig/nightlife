using System.Globalization;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Xml;
using System.Xml.Linq;

public sealed record LintResult(List<string> Errors, List<string> Contrast) { public int Checks; }

/// <summary>
/// The rules, all checked against the assemblies NightWord.TypeCheck was compiled with:
/// <list type="bullet">
/// <item>x:Class exists, belongs to one file, and derives from the root element's type</item>
/// <item>elements exist and can be created; content and text go where the type takes them; no property is set twice</item>
/// <item>properties, attached properties, enum values and numbers are valid; event handlers have the event's signature</item>
/// <item>names are unique per namescope (every template has its own); XamlStubs.cs declares exactly the names of the page's</item>
/// <item>dictionary entries have a key, once; resources exist, fit the property, and StaticResource looks only backwards</item>
/// <item>x:Bind paths lead to members of the page, or of x:DataType in a template, whose type fits</item>
/// <item>the three themes define the same keys, and the page's colours have enough contrast</item>
/// </list>
/// </summary>
public sealed class Linter : IDisposable
{
    private const string Ui = "http://schemas.microsoft.com/winfx/2006/xaml/presentation";
    private const BindingFlags Own = BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly;
    private const BindingFlags Everything = Own | BindingFlags.NonPublic | BindingFlags.Static;
    private static readonly XNamespace X = "http://schemas.microsoft.com/winfx/2006/xaml";
    private static readonly string[] UiNamespaces = ["Controls", "Controls.Primitives", "", "Shapes", "Media", "Documents", "Automation", "Input", "Media.Animation", "Media.Imaging"];

    private readonly string _windows;
    private readonly MetadataLoadContext _metadata;
    private readonly Dictionary<string, Type> _types = [];
    private readonly Dictionary<string, XElement> _winui = [];

    // State of one run.
    private LintResult _result = new([], []);
    private Dictionary<string, XElement> _resources = [];
    private string _file = "";
    private Type _owner = null!;

    /// <summary>A XAML namescope: the page's, or a template's. <paramref name="Bind"/> is where x:Bind paths start.</summary>
    private sealed record Scope(Type? Bind, bool Template) { public Dictionary<string, string> Names { get; } = []; }

    public Linter(string windows)
    {
        _windows = windows;
        var bin = Path.Combine(windows, "NightWord.TypeCheck", "bin");
        var list = (Directory.Exists(bin) ? Directory.GetFiles(bin, "references.txt", SearchOption.AllDirectories) : [])
            .OrderByDescending(File.GetLastWriteTimeUtc).FirstOrDefault() ?? throw new FileNotFoundException("Build NightWord.TypeCheck first.");
        var references = File.ReadAllLines(list).Where(File.Exists).ToList();
        _metadata = new(new PathAssemblyResolver(references.GroupBy(Path.GetFileName).Select(g => g.First())), "System.Runtime");
        foreach (var path in references)
        {
            var name = Path.GetFileName(path);
            if (!name.StartsWith("Microsoft.") && !name.StartsWith("Night") && !name.StartsWith("WinRT")) continue;
            foreach (var type in _metadata.LoadFromAssemblyPath(path).GetTypes()) if (type.FullName is { } full) _types.TryAdd(full, type);
        }
        var winui = references.First(r => Path.GetFileName(r) == "Microsoft.WinUI.dll");
        foreach (var e in XDocument.Load(Path.Combine(Path.GetDirectoryName(winui)!, "Microsoft.WinUI", "Themes", "generic.xaml")).Descendants())
            if (Key(e) is { } key) _winui[key] = e;
    }

    public void Dispose() => _metadata.Dispose();

    public string PathOf(string file) => Path.Combine(_windows, "NightWord", file);

    /// <param name="changed">File names with the text to check instead of what is on disk.</param>
    public LintResult Run(IReadOnlyDictionary<string, string>? changed = null)
    {
        _result = new([], []);
        _resources = new(_winui);
        var documents = new List<(string File, XDocument Xaml)>();
        foreach (var path in Directory.GetFiles(Path.Combine(_windows, "NightWord"), "*.xaml").Order())
        {
            _file = Path.GetFileName(path);
            try { documents.Add((_file, XDocument.Parse(changed?.GetValueOrDefault(_file) ?? File.ReadAllText(path), LoadOptions.SetLineInfo))); }
            catch (XmlException e) { _result.Errors.Add($"{_file}({e.LineNumber}): {e.Message}"); }
        }
        var app = documents.FirstOrDefault(d => d.File == "App.xaml").Xaml;
        foreach (var e in app?.Descendants() ?? []) if (Key(e) is { } key) _resources[key] = e;

        var stubs = Stubs();
        var classes = new HashSet<string>();
        foreach (var (file, xaml) in documents)
        {
            _file = file;
            var root = xaml.Root!;
            var name = root.Attribute(X + "Class")?.Value;
            Check(name is not null, root, "the root element has no x:Class");
            if (name is null) continue;
            Check(classes.Add(name), root, $"x:Class {name} is used by another file too");
            var owner = _types.GetValueOrDefault(name);
            Check(owner is not null, root, $"x:Class {name} does not exist");
            if (owner is null) continue;
            _owner = owner;
            Check(Find(root.Name.Namespace, root.Name.LocalName)?.FullName == owner.BaseType?.FullName, root, $"{name} derives from {owner.BaseType?.Name}, not {root.Name.LocalName}");

            var page = new Scope(owner, Template: false);
            Element(root, page, inDictionary: false);
            var fields = stubs.GetValueOrDefault(owner.Name) ?? [];
            foreach (var (field, type) in page.Names) Check(fields.GetValueOrDefault(field) == type, root, $"XamlStubs.cs lacks '{type} {field}' in {owner.Name}");
            foreach (var field in fields.Keys.Except(page.Names.Keys)) Check(false, root, $"XamlStubs.cs has {owner.Name}.{field}, the XAML does not");
        }
        if (app is not null) Themes(app);
        return _result;
    }

    private void Check(bool ok, XObject at, string message)
    {
        _result.Checks++;
        if (!ok) _result.Errors.Add($"{_file}({((IXmlLineInfo)at).LineNumber}): {message}");
    }

    // ---- Types and members ----

    private Type? Find(XNamespace ns, string name) =>
        ns.NamespaceName.StartsWith("using:") ? _types.GetValueOrDefault($"{ns.NamespaceName[6..]}.{name}")
        : ns.NamespaceName != Ui ? null
        : UiNamespaces.Select(n => _types.GetValueOrDefault($"Microsoft.UI.Xaml{(n == "" ? "" : ".")}{n}.{name}")).FirstOrDefault(t => t is { IsPublic: true });

    /// <summary>A type written as "prefix:Name" in an attribute.</summary>
    private Type? Named(XElement at, string text)
    {
        var parts = text.Split(':');
        var ns = parts.Length == 2 ? at.GetNamespaceOfPrefix(parts[0]) : at.GetDefaultNamespace();
        return ns == X ? typeof(object).Assembly.GetType($"System.{parts[^1]}") is { } t ? _metadata.CoreAssembly!.GetType(t.FullName!) ?? _metadata.LoadFromAssemblyName("System.Runtime").GetType(t.FullName!) : null
            : ns is null ? null : Find(ns, parts[^1]);
    }

    private static IEnumerable<Type> Bases(Type type) { for (var t = type; t is not null; t = t.BaseType) yield return t; }
    private static PropertyInfo? Property(Type type, string name) => Bases(type).Select(t => t.GetProperty(name, Own)).FirstOrDefault(p => p is not null);
    private static EventInfo? Event(Type type, string name) => Bases(type).Select(t => t.GetEvent(name, Own)).FirstOrDefault(e => e is not null);
    private static bool Is(Type type, string? fullName) => Bases(type).Any(t => t.FullName == fullName);
    private static bool Takes(Type target, Type value) => target.FullName == "System.Object" || Is(value, target.FullName) || value.GetInterfaces().Any(i => i.FullName == target.FullName);
    private static bool IsTemplate(Type type) => Is(type, "Microsoft.UI.Xaml.FrameworkTemplate");
    private static bool IsDictionary(Type type) => Is(type, "Microsoft.UI.Xaml.ResourceDictionary");
    private static Type Plain(Type type) => type.Name == "Nullable`1" ? type.GetGenericArguments()[0] : type;

    // ---- Elements ----

    private void Element(XElement e, Scope scope, bool inDictionary)
    {
        Directives(e, scope, inDictionary);
        if (e.Name == XName.Get("StaticResource", Ui))
        {
            _ = Resource(e, e.Attribute("ResourceKey")?.Value ?? "", isStatic: true);
            return;
        }
        var type = Find(e.Name.Namespace, e.Name.LocalName);
        Check(type is not null, e, $"unknown element {e.Name.LocalName}");
        if (type is null) return;
        if (e.Parent is not null) Check(!type.IsAbstract && type.GetConstructor(Type.EmptyTypes) is not null, e, $"{type.Name} cannot be created");

        var set = new HashSet<string>();
        void Set(string property, XObject at) => Check(set.Add(property), at, $"{type.Name}.{property} is set twice");
        foreach (var a in e.Attributes().Where(a => !a.IsNamespaceDeclaration && a.Name.Namespace != X))
        {
            Set(a.Name.LocalName, a);
            Attribute(a, type, scope);
        }

        var children = e.Elements().Where(c => !c.Name.LocalName.Contains('.')).ToList();
        var text = e.Nodes().OfType<XText>().FirstOrDefault(t => t.Value.Trim().Length > 0);
        if (IsTemplate(type))
        {
            Check(children.Count == 1 && text is null, e, $"{type.Name} takes one element");
            var data = e.Attribute(X + "DataType");
            var bind = data is null ? null : Named(e, data.Value);
            if (data is not null) Check(bind is not null, data, $"x:DataType {data.Value} does not exist");
            var inner = new Scope(bind, Template: true);
            foreach (var c in children) Element(c, inner, inDictionary: false);
        }
        else if (IsDictionary(type))
        {
            Check(text is null, e, $"{type.Name} takes no text");
            Entries(children, scope);
        }
        else if (children.Count > 0 || text is not null)
        {
            var content = Bases(type).SelectMany(t => t.GetCustomAttributesData()).FirstOrDefault(d => d.AttributeType.Name == "ContentPropertyAttribute")?.NamedArguments[0].TypedValue.Value as string;
            var property = content is null ? null : Property(type, content);
            Check(property is not null, e, $"{type.Name} takes no content");
            if (property is not null)
            {
                Set(property.Name, e);
                if (text is not null) Check(children.Count == 0 && (property.PropertyType.FullName is "System.Object" or "System.String" || property.Name == "Inlines"), text, $"{type.Name} takes no text");
                Children(property.PropertyType, children, e);
            }
            foreach (var c in children) Element(c, scope, inDictionary: false);
        }

        foreach (var c in e.Elements().Where(c => c.Name.LocalName.Contains('.')))
        {
            Set(Bases(type).Any(t => c.Name.LocalName.StartsWith(t.Name + ".")) ? c.Name.LocalName.Split('.')[1] : c.Name.LocalName, c);
            PropertyElement(c, type, scope);
        }
    }

    private void PropertyElement(XElement c, Type type, Scope scope)
    {
        var parts = c.Name.LocalName.Split('.');
        var target = Bases(type).Any(t => t.Name == parts[0]) ? Property(type, parts[1])?.PropertyType
            : Find(c.Name.Namespace, parts[0])?.GetMethod("Set" + parts[1], BindingFlags.Public | BindingFlags.Static)?.GetParameters()[1].ParameterType;
        Check(target is not null, c, $"{type.Name} has no {c.Name.LocalName}");
        Check(!c.HasAttributes, c, $"{c.Name.LocalName} takes no attributes");
        Check(!c.Nodes().OfType<XText>().Any(t => t.Value.Trim().Length > 0), c, $"text in {c.Name.LocalName} is not known to this lint");
        var inner = c.Elements().ToList();
        if (target is null) return;
        var entries = parts[1] == "ThemeDictionaries" || (IsDictionary(target) && !(inner.Count == 1 && inner[0].Name.LocalName == "ResourceDictionary"));
        if (entries)
        {
            Entries(inner, scope);
            return;
        }
        Children(target, inner, c);
        foreach (var e in inner) Element(e, scope, inDictionary: false);
    }

    private void Children(Type target, List<XElement> inner, XElement at)
    {
        var item = target.GetInterfaces().Append(target).FirstOrDefault(i => i.IsGenericType && i.Name is "IList`1")?.GetGenericArguments()[0];
        Check(item is not null || inner.Count <= 1, at, $"{at.Name.LocalName} takes one child, not {inner.Count}");
        foreach (var c in inner)
            if (Find(c.Name.Namespace, c.Name.LocalName) is { } t)
                Check(Takes(item ?? target, t), c, $"{at.Name.LocalName} cannot hold a {t.Name}");
    }

    private void Entries(List<XElement> entries, Scope scope)
    {
        var keys = new HashSet<string>();
        foreach (var e in entries)
        {
            // A style without a key applies to its target type, which then is the key. x:Name also counts as one.
            var key = Key(e) ?? e.Attribute(X + "Name")?.Value ?? (e.Name.LocalName == "Style" && e.Attribute("TargetType") is { } t ? $"style for {t.Value}" : null);
            Check(key is not null, e, $"{e.Name.LocalName} in a resource dictionary has no x:Key");
            if (key is not null) Check(keys.Add(key), e, $"the key {key} is used twice in this dictionary");
            Element(e, scope, inDictionary: true);
        }
    }

    // ---- x: attributes ----

    private static string? Key(XElement e) => e.Attribute(X + "Key")?.Value;

    private void Directives(XElement e, Scope scope, bool inDictionary)
    {
        foreach (var a in e.Attributes().Where(a => a.Name.Namespace == X))
            switch (a.Name.LocalName)
            {
                case "Class": Check(e.Parent is null, a, "x:Class belongs on the root element"); break;
                case "Key": Check(inDictionary, a, "x:Key outside a resource dictionary"); break;
                case "DataType": Check(e.Name.LocalName == "DataTemplate", a, "x:DataType belongs on a DataTemplate"); break;
                case "Name": break;
                default: Check(false, a, $"x:{a.Name.LocalName} is not known to this lint"); break;
            }
        var names = e.Attributes().Where(a => a.Name == X + "Name" || a.Name == "Name").ToList();
        Check(names.Count <= 1, e, "both x:Name and Name are set");
        foreach (var a in names)
        {
            Check(Regex.IsMatch(a.Value, @"^[\p{L}_][\p{L}\p{Nd}_]*$"), a, $"'{a.Value}' is not a valid name");
            Check(scope.Names.TryAdd(a.Value, e.Name.LocalName), a, $"the name {a.Value} is used twice in this {(scope.Template ? "template" : "file")}");
        }
    }

    // ---- Attributes and values ----

    private void Attribute(XAttribute a, Type type, Scope scope)
    {
        var name = a.Name.LocalName;
        if (name.Contains('.'))
        {
            var parts = name.Split('.');
            var setter = Find(a.Name.Namespace == XNamespace.None ? Ui : a.Name.Namespace, parts[0])?.GetMethod("Set" + parts[1], BindingFlags.Public | BindingFlags.Static);
            Check(setter is not null, a, $"no attached property {name}");
            if (setter is not null) Value(a, setter.GetParameters()[1].ParameterType, type, scope);
        }
        else if (Event(type, name) is { } ev)
        {
            var handler = Regex.Match(a.Value, @"^\{x:Bind\s+(.*)\}$") is { Success: true } bind ? bind.Groups[1].Value.Trim() : null;
            if (handler is not null && handler.Contains('.')) { Check(false, a, $"the handler path {handler} is not known to this lint"); return; }
            if (handler is not null && scope.Template) { Check(false, a, "x:Bind handlers in templates are not known to this lint"); return; }
            Check(Handles(handler ?? a.Value, ev, mayIgnoreArguments: handler is not null), a, $"{_owner.Name} has no handler {handler ?? a.Value} that fits {type.Name}.{name}");
        }
        else
        {
            var property = Property(type, name);
            Check(property?.SetMethod is { IsPublic: true }, a, $"{type.Name} has no settable property or event {name}");
            if (property is not null) Value(a, property.PropertyType, type, scope);
        }
    }

    private bool Handles(string method, EventInfo ev, bool mayIgnoreArguments)
    {
        // TypedEventHandler<TSender, TArgs>: the parameters are the type arguments.
        var wanted = ev.EventHandlerType!.IsGenericType ? ev.EventHandlerType.GetGenericArguments() : [.. ev.EventHandlerType.GetMethod("Invoke")!.GetParameters().Select(p => p.ParameterType)];
        return Bases(_owner).SelectMany(t => t.GetMethods(Everything)).Where(m => m.Name == method).Select(m => m.GetParameters())
            .Any(got => (mayIgnoreArguments && got.Length == 0) || (got.Length == wanted.Length && got.Zip(wanted).All(p => Takes(p.First.ParameterType, p.Second))));
    }

    private void Value(XAttribute a, Type target, Type element, Scope scope)
    {
        var text = a.Value;
        target = Plain(target);
        if (Regex.Match(text, @"^\{(Theme|Static)Resource\s+([\w.]+)\}$") is { Success: true } m)
        {
            var key = m.Groups[2].Value;
            // The system colours are supplied by the platform, not by a file.
            if (Regex.IsMatch(key, "^SystemColor(Window|WindowText|Highlight|HighlightText|HotLight|GrayText|ButtonFace|ButtonText)Color$")) { Check(target.Name == "Color", a, $"{key} is a colour"); return; }
            if (Resource(a, key, m.Groups[1].Value == "Static") is not { } resource) return;
            if (resource.Name.LocalName == "Style") Check(target.Name == "Style" && Bases(element).Any(t => t.Name == resource.Attribute("TargetType")?.Value.Split(':')[^1]), a, $"style {key} is not for {element.Name}");
            else if (Find(resource.Name.Namespace, resource.Name.LocalName) is { } type) Check(Takes(target, type), a, $"{key} is a {type.Name}, not a {target.Name}");
            return;
        }
        if (text.StartsWith("{x:Bind")) { Bind(a, target, scope); return; }
        if (text == "{x:Null}") { Check(!target.IsValueType, a, $"{a.Name.LocalName} cannot be null"); return; }
        Check(!text.StartsWith('{'), a, $"markup {text} is not known to this lint");
        if (target.IsEnum)
        {
            var values = text.Split(',');
            Check(values.Length == 1 || target.GetCustomAttributesData().Any(d => d.AttributeType.Name == "FlagsAttribute"), a, $"{target.Name} takes one value");
            foreach (var value in values) Check(target.GetField(value.Trim(), BindingFlags.Public | BindingFlags.Static) is not null, a, $"{target.Name} has no {value.Trim()}");
        }
        else switch (target.Name)
        {
            case "Boolean": Check(text is "True" or "False", a, $"{text} is not a boolean"); break;
            case "Double": Check((text == "Auto" && a.Name.LocalName is "Width" or "Height") || Number(text), a, $"{text} is not a number"); break;
            case "Int32": Check(int.TryParse(text, out _), a, $"{text} is not an integer"); break;
            case "GridLength": Check(text is "Auto" or "*" || Number(text.EndsWith('*') ? text[..^1] : text), a, $"{text} is not a grid length"); break;
            case "Thickness" or "CornerRadius": Check(text.Split(',').Length is 1 or 2 or 4 && text.Split(',').All(Number), a, $"{text} is not a {target.Name}"); break;
            case "Color": Check(Regex.IsMatch(text, "^#([0-9A-F]{6}|[0-9A-F]{8})$"), a, $"{text} is not a colour"); break;
            case "Brush": Check(text == "Transparent" || Regex.IsMatch(text, "^#([0-9A-F]{6}|[0-9A-F]{8})$"), a, $"{text} is not a brush"); break;
            case "ImageSource":
                Check(text.StartsWith("ms-appx:///") && File.Exists(Path.Combine(_windows, "NightWord", text[11..])), a, $"no file {text}"); break;
            case "String" or "Object": _result.Checks++; break;
            default: Check(false, a, $"a {target.Name} ({a.Name.LocalName}=\"{text}\") is not known to this lint"); break;
        }
    }

    private static bool Number(string text) => double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out _);

    // ---- Resources ----

    /// <summary>The nearest resource, following aliases: in the dictionaries around the element, then the app's and WinUI's.</summary>
    private XElement? Resource(XObject at, string key, bool isStatic)
    {
        var from = at as XElement ?? at.Parent!;
        XElement? found = null;
        var forward = false;
        foreach (var around in from.AncestorsAndSelf())
        {
            var entries = around.Name.LocalName == "ResourceDictionary" ? around.Elements()
                : around.Elements().Where(c => c.Name.LocalName.EndsWith(".Resources")).SelectMany(r => r.Elements().Concat(r.Elements().Where(d => d.Name.LocalName == "ResourceDictionary").Elements()));
            found = entries.FirstOrDefault(e => Key(e) == key);
            if (found is null) continue;
            forward = isStatic && XNode.CompareDocumentOrder(found, from) >= 0;
            break;
        }
        found ??= _resources.GetValueOrDefault(key);
        Check(found is not null, at, $"no resource {key}");
        Check(!forward, at, $"StaticResource {key} is defined only further down");
        for (var i = 0; i < 10 && !forward && found?.Name.LocalName == "StaticResource"; i++) found = _resources.GetValueOrDefault(found.Attribute("ResourceKey")?.Value ?? "");
        return found;
    }

    // ---- x:Bind ----

    private void Bind(XAttribute a, Type target, Scope scope)
    {
        var parts = Regex.Match(a.Value, @"^\{x:Bind\s+(?:Path=)?(?<path>[\w.]+)(?<call>\(\s*\))?(?:\s*,\s*Mode=(?<mode>\w+))?\s*\}$");
        // Function arguments, casts, indexers and converters are not used in the shell. Teach the lint before using them.
        Check(parts.Success, a, $"{a.Value} is not known to this lint");
        if (!parts.Success) return;
        Check(scope.Bind is not null, a, "x:Bind in a template needs x:DataType");
        if (scope.Bind is null) return;
        var mode = parts.Groups["mode"].Value;
        Check(mode is "" or "OneTime" or "OneWay" or "TwoWay", a, $"x:Bind has no mode {mode}");

        var type = scope.Bind;
        var writable = false;
        var path = parts.Groups["path"].Value.Split('.');
        for (var i = 0; i < path.Length; i++)
        {
            var isCall = i == path.Length - 1 && parts.Groups["call"].Success;
            var next = Member(type, path[i], isCall, out writable);
            Check(next is not null, a, $"x:Bind: {type.Name} has no {(isCall ? "method" : "property or field")} {path[i]}");
            if (next is null) return;
            type = next;
        }
        if (mode == "TwoWay") Check(writable, a, $"x:Bind: {path[^1]} cannot be written, as TwoWay needs");
        var value = Plain(type);
        // The compiler converts anything to a string, and a bool to Visibility.
        var fits = Takes(target, value) || target.FullName == "System.String" || (value.Name == "Boolean" && target.Name == "Visibility")
            || (target.Name == "Double" && value.Name is "Int32" or "Single");
        Check(fits, a, $"x:Bind: {string.Join('.', path)} is a {value.Name}, not a {target.Name}");
    }

    /// <summary>Type of a member. Generated code is part of the page, so it sees the page's private members but not those of other classes.</summary>
    private Type? Member(Type type, string name, bool isMethod, out bool writable)
    {
        writable = false;
        foreach (var t in Bases(type).Concat(type.GetInterfaces()))
        {
            bool Seen(bool isPublic, bool isPrivate) => isPublic || t.FullName == _owner.FullName || (!isPrivate && t.Assembly == _owner.Assembly);
            if (isMethod)
            {
                if (t.GetMethods(Everything).FirstOrDefault(m => m.Name == name && m.GetParameters().Length == 0 && Seen(m.IsPublic, m.IsPrivate)) is { } method) return method.ReturnType;
                continue;
            }
            if (t.GetProperty(name, Everything) is { GetMethod: { } get } property && Seen(get.IsPublic, get.IsPrivate))
            {
                writable = property.SetMethod is { } s && Seen(s.IsPublic, s.IsPrivate);
                return property.PropertyType;
            }
            if (t.GetField(name, Everything) is { } field && Seen(field.IsPublic, field.IsPrivate))
            {
                writable = !field.IsInitOnly;
                return field.FieldType;
            }
        }
        return null;
    }

    // ---- Stubs ----

    /// <summary>Class name to field name to type name.</summary>
    private Dictionary<string, Dictionary<string, string>> Stubs()
    {
        var source = File.ReadAllText(Path.Combine(_windows, "NightWord.TypeCheck", "XamlStubs.cs"));
        return Regex.Matches(source, @"partial class (\w+)\s*\{(.*?)\n\}", RegexOptions.Singleline).ToDictionary(m => m.Groups[1].Value,
            m => Regex.Matches(m.Groups[2].Value, @"private (\w+) (\w+) = null!;").ToDictionary(f => f.Groups[2].Value, f => f.Groups[1].Value));
    }

    // ---- Themes and contrast ----

    private void Themes(XDocument app)
    {
        _file = "App.xaml";
        var root = app.Root!;
        // Duplicate keys were reported above; here the first one counts.
        var themes = app.Descendants().Where(e => e.Name.LocalName == "ResourceDictionary" && Key(e) is not null).GroupBy(e => Key(e)!)
            .ToDictionary(g => g.Key, g => g.First().Elements().Where(b => Key(b) is not null).GroupBy(b => Key(b)!).ToDictionary(b => b.Key, b => b.First().Attribute("Color")?.Value ?? ""));
        var complete = themes.Keys.Order().SequenceEqual(["Dark", "HighContrast", "Light"]);
        Check(complete, root, "needs the themes Light, Dark and HighContrast");
        if (!complete) return;
        foreach (var (name, brushes) in themes)
        {
            Check(brushes.Keys.Order().SequenceEqual(themes["Light"].Keys.Order()), root, $"{name} and Light define different keys");
            foreach (var (front, back, least) in new[]
            {
                ("Ink", "Sheet", 4.5), ("SelectedInk", "Selection", 4.5), ("Ink", "Placeholder", 4.5), // text
                ("Ink", "Sheet", 3.0), // the caret, which is drawn in Ink
                ("PlaceholderBorder", "Sheet", 3.0), ("PlaceholderBorder", "Placeholder", 3.0), ("FocusRing", "Desk", 3.0), ("FocusRing", "Sheet", 3.0),
            })
            {
                var (f, b) = (brushes.GetValueOrDefault(front + "Brush"), brushes.GetValueOrDefault(back + "Brush"));
                Check(f is not null && b is not null, root, $"{name} lacks {front} or {back}");
                if (f is null || b is null) continue;
                if (name == "HighContrast")
                {
                    // The user picks these colours; only the pairs the system defines together are safe.
                    var pair = (f.Replace("{ThemeResource SystemColor", ""), b.Replace("{ThemeResource SystemColor", ""));
                    Check(pair is ("WindowTextColor}", "WindowColor}") or ("HighlightTextColor}", "HighlightColor}"), root, $"HighContrast {front} on {back} is not a system pair");
                    continue;
                }
                var opaque = Regex.IsMatch(f, "^#FF[0-9A-F]{6}$") && Regex.IsMatch(b, "^#FF[0-9A-F]{6}$");
                Check(opaque, root, $"{name} {front} and {back} must be opaque #FF colours");
                if (!opaque) continue;
                var ratio = Contrast(f, b);
                _result.Contrast.Add(string.Create(CultureInfo.InvariantCulture, $"{name,-5} {front} on {back}: {ratio:0.00}:1 (needs {least:0.0})"));
                Check(ratio >= least, root, string.Create(CultureInfo.InvariantCulture, $"{name} {front} on {back} is {ratio:0.00}:1, needs {least:0.0}:1"));
            }
        }
    }

    /// <summary>WCAG 2.x contrast ratio of two opaque #AARRGGBB colours.</summary>
    private static double Contrast(string a, string b)
    {
        var (la, lb) = (Luminance(a), Luminance(b));
        return (Math.Max(la, lb) + 0.05) / (Math.Min(la, lb) + 0.05);

        static double Luminance(string c)
        {
            double Channel(int at) { var v = Convert.ToInt32(c.Substring(at, 2), 16) / 255.0; return v <= 0.04045 ? v / 12.92 : Math.Pow((v + 0.055) / 1.055, 2.4); }
            return 0.2126 * Channel(3) + 0.7152 * Channel(5) + 0.0722 * Channel(7);
        }
    }
}
