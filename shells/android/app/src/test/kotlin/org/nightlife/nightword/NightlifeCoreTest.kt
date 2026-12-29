package org.nightlife.nightword

import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import org.nightlife.nightword.bridge.FidelityReport
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.bridge.NlNative
import org.nightlife.nightword.editor.DisplayList
import java.lang.reflect.Proxy

/** Status and trap mapping, against a scripted stand-in for the JNI layer. No native code runs. */
class NightlifeCoreTest {
    private val calls = ArrayList<String>()
    private var status = HashMap<String, Int>()
    private var trapOn: String? = null
    private var trap = 0
    private var version = 0x00010001
    private var lastArgs: List<Any?> = emptyList()
    private val message = "offset is inside a UTF-8 character"

    private val native = freshNative()

    private fun freshNative() = Proxy.newProxyInstance(
        NlNative::class.java.classLoader, arrayOf(NlNative::class.java),
    ) { _, method, args ->
        val name = method.name
        when (name) {
            "lastTrapCode" -> trap
            "statusText" -> "status ${args!![0]}".toByteArray()
            "lastTrapMessage" -> "index out of bounds".toByteArray()
            "abiVersion" -> { trap = 0; version }
            else -> {
                calls += name
                lastArgs = args.orEmpty().toList()
                trap = if (name == trapOn) 7 else 0
                when (name) {
                    "bufLen" -> (args!![2] as LongArray)[0] = message.length.toLong()
                    "bufCopy" -> message.toByteArray().copyInto(args!![2] as ByteArray)
                    "ctxNew", "docNew", "ctxLastError", "txnBegin" -> (args!!.last() as LongArray)[0] = 9
                }
                if (trap != 0) 0 else status[name] ?: 0 // A trapped export returns 0, which looks like success.
            }
        }
    } as NlNative

    @Test fun aTrapIsNotMistakenForSuccess() {
        val core = NightlifeCore(native)
        trapOn = "docNew"
        val error = assertThrows(NightlifeError.Trap::class.java) { core.newDocument() }
        assertEquals(7, error.trapCode)
        assertTrue(error.message!!.startsWith("status 10"))
        assertTrue(error.cause!!.message!!.contains("index out of bounds"))
    }

    @Test fun afterATrapNothingCallsIntoTheCoreAgain() {
        // Trapping in each of these would otherwise be followed by an abort, a buffer free or a context free.
        for (point in listOf("txnInsertText", "txnCommit", "bufLen", "bufCopy", "ctxLastError")) {
            val core = NightlifeCore(freshNative())
            trapOn = point
            status["docUndo"] = 6 // Makes the wrapper ask for the last error.
            assertThrows(point, NightlifeError::class.java) {
                when (point) {
                    "txnInsertText", "txnCommit" -> core.transaction(1) { insert(0, 0, "x") }
                    "ctxLastError" -> core.undo(1)
                    else -> core.commandList()
                }
            }
            assertEquals(point, calls.last())
            val after = calls.size
            assertThrows(NightlifeError.Trap::class.java) { core.newDocument() }
            core.close()
            assertEquals("$point: $calls", after, calls.size)
            trapOn = null
        }
    }

    @Test fun statusCodesCarryTheCoreMessage() {
        val core = NightlifeCore(native)
        status["docUndo"] = 6
        status["docClose"] = 1
        status["docNew"] = 4
        // A shell mistake shows the status text; the core's note is kept for the log.
        val txn = assertThrows(NightlifeError.TxnState::class.java) { core.undo(1) }
        assertEquals("status 6", txn.message)
        assertEquals(message, txn.cause!!.message)
        // For a bad file the core's sentence is what the user sees.
        assertEquals(message, assertThrows(NightlifeError.Format::class.java) { core.newDocument() }.message)
        assertThrows(NightlifeError.InvalidHandle::class.java) { core.closeDocument(1) }
    }

    @Test fun theTrapStatusWithoutARecordAlsoEndsTheContext() {
        val core = NightlifeCore(native)
        status["docUndo"] = 10
        assertThrows(NightlifeError.Trap::class.java) { core.undo(1) }
        val after = calls.size
        assertThrows(NightlifeError.Trap::class.java) { core.newDocument() }
        core.close()
        assertEquals("$calls", after, calls.size)
    }

    @Test fun anInternalErrorWithoutATrapLeavesTheContextAlive() {
        val core = NightlifeCore(native)
        status["docSaveDocx"] = 11
        assertEquals(message, assertThrows(NightlifeError.Internal::class.java) { core.saveDocx(1) }.message)
        // Not a trap: the same context and document stay usable, and are still freed at the end.
        core.transaction(1) { insert(0, 0, "x") }
        assertTrue("txnCommit" in calls)
        core.close()
        assertEquals("ctxFree", calls.last())
    }

    @Test fun aFailureInsideATransactionAborts() {
        val core = NightlifeCore(native)
        status["txnInsertText"] = 7
        assertThrows(NightlifeError.Range::class.java) { core.transaction(1) { insert(0, 0, "x") } }
        assertTrue("txnAbort" in calls)
        assertTrue("txnCommit" !in calls)
    }

    @Test fun callsFromAnotherThreadAreRefused() {
        val core = NightlifeCore(native)
        var caught: Throwable? = null
        Thread { caught = runCatching { core.newDocument() }.exceptionOrNull() }.apply { start(); join() }
        assertTrue(caught is NightlifeError.WrongThread)
        assertTrue("docNew" !in calls)
    }

    @Test fun rangeLayoutNeedsBothTheLibraryAndTheHeaderAt12() {
        version = 0x00010002
        status["headerAbiMinor"] = 1
        assertTrue(!NightlifeCore(native).hasLayoutRange)
        assertEquals("[1, 1]", lastArgs.take(2).toString())
        status["headerAbiMinor"] = 2
        assertTrue(NightlifeCore(native).hasLayoutRange)
        assertEquals("[1, 2]", lastArgs.take(2).toString())
    }

    @Test fun theShellAsksForContract11() {
        NightlifeCore(native)
        assertEquals("[1, 1]", lastArgs.take(2).toString())
    }

    @Test fun boundariesAreAskedOfTheCore() {
        val core = NightlifeCore(native)
        core.markSaved(1)
        assertTrue("docMarkSaved" in calls)
        core.boundary(1, para = 2, byteOffset = 3, word = true, forward = false)
        // ctx, doc, para, offset, kind = word, dir = previous
        assertEquals("[9, 1, 2, 3, 2, 0]", lastArgs.take(6).toString())
    }

    @Test fun placeholderBlocksAreRead() {
        val list = DisplayList.parse(
            """{"v":1,"page":{"w":612000,"h":792000,"margin":72000},"lines":[],
            "blocks":[{"kind":"table","para_after":0,"y":120000,"h":24000,"label":"Table (3×2)"}]}""",
        )
        assertEquals(listOf(DisplayList.Block("table", 120000, 24000, "Table (3×2)")), list.blocks)
    }

    @Test fun aReportWithoutTheLossFlagIsAssumedLossy() {
        val report = FidelityReport.parse(
            """{"format":"docx","level":"F1","unsupported":[{"construct":"w:tbl","count":1,"handling":"x","location":"y"}]}""",
        )
        assertTrue(report.contentLoss)
    }
}
