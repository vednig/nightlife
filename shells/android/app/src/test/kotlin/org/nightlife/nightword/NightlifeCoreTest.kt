package org.nightlife.nightword

import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import org.nightlife.nightword.bridge.FidelityReport
import org.nightlife.nightword.bridge.NightlifeCore
import org.nightlife.nightword.bridge.NightlifeError
import org.nightlife.nightword.bridge.NlNative
import java.lang.reflect.Proxy

/** Status and trap mapping, against a scripted stand-in for the JNI layer. No native code runs. */
class NightlifeCoreTest {
    private val calls = ArrayList<String>()
    private var status = HashMap<String, Int>()
    private var trapOn: String? = null
    private var trap = 0
    private val message = "offset is inside a UTF-8 character"

    private val native = Proxy.newProxyInstance(
        NlNative::class.java.classLoader, arrayOf(NlNative::class.java),
    ) { _, method, args ->
        val name = method.name
        when (name) {
            "lastTrapCode" -> trap
            "lastTrapMessage" -> "index out of bounds".toByteArray()
            "abiVersion" -> { trap = 0; 0x00010000 }
            else -> {
                calls += name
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
        assertTrue(error.message!!.contains("index out of bounds"))
    }

    @Test fun statusCodesCarryTheCoreMessage() {
        val core = NightlifeCore(native)
        status["docUndo"] = 6
        status["docClose"] = 1
        val txn = assertThrows(NightlifeError.TxnState::class.java) { core.undo(1) }
        assertEquals(message, txn.message)
        assertThrows(NightlifeError.InvalidHandle::class.java) { core.closeDocument(1) }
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

    @Test fun aReportWithoutTheLossFlagIsAssumedLossy() {
        val report = FidelityReport.parse(
            """{"format":"docx","level":"F1","unsupported":[{"construct":"w:tbl","count":1,"handling":"x","location":"y"}]}""",
        )
        assertTrue(report.contentLoss)
    }
}
