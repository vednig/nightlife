package org.nightlife.nightword.bridge

import org.json.JSONObject

/** `nl_doc_fidelity_report` JSON (docs/BRIDGE.md). */
data class FidelityReport(
    val format: String,
    val level: String,
    val unsupported: List<Item>,
    val contentLoss: Boolean,
) {
    data class Item(val construct: String, val count: Int, val handling: String, val location: String)

    companion object {
        val EMPTY = FidelityReport("docx", "", emptyList(), false)

        fun parse(json: String): FidelityReport {
            val root = JSONObject(json)
            val list = root.optJSONArray("unsupported")
            val items = (0 until (list?.length() ?: 0)).map { i ->
                val o = list!!.getJSONObject(i)
                Item(o.optString("construct"), o.optInt("count"), o.optString("handling"), o.optString("location"))
            }
            // A report without the flag is treated as lossy when it lists anything: never silently lose content.
            return FidelityReport(
                root.optString("format"),
                root.optString("level"),
                items,
                root.optBoolean("content_loss", items.isNotEmpty()),
            )
        }
    }
}
