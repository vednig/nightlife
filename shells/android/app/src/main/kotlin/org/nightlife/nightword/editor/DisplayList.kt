package org.nightlife.nightword.editor

import org.json.JSONObject

/** Display list (docs/BRIDGE.md, v1.1). All coordinates are integer milli-points. */
data class DisplayList(
    val pageWidth: Int,
    val pageHeight: Int,
    val margin: Int,
    val lines: List<Line>,
    /** Pages are stacked without gaps: page `n` starts at `n * pageHeight`. */
    val pages: Int = 1,
    /** Content the core does not lay out yet (v1.1), drawn as labelled boxes. */
    val blocks: List<Block> = emptyList(),
    /** [margin] is the left one. */
    val marginRight: Int = margin,
    /** Height of the whole document; 0 if the core does not say (full layouts before 1.2). */
    val totalHeight: Int = 0,
    val marginTop: Int = margin,
    val marginBottom: Int = margin,
) {
    data class Block(val kind: String, val y: Int, val height: Int, val label: String)

    class Run(
        val x: Int,
        val width: Int,
        val text: String,
        val byteStart: Int,
        val size: Int,
        /** Contract bits: 1 bold, 2 italic, 4 underline. */
        val format: Int,
        /** One advance per code point. */
        val advances: IntArray,
    ) {
        val byteEnd: Int = byteStart + utf8Length(text)
    }

    class Line(
        val para: Int,
        val y: Int,
        val baseline: Int,
        val height: Int,
        val runs: List<Run>,
        val start: Int,
        val end: Int,
    )

    companion object {
        val EMPTY = DisplayList(612_000, 792_000, 72_000, emptyList())

        fun parse(json: String): DisplayList {
            val root = JSONObject(json)
            require(root.getInt("v") == 1) { "Unknown display list version" }
            val page = root.getJSONObject("page")
            val array = root.getJSONArray("lines")
            val lines = ArrayList<Line>(array.length())
            for (i in 0 until array.length()) {
                val line = array.getJSONObject(i)
                val runArray = line.getJSONArray("runs")
                val runs = List(runArray.length()) { r ->
                    val run = runArray.getJSONObject(r)
                    val text = run.getString("text")
                    val width = run.getInt("w")
                    val advances = run.optJSONArray("advances")
                    val count = text.codePointCount(0, text.length)
                    Run(
                        x = run.getInt("x"),
                        width = width,
                        text = text,
                        byteStart = run.getInt("byte_start"),
                        size = run.getInt("size"),
                        format = (if (run.optInt("b") != 0) 1 else 0) or
                            (if (run.optInt("i") != 0) 2 else 0) or
                            (if (run.optInt("u") != 0) 4 else 0),
                        // The contract promises advances; splitting the width evenly is only a safety net.
                        advances = IntArray(count) { k ->
                            if (advances != null && k < advances.length()) advances.getInt(k) else width / count
                        },
                    )
                }
                val para = line.getInt("para")
                val previous = lines.lastOrNull()?.takeIf { it.para == para }
                val start = runs.firstOrNull()?.byteStart ?: previous?.end ?: 0
                val end = runs.lastOrNull()?.byteEnd ?: start
                lines += Line(para, line.getInt("y"), line.getInt("baseline"), line.getInt("h"), runs, start, end)
            }
            // v1.1: one flat array, with y on the same stacked canvas as the lines.
            val blockArray = root.optJSONArray("blocks")
            val blocks = List(blockArray?.length() ?: 0) { i ->
                val block = blockArray!!.getJSONObject(i)
                Block(block.optString("kind"), block.getInt("y"), block.getInt("h"), block.optString("label"))
            }
            val margins = page.optJSONObject("margins")
            val left = page.getInt("margin")
            return DisplayList(
                page.getInt("w"), page.getInt("h"), page.getInt("margin"), lines, root.optInt("pages", 1).coerceAtLeast(1),
                blocks, margins?.optInt("right", left) ?: left, root.optInt("total_h", 0),
                margins?.optInt("top", left) ?: left, margins?.optInt("bottom", left) ?: left,
            )
        }
    }
}
