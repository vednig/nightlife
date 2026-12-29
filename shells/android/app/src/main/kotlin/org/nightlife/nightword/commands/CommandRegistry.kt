package org.nightlife.nightword.commands

import android.view.KeyEvent
import org.json.JSONObject

/** A hardware-keyboard chord. */
data class KeyChord(val keyCode: Int, val ctrl: Boolean = false, val shift: Boolean = false, val alt: Boolean = false) {
    companion object {
        /** Parses registry notation such as "Ctrl+Shift+S" or "F12". Returns null for "-" or unknown keys. */
        fun parse(text: String): KeyChord? {
            var rest = text.trim()
            var ctrl = false
            var shift = false
            var alt = false
            while (true) {
                when {
                    rest.startsWith("Ctrl+") -> { ctrl = true; rest = rest.substring(5) }
                    rest.startsWith("Shift+") -> { shift = true; rest = rest.substring(6) }
                    rest.startsWith("Alt+") -> { alt = true; rest = rest.substring(4) }
                    else -> break
                }
            }
            val code = keyCode(rest) ?: return null
            return KeyChord(code, ctrl, shift, alt)
        }

        private fun keyCode(name: String): Int? {
            if (name.length == 1) {
                return when (val c = name[0].uppercaseChar()) {
                    in 'A'..'Z' -> KeyEvent.KEYCODE_A + (c - 'A')
                    in '0'..'9' -> KeyEvent.KEYCODE_0 + (c - '0')
                    ';' -> KeyEvent.KEYCODE_SEMICOLON
                    '=' -> KeyEvent.KEYCODE_EQUALS
                    '-' -> null
                    ',' -> KeyEvent.KEYCODE_COMMA
                    '.' -> KeyEvent.KEYCODE_PERIOD
                    '`' -> KeyEvent.KEYCODE_GRAVE
                    else -> null
                }
            }
            val f = name.removePrefix("F").toIntOrNull()
            if (name.startsWith("F") && f != null && f in 1..12) return KeyEvent.KEYCODE_F1 + f - 1
            return when (name) {
                "Enter" -> KeyEvent.KEYCODE_ENTER
                "Esc" -> KeyEvent.KEYCODE_ESCAPE
                else -> null
            }
        }
    }
}

/**
 * The shared command registry from `nl_command_list`:
 * `{"v":1,"commands":[{"id","label","shortcut":{"default":"Ctrl+B","apple":"Cmd+B"},"owner"}]}`.
 * Android uses the `default` (Ctrl) chord. BRIDGE.md v1.0 does not spell the schema out; this is what
 * core/bridge/commands.blood emits.
 */
class CommandRegistry(commands: List<Command>) {
    data class Command(val id: String, val label: String, val shortcut: String?)

    private val byId = commands.associateBy { it.id }
    private val chords = LinkedHashMap<KeyChord, String>()
    val conflicts: List<String>

    init {
        val found = ArrayList<String>()
        for (command in commands) {
            val chord = command.shortcut?.let(KeyChord::parse) ?: continue
            // Commands this shell does not implement must not claim or contest a chord.
            if (command.id !in HANDLED) continue
            val first = chords.putIfAbsent(chord, command.id)
            if (first != null && first != command.id) found += "${command.shortcut}: $first, ${command.id}"
        }
        conflicts = found
    }

    fun match(chord: KeyChord): String? = chords[chord]

    fun shortcut(id: String): String? = byId[id]?.shortcut?.takeIf { KeyChord.parse(it) != null }

    companion object {
        const val NEW = "file.new"
        const val OPEN = "file.open"
        const val SAVE = "file.save"
        const val SAVE_AS = "file.save_as"
        const val UNDO = "edit.undo"
        const val REDO = "edit.redo"
        const val SELECT_ALL = "edit.select_all"
        const val CLOSE = "file.close"
        const val CUT = "edit.cut"
        const val COPY = "edit.copy"
        const val PASTE = "edit.paste"
        const val BOLD = "format.bold"
        const val ITALIC = "format.italic"
        const val UNDERLINE = "format.underline"
        val HANDLED = setOf(
            NEW, OPEN, SAVE, SAVE_AS, CLOSE, UNDO, REDO, CUT, COPY, PASTE, SELECT_ALL, BOLD, ITALIC, UNDERLINE,
        )

        val EMPTY = CommandRegistry(emptyList())

        fun parse(json: String): CommandRegistry {
            val array = JSONObject(json).getJSONArray("commands")
            return CommandRegistry(
                (0 until array.length()).map { i ->
                    val o = array.getJSONObject(i)
                    val id = o.getString("id")
                    val shortcut = o.optJSONObject("shortcut")?.optString("default")?.takeIf { it.isNotEmpty() }
                    Command(id, o.optString("label", id), shortcut)
                },
            )
        }
    }
}
