# CatalogReview1.27 · DTM housing and boot checks

Use the 1.27 application for these checks. Keep your existing profile and projects. For an existing 1.26 catalog, choose **Edit > Parts Library > Update Library > Review DTM housing and boot options**. Review the two missing parts and apply them. An unchanged stock catalog grows from 434 to 436 records. The standard plug and its gray protective boot were already present.

Open **CatalogReview127_DTM.tbh** and select **C101**. Its pin order was reversed deliberately. Check the labels as you switch.

| Test | What to do | Pass if |
|---|---|---|
| 1 | In Schematic, open Properties and inspect **Housing variant** and **Boot**. Select the gray boot, then undo. | The initial housing is DTM06-4S. The boot starts at None. DTM4S-BT appears as a separate purchase only while selected. |
| 2 | With Boot set to None, select DTM06-4S-E007. Choose **Stay** first, then repeat and choose **Switch**. | Stay preserves the standard part. Switch changes the housing number, preserves the wires, pin labels, circuits and notes, and leaves Boot at None. |
| 3 | In Layout, select C101 and choose **RBT-DTM4** under Boot. Check the BOM and export it. | The BOM shows one DTM06-4S-E007 and one ProWire USA RBT-DTM4 for C101. The standard housing and DTM4S-BT do not appear for C101. |
| 4 | Save a copy, reopen it and inspect both property panels. Select None before switching back. Undo and redo. | Both views agree and the BOM follows each change. A saved boot must be removed explicitly before a housing change. |

The E007 plug includes a shrink boot adapter. It does not include the separate rubber boot. Check the harness diameter, clearance and sealing for your installation. The boot opening dimension alone cannot establish an allowable cable range.

## Earlier connector checks

The four 1.26 checks remain separate in CATALOG_REVIEW_1_26.md. If checking the same workflows in a stock **1.27** catalog, the expected counts for `dtm`, `dtm0`, `dtm04`, `dtm06`, `dtm04-4`, `dtm04-4P` and `dtm4` are **36, 25, 12, 13, 1, 1, 4**. The fourth four-position housing is DTM06-4S-E007. Searching its full part number returns one row.

## Sources

- [TE standard DTM06-4S](https://www.te.com/en/product-DTM06-4S.html) and [TE DTM06-4S-E007](https://www.te.com/en/product-DTM06-4S-E007.html)
- [TE DTM4S-BT](https://www.te.com/en/product-DTM4S-BT.html) and [standard housing restrictions](https://www.deutschconnector.com/products/deutsch_connector_accessories/deutsch_connector_boots/deutsch_dtm_series_boots/deutsch_dtm_4-way_boots/DTM4S-BT/)
- [ProWire USA RBT-DTM4](https://www.prowireusa.com/RBT-DTM4) and [drawing DTM4-BT, revision 0](https://cdn.prowireusa.com/content/48889/RBT-DTM4-DATASHEET.pdf)
