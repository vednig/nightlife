package org.nightlife.nightword

import android.view.KeyEvent
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.nightlife.nightword.commands.CommandRegistry
import org.nightlife.nightword.commands.KeyChord
import org.nightlife.nightword.editor.DisplayList
import org.nightlife.nightword.editor.Geometry
import org.nightlife.nightword.editor.Pos
import org.nightlife.nightword.editor.TextIndex

class TextIndexTest {
    // "aé€😀" is 1+2+3+4 bytes and 1+1+1+2 UTF-16 units.
    private val index = TextIndex(listOf("aé€😀", "", "two words"))

    @Test fun flatAndByteOffsetsRoundTrip() {
        assertEquals("aé€😀\n\ntwo words", index.text)
        assertEquals(10, index.byteLength(0))
        assertEquals(3, index.toFlat(Pos(0, 6)))
        assertEquals(5, index.toFlat(Pos(0, 10)))
        assertEquals(Pos(1, 0), index.toPos(6))
        assertEquals(Pos(2, 0), index.toPos(7))
        for (flat in listOf(0, 1, 2, 3, 5, 6, 7, 10, 16)) assertEquals(flat, index.toFlat(index.toPos(flat)))
    }

    @Test fun offsetsInsideACharacterSnapBack() {
        assertEquals(Pos(0, 6), index.toPos(4)) // between the surrogates of the emoji
        assertEquals(Pos(0, 1), index.clamp(Pos(0, 2))) // inside é
        assertEquals(index.end, index.clamp(Pos(9, 9)))
    }

    @Test fun movementRespectsClustersAndParagraphs() {
        assertEquals(Pos(0, 10), index.next(Pos(0, 6)))
        assertEquals(Pos(0, 6), index.previous(Pos(0, 10)))
        assertEquals(Pos(1, 0), index.next(Pos(0, 10)))
        assertEquals(Pos(0, 10), index.previous(Pos(1, 0)))
        val combining = TextIndex(listOf("e\u0301x"))
        assertEquals(Pos(0, 3), combining.next(Pos.START))
    }

    @Test fun byteDistanceCountsOneForEachParagraphBreak() {
        assertEquals(1, index.byteDistance(Pos(0, 10), Pos(1, 0)))
        assertEquals(10 + 1 + 0 + 1 + 3, index.byteDistance(Pos.START, Pos(2, 3)))
    }

    @Test fun words() {
        assertEquals(Pos(2, 4) to Pos(2, 9), index.wordAt(Pos(2, 6)))
        assertEquals(Pos(2, 3), index.nextWord(Pos(2, 0)))
        assertEquals(Pos(2, 4), index.previousWord(Pos(2, 9)))
    }
}

class GeometryTest {
    /** "ab " / "cd" wrapped, then an empty paragraph, as core/layout emits them. */
    private val json = """
        {"v":1,"page":{"w":612000,"h":792000,"margin":72000},"pages":1,"lines":[
         {"para":0,"y":72000,"baseline":82000,"h":13000,"runs":[
           {"x":72000,"w":20000,"text":"ab ","byte_start":0,"font":"Carlito","size":11000,"b":1,"i":0,"u":0,"advances":[10000,10000,0]}]},
         {"para":0,"y":85000,"baseline":95000,"h":13000,"runs":[
           {"x":72000,"w":20000,"text":"cd","byte_start":3,"font":"Carlito","size":11000,"b":0,"i":0,"u":0,"advances":[10000,10000]}]},
         {"para":1,"y":98000,"baseline":108000,"h":13000,"runs":[
           {"x":72000,"w":0,"text":"","byte_start":0,"font":"Carlito","size":11000,"b":0,"i":0,"u":0,"advances":[]}]}
        ]}""".trimIndent()
    private val geometry = Geometry(DisplayList.parse(json))

    @Test fun caretAtAWrapPointGoesToTheLaterLine() {
        assertEquals(1, geometry.caret(Pos(0, 3)).line)
        assertEquals(82_000, geometry.caret(Pos(0, 4)).x)
        assertEquals(72_000, geometry.caret(Pos(1, 0)).x)
    }

    @Test fun hitTestingUsesAdvances() {
        assertEquals(Pos(0, 1), geometry.hitTest(83_000, 75_000))
        assertEquals(Pos(0, 2), geometry.hitTest(500_000, 75_000)) // stays on the wrapped line
        assertEquals(Pos(0, 5), geometry.hitTest(500_000, 90_000))
        assertEquals(Pos(1, 0), geometry.hitTest(500_000, 999_000))
    }

    @Test fun verticalMovementAndLineEdges() {
        assertEquals(Pos(0, 4), geometry.vertical(Pos(0, 1), 1, 82_000))
        assertNull(geometry.vertical(Pos(0, 0), -1, 0))
        assertEquals(Pos(0, 3), geometry.lineStart(Pos(0, 5)))
        assertEquals(Pos(0, 5), geometry.lineEnd(Pos(0, 3)))
    }

    @Test fun selectionBoxesSpanLines() {
        val boxes = geometry.selectionBoxes(Pos(0, 1), Pos(0, 4))
        assertEquals(2, boxes.size)
        assertEquals(Geometry.Box(82_000, 72_000, 92_000, 85_000), boxes[0])
        // The end of a paragraph does show the selected break.
        assertEquals(96_000, geometry.selectionBoxes(Pos(0, 3), Pos(1, 0))[0].right)
        assertEquals(Geometry.Box(72_000, 85_000, 82_000, 98_000), boxes[1])
    }

    @Test fun formatIsWhatTheWholeSelectionShares() {
        assertEquals(1, geometry.formatOf(Pos(0, 0), Pos(0, 3)))
        assertEquals(0, geometry.formatOf(Pos(0, 0), Pos(0, 5)))
        assertEquals(1, geometry.formatOf(Pos(0, 2), Pos(0, 2)))
    }
}

class CommandRegistryTest {
    private fun command(id: String, chord: String) =
        """{"id":"$id","label":"$id","shortcut":{"default":"$chord","apple":"x"},"owner":"core"}"""

    @Test fun readsTheCoreSchema() {
        val registry = CommandRegistry.parse(
            """{"v":1,"commands":[${command("format.bold", "Ctrl+B")},${command("file.save_as", "F12")}]}""",
        )
        assertEquals("format.bold", registry.match(KeyChord(KeyEvent.KEYCODE_B, ctrl = true)))
        assertEquals("file.save_as", registry.match(KeyChord(KeyEvent.KEYCODE_F12)))
        assertNull(registry.match(KeyChord(KeyEvent.KEYCODE_B)))
        assertNull(registry.match(KeyChord(KeyEvent.KEYCODE_B, ctrl = true, shift = true)))
        assertEquals("Ctrl+B", registry.shortcut("format.bold"))
        assertTrue(registry.conflicts.isEmpty())
    }

    @Test fun reportsConflicts() {
        val registry = CommandRegistry.parse(
            """{"v":1,"commands":[${command("edit.undo", "Ctrl+Z")},${command("edit.redo", "Ctrl+Z")}]}""",
        )
        assertEquals(1, registry.conflicts.size)
        assertEquals("edit.undo", registry.match(KeyChord(KeyEvent.KEYCODE_Z, ctrl = true)))
    }
}
