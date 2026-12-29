package org.nightlife.nightword

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.nightlife.nightword.bridge.JniNative
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.editor.EditorSession
import org.nightlife.nightword.editor.Pos
import java.io.File

/**
 * Drives the shell's parser, caret geometry and editing over a directory of DOCX files with a real
 * core (host build). Skipped unless testsupport/host_tests.sh is given a corpus.
 */
class HostCorpusTest {
    @Test fun walkEditAndRoundTripEveryDocument() {
        val dir = System.getProperty("nightlife.corpus")
        assumeTrue("No corpus given", dir != null && System.getProperty("nightlife.core") == "real")
        val files = File(dir!!).listFiles { f -> f.extension == "docx" || f.extension == "docm" }!!.sorted()
        assertTrue("Empty corpus", files.isNotEmpty())
        NightlifeCore(JniNative).use { core ->
            for (file in files) {
                val doc = try {
                    core.openDocx(file.readBytes())
                } catch (e: NightlifeError) {
                    println("CORPUS ${file.name}: refused ${e.javaClass.simpleName}: ${e.message}")
                    continue
                }
                val report = core.fidelityReport(doc)
                val session = EditorSession(core, doc)
                walk(file.name, session)
                session.reflow(272_000)
                walk(file.name, session)
                session.showPage()
                val before = session.index.text
                session.select(Pos.START)
                session.insert("Edited ")
                session.select(Pos.START, Pos(0, 6))
                // Typed text takes its neighbour's format, so some files start out bold.
                val bold = session.format and 1
                session.toggle(1)
                assertEquals(file.name, bold xor 1, session.format and 1)
                val reopened = core.openDocx(core.saveDocx(doc))
                assertEquals(file.name, session.index.paragraphs, core.paragraphs(reopened))
                session.undo()
                session.undo()
                assertEquals(file.name, before, session.index.text)
                println(
                    "CORPUS ${file.name}: paragraphs=${session.index.paragraphs.size} " +
                        "unsupported=${report.unsupported.map { it.construct }} loss=${report.contentLoss} ok",
                )
                core.closeDocument(reopened)
                core.closeDocument(doc)
            }
        }
    }

    /** Right-arrow must reach the end, Left the start, and hit testing a caret must find its place. */
    private fun walk(name: String, session: EditorSession) {
        session.select(Pos.START)
        var steps = 0
        while (session.caret != session.index.end) {
            val before = session.caret
            session.moveHorizontal(forward = true, extend = false)
            assertTrue("$name: stuck at $before", session.caret > before)
            val caret = session.geometry.caret(session.caret)
            val hit = session.geometry.hitTest(caret.x, caret.y + caret.height / 2)
            val again = session.geometry.caret(hit)
            assertEquals("$name: hit test moved off the line at ${session.caret}", caret.line, again.line)
            assertEquals("$name: hit test moved sideways at ${session.caret}", caret.x, again.x)
            assertTrue("$name: runaway", ++steps < 100_000)
        }
        while (session.caret != Pos.START) {
            val before = session.caret
            session.moveHorizontal(forward = false, extend = false)
            assertTrue("$name: stuck going back at $before", session.caret < before)
        }
        var line = 0
        while (line < session.geometry.list.lines.size) {
            session.moveVertical(1, extend = false)
            line++
        }
        assertEquals("$name: Down does not reach the end", session.index.end.para, session.caret.para)
    }
}
