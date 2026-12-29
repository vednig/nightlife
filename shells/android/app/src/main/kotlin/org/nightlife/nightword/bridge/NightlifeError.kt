package org.nightlife.nightword.bridge

/** A failed bridge call. [message] is the text from `nl_ctx_last_error` when the core supplied one. */
sealed class NightlifeError(message: String) : RuntimeException(message) {
    class InvalidHandle(message: String) : NightlifeError(message)
    class InvalidArgument(message: String) : NightlifeError(message)
    class BadUtf8(message: String) : NightlifeError(message)
    class Format(message: String) : NightlifeError(message)
    class Unsupported(message: String) : NightlifeError(message)
    class TxnState(message: String) : NightlifeError(message)
    class Range(message: String) : NightlifeError(message)
    class Version(message: String) : NightlifeError(message)
    class WrongThread(message: String) : NightlifeError(message)
    class Trap(val trapCode: Int, message: String) : NightlifeError(message)
    class Internal(message: String) : NightlifeError(message)

    companion object {
        fun of(status: Int, message: String): NightlifeError = when (status) {
            1 -> InvalidHandle(message)
            2 -> InvalidArgument(message)
            3 -> BadUtf8(message)
            4 -> Format(message)
            5 -> Unsupported(message)
            6 -> TxnState(message)
            7 -> Range(message)
            8 -> Version(message)
            9 -> WrongThread(message)
            else -> Internal(message)
        }
    }
}
