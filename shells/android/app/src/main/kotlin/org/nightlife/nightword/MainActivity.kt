package org.nightlife.nightword

import android.os.Bundle
import android.view.KeyEvent
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.commands.KeyChord
import org.nightlife.nightword.ui.AppScreen
import org.nightlife.nightword.ui.NightWordTheme
import org.nightlife.nightword.view.PlainClipboard

class MainActivity : ComponentActivity() {
    val editor: EditorViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        setContent {
            NightWordTheme { pageColors -> AppScreen(editor, pageColors, onClose = ::finish) }
        }
    }

    /**
     * Finishing is the user closing a document they have saved or chosen to discard. Any other stop
     * may be the last the process hears, so the draft is brought up to date.
     */
    override fun onStop() {
        super.onStop()
        if (isFinishing) editor.dropDraft() else editor.syncDraft()
    }

    /** Command shortcuts work wherever focus is; which chord means what comes from the core's registry. */
    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action == KeyEvent.ACTION_DOWN && !event.isMetaPressed) {
            val chord = KeyChord(event.keyCode, event.isCtrlPressed, event.isShiftPressed, event.isAltPressed)
            val command = editor.commands.match(chord)
            if (command != null) {
                if (event.repeatCount == 0 || command == CommandRegistry.UNDO || command == CommandRegistry.REDO) {
                    run(command)
                }
                return true
            }
        }
        return super.dispatchKeyEvent(event)
    }

    private fun run(command: String) {
        when (command) {
            CommandRegistry.NEW -> editor.requestNew()
            CommandRegistry.OPEN -> editor.requestOpen()
            CommandRegistry.SAVE -> editor.requestSave()
            CommandRegistry.SAVE_AS -> editor.requestSaveAs()
            CommandRegistry.CLOSE -> editor.unlessDirty(::finish)
            else -> editor.guard {
                val s = editor.session ?: return@guard
                when (command) {
                    CommandRegistry.UNDO -> s.undo()
                    CommandRegistry.REDO -> s.redo()
                    CommandRegistry.SELECT_ALL -> s.selectAll()
                    CommandRegistry.CUT -> PlainClipboard.cut(this, s)
                    CommandRegistry.COPY -> PlainClipboard.copy(this, s)
                    CommandRegistry.PASTE -> editor.paste()
                    CommandRegistry.BOLD -> s.toggle(1)
                    CommandRegistry.ITALIC -> s.toggle(2)
                    CommandRegistry.UNDERLINE -> s.toggle(4)
                }
            }
        }
    }
}
