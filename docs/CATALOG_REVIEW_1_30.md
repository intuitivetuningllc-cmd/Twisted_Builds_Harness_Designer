# CatalogReview1.31 | Pinout correction

**Customer testing is paused.** This package includes development fixtures. Keep your existing projects and Parts Library intact. The checks below are archived from 1.30.

The 1.31 pinout filter covers 116 verified faces, 134 insert diagrams, 125 single-pole references, one set of labels and 18 unverified parts. Insert diagrams preserve viewing direction without assigning wires. A previously saved connector keeps its labels unless you explicitly reselect the housing and choose **Use drawing labels**. The 1.31 coverage table and open cases are in the repository under `docs/CATALOG_REVIEW_1_31.md`.

---

# CatalogReview1.30

Extract both ZIPs to separate folders. Start `bin/twisted-harness-designer.exe`
from the Windows folder. The title bar should show **CatalogReview1.30** and the
application version should be **0.1.1**. Both folders have the same
`BUILD-COMMIT.txt`. Keep the current Parts Library and use copies of any
projects you edit.

Use **Edit > Parts Library > Update Library > Review All Missing Library
Updates** on an existing profile. The table lists Missing and Changed
records separately. **Select All Safe Updates** also selects unchanged
factory predecessors whose replacement is verified. Inspect the selected rows
before **Apply**, then click **OK** in Parts Library to save. Fresh profiles
open with the bundled packs available immediately. The library file is written
on an explicit save.

## Customer tests

| Test | What to do | Pass if |
| --- | --- | --- |
| 1 | In **Edit > Parts Library > Catalog**, search `DTM06-4S` and click the exact standard row. Click the pinout. Close the enlarged view and click **TE Connectivity DTM04-4P** on the **Mates with** line. Click **Back**. | Only one enlarged wire-entry pinout appears at a time. The plug has **4 / 1** above **3 / 2**. The receptacle has **1 / 4** above **2 / 3**. **Back** returns to the same search and row. The plug lists **DTM4S-BT** under **Boot options**. |
| 2 | Select `DTM06-4S`, then click **Product page · ProWire USA** under **Product images**. Return to Parts Library. Search `151-01493` and select the clamp. | The system browser opens the exact **DTM06-4S** listing only after the click. The clamp shows text references with no connector picture. No photo files are needed. |
| 3 | In Parts Library click **Connectors**. Filter **Bootability** to **Yes** and search `DTP06-4S`. Clear the filter. Search `8STA60103PN`, then `8STA21626PA499`. Switch to **Heat Shrink**. | The standard DTP plug lists **DTP4S-BT** and **DTP4S-BT-EN**. The Eaton plug reports **Unverified** and states that its adapter is documented. The Eaton header reports **No**. The Positions / key and Bootable columns disappear on Heat Shrink and its rows remain searchable. |
| 4 | Open `CatalogReview130_Connector_References.tbh`. In **Schematic**, select **C101**, then open **Physical Face / Compatible Parts** in Properties. Click the exact **DTM06-4S** mate and return. | The physical view and the exact mate use a single pinout each. The preview leaves C101 assigned to **DTM04-4P**. |
| 5 | Open `CatalogReview130_DTP_Boot.tbh`. In **Schematic**, select **C101**, then choose **DTP4S-BT-EN** from **Properties > Boot**. Open **BOM > Parts**. Use **File > Save As…** to save a copy and reopen it. | The copy retains the circuit and **DTP06-4S** housing. The Parts BOM lists one **DTP06-4S** and one **DTP4S-BT-EN** for C101. |

Prior accepted 1.29 checks stay accepted. The old photo-import check is
superseded by Tests 1 and 2. Developer checks for PRO 8, Layout housing switches,
saved projects and parts quantities are separate.
