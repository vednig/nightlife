using Nightlife.Interop;

namespace NightWord.Editing;

/// <summary>Ids of the shared command registry (nl_command_list) this shell carries out.</summary>
public static class CommandIds
{
    public const string New = "file.new", Open = "file.open", Save = "file.save", SaveAs = "file.save_as", Close = "file.close",
        Undo = "edit.undo", Redo = "edit.redo", Cut = "edit.cut", Copy = "edit.copy", Paste = "edit.paste", SelectAll = "edit.select_all",
        Bold = "format.bold", Italic = "format.italic", Underline = "format.underline";
}

[Flags]
public enum ShortcutModifiers { None = 0, Ctrl = 1, Shift = 2, Alt = 4 }

/// <param name="Key">A Windows virtual-key code, the same number as Windows.System.VirtualKey.</param>
public readonly record struct Shortcut(ShortcutModifiers Modifiers, int Key)
{
    public static Shortcut? Parse(string? text)
    {
        if (string.IsNullOrWhiteSpace(text)) return null;
        var parts = text.Split('+', StringSplitOptions.TrimEntries);
        var modifiers = ShortcutModifiers.None;
        foreach (var part in parts[..^1])
        {
            if (!Enum.TryParse<ShortcutModifiers>(part, ignoreCase: true, out var modifier)) return null;
            modifiers |= modifier;
        }
        return KeyCode(parts[^1]) is { } key ? new(modifiers, key) : null;
    }

    private static int? KeyCode(string name)
    {
        name = name.ToUpperInvariant();
        if (name.Length == 1 && char.IsAsciiLetterOrDigit(name[0])) return name[0];
        if (name[0..Math.Min(1, name.Length)] == "F" && int.TryParse(name.AsSpan(1), out var f) && f is >= 1 and <= 24) return 0x6F + f;
        return name switch
        {
            "ENTER" => 0x0D, "SPACE" => 0x20, "DELETE" => 0x2E, "INSERT" => 0x2D, "HOME" => 0x24, "END" => 0x23,
            _ => null,
        };
    }
}

/// <summary>Finds commands by key press. Nothing here is specific to this shell: the keys come from the core.</summary>
public sealed class CommandTable
{
    private readonly Dictionary<Shortcut, string> _byKey = [];
    private readonly Dictionary<string, CommandInfo> _byId = [];

    public CommandTable(IEnumerable<CommandInfo> commands)
    {
        foreach (var command in commands)
        {
            _byId[command.id] = command;
            if (Shortcut.Parse(command.shortcut?.@default) is { } key) _byKey[key] = command.id;
        }
    }

    /// <summary>The id bound to exactly this chord. AltGr arrives as Ctrl+Alt, so it never matches a Ctrl shortcut.</summary>
    public string? Find(Shortcut key) => _byKey.GetValueOrDefault(key);

    public string Label(string id) => _byId.TryGetValue(id, out var command) ? command.label : id;

    public string ShortcutText(string id) => _byId.GetValueOrDefault(id)?.shortcut?.@default ?? "";
}
