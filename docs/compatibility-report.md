# Compatibility report

Owner: `docs-provenance`. Date: 2026-12-29. Targets from SPEC §4.

Levels: **F0** none · **F1** safe degrade · **F2** faithful import · **F3** round-trip stable · **F4** lossless.

**No level above F0 has been verified for any format.** A current level is raised only with corpus evidence from a
critic round.

| Format | Extensions | App | Target | Current | Notes |
|---|---|---|---|---|---|
| OOXML document | .docx | NightWord | F4 | G1 in progress | G1 covers paragraphs, runs, bold, italic, underline; the rest preserved or reported. Not F4 |
| OOXML workbook | .xlsx | NightGrid | F4 | F0 | |
| OOXML presentation | .pptx | NightDeck | F4 | F0 | |
| Flat OPC | .xml | all | F4 | F0 | |
| OOXML Strict | .docx .xlsx .pptx | all | F4 | F0 | |
| OpenDocument | .odt .ods .odp | all | F3 | F0 | |
| Legacy binary | .doc .xls .ppt | all | F2 read, F3 write | F0 | |
| Rich Text | .rtf | NightWord | F3 | F0 | |
| Plain text | .txt | NightWord | F3 | F0 | |
| Delimited text | .csv .tsv | NightGrid | F3 | F0 | |
| Web | .html .mht | NightWord, NightGrid | F3 | F0 | |
| WordPerfect / Works | .wpd .wps | NightWord | F2 read | F0 | |
| Early spreadsheets and templates | .wk1 .wk3 .123 .xlt | NightGrid | F1–F2 | F0 | |
| Legacy shows and templates | .pps .pot .shw | NightDeck | F2 | F0 | |
| Metafiles and vector | .wmf .emf .svg, VML | all | F3 | F0 | |
| Raster images | .png .jpg and others | all | F3 | F0 | |
| DrawingML charts | embedded | all | F3 | F0 | |
| SmartArt | embedded | all | F3 | F0 | |
| PDF export | .pdf | all | F4 | F0 | |
| PDF import | .pdf | NightWord | F2 | F0 | |
| VBA / macro containers | .docm .xlsm .pptm | all | preserve or reject with a dialog; never execute | F0 | Not a fidelity level |

SPEC §4 does not assign apps to formats or list every raster type; those two columns are this report's reading of it.
