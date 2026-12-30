package org.nightlife.nightword

import java.io.ByteArrayOutputStream
import java.util.zip.ZipEntry
import java.util.zip.ZipInputStream
import java.util.zip.ZipOutputStream

/** Minimal synthetic DOCX files for the on-device tests. */
object Fixtures {
    // Files of the core's test corpus (tests/corpus of 38d9d61), byte for byte.
    private fun corpus(name: String): ByteArray =
        Fixtures::class.java.getResourceAsStream("/$name")!!.use { it.readBytes() }

    /** The real core refuses one edit of it at commit. */
    fun refusedCommit(): ByteArray = corpus("refused-commit.docx")

    /** Content controls bound to data, locked, showing a prompt, and only locked against removal. */
    fun contentControls(): ByteArray = corpus("22-content-controls.docx")

    /** A paragraph with more tracked changes at its end than the format has, between two plain ones. */
    fun crowdedEnd(): ByteArray = corpus("26-crowded-end.docx")

    fun docx(body: String, signed: Boolean = false): ByteArray {
        val out = ByteArrayOutputStream()
        ZipOutputStream(out).use { zip ->
            fun part(name: String, xml: String) {
                zip.putNextEntry(ZipEntry(name))
                zip.write("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>$xml".toByteArray())
                zip.closeEntry()
            }
            part(
                "[Content_Types].xml",
                "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">" +
                    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>" +
                    "<Override PartName=\"/word/document.xml\" ContentType=\"application/" +
                    "vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/></Types>",
            )
            part(
                "_rels/.rels",
                "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" +
                    "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/" +
                    "relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>",
            )
            part(
                "word/document.xml",
                "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">" +
                    "<w:body>$body</w:body></w:document>",
            )
            // A signature no edit can keep valid: the core reports the loss only once the text changes.
            if (signed) part("_xmlsignatures/sig1.xml", "<Signature/>")
        }
        return out.toByteArray()
    }

    fun paragraph(text: String) = "<w:p><w:r><w:t xml:space=\"preserve\">$text</w:t></w:r></w:p>"

    fun documentXml(docx: ByteArray): String {
        ZipInputStream(docx.inputStream()).use { zip ->
            while (true) {
                val entry = zip.nextEntry ?: error("word/document.xml is missing")
                if (entry.name == "word/document.xml") return zip.readBytes().decodeToString()
            }
        }
    }
}
