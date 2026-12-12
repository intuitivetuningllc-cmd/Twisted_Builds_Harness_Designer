# CatalogReview1.23 EMU PRO 8 customer tests

Extract both ZIPs. Open `bin/twisted-harness-designer.exe` in the Windows x64 ZIP. The title bar should show **CatalogReview1.23**. Open the named synthetic project from the extracted test-project folder. Use **File > Save As…** to keep a separate working copy of each fixture you change.

| Test number | What to do | Pass if |
| --- | --- | --- |
| 1 | **File > Open…** > `Pro8_Blank_Test.tbh` > **Schematic**. Click **Add Connector** in the toolbar. In **Properties > Part number**, type `pro8`. Click **ECUMaster EMU PRO 8 — Complete ECU (A+B+C)**. Check the three entries in the review and click **Cancel**. | The review shows revision 1.0 and all three roles. Searching and canceling leave the original blank connector in place. |
| 2 | With the blank connector still selected, type `pro8` again in **Properties > Part number**. Select the same complete ECU result and click **Add package to Schematic**. Use **View > Zoom to Fit** if you need an overview. | The blank connector becomes A. There are exactly three connectors with readable spacing and no wires. A is `4-1437290-1` with 34 pins, B is `1473416-1` with 26, and C is `4-1437290-0` with 34. |
| 3 | Click **Edit > Undo**, then **Edit > Redo**. | Undo restores the single blank connector. Redo restores the three populated connectors. |
| 4 | **File > Open…** > `Pro8_Grouped_Test.tbh` > **Schematic**. Click connector A. In **Properties > Pins**, check A2 and A21. Click connector C and check C10. Return to A, double-click A21 in **Circuit / User Label**, enter `Crank Signal`, then press Enter. Use **File > Save As…** and **File > Open…** to reopen the copy. | A2 retains `Injector 1` and the fixture's `Cylinder 1 Injector` circuit. A21 retains `Digital 1 (crank)` and saves `Crank Signal` separately. C10 shows `Analog 1 (MAP)`. **Wired to** stays empty. |
| 5 | **File > Open…** > `Pro8_Existing_Wiring_Test.tbh` > **Schematic**. Click **Sensor** and use **Properties > Part number** > `pro8` > **ECUMaster EMU PRO 8 — Complete ECU (A+B+C)** > **Add package to Schematic**. Save a copy and reopen it. | The Sensor and J51 connectors, the existing wire, and `Customer sensor circuit` remain. One separate A/B/C set is added. |
| 6 | **File > Open…** > `Pro8_Blank_Test.tbh` > **Schematic** > **Add Connector**. Type `4-1437290-1` in **Properties > Part number**. Select the exact TE housing result and click **Use schematic positions**. | One ordinary 34-position `4-1437290-1` connector appears with blank circuits and no Base Function column. |
| 7 | **File > Open…** > `Pro8_Dual_ECU_Test.tbh`. View **Schematic**, then **BOM > Parts**. Return to **Schematic** and reopen the same file. | Two independent A/B/C sets remain, for six connectors total. The BOM lists two each of `4-1437290-1`, `1473416-1`, and `4-1437290-0`. No extra ECU housing quantity appears when reopening. |

The synthetic projects use logical schematic positions. Manufacturer Base Functions come from the [ECUMaster EMU PRO 8 Pinout v1.0](https://ecumaster.com/files/EMU_PRO/EMU_PRO_8_Pinout_v1.0.pdf).

### Windows screenshots in the test-project ZIP

- [Typing pro8](01-search-pro8.png) and [the complete ECU result](02-complete-ecu-result.png)
- [A/B/C and their housing part numbers in the package review](02-package-review.png)
- [All three placed connectors](03-three-connectors.png)
- [Base Functions in the pin table](04-base-functions.png)
- [A2 with its edited Circuit / User Label](05-circuit-edited.png)
- [The reopened project with the saved A2 function and circuit](06-reopened.png)
