# CatalogReview1.33 developer preview

This Windows x64 preview uses application version 0.1.1. Customer testing remains paused while connector pinout and installed boot-fit evidence is outstanding. Use the accompanying synthetic projects to verify the preview.

## Catalog and wires

Open **Edit > Parts Library**. The bundled catalog has 1,001 engineering records across the existing 13 categories. **Wires & Cables** has 156 records. Turn on **Supplier references** to search the separate offline listing index. Select **Supplier references only** to inspect the source listings. Unresolved listings show the evidence needed and are unavailable in engineering selectors. Linked listings search under the existing catalog article. Supplier 1259 leads to TE 216375-002 by wire designation.

Existing profiles can select **Update Library > Review All Missing Library Updates**. A 1.32 stock library receives 156 additions and one proposed wire correction. Review the factory changes before applying them. The review preserves personalized names and locked technical records. The bundled supplier index is available when opening the new app.

Use **Properties > Wire type** to select a reviewed wire. HELUKABEL 28487 sets the wire gauge to 0.35 mm² and uses the published maximum insulated diameter of 1.30 mm for sizing. The selector also includes documented Southwire battery wire and the shielded TE 001839-000 single conductor. For bought two-conductor cables, TE CB3729-000 is the shielded CAN pair with a 3.63 mm nominal finished jacket and TE 325411-000 is the 3.43 mm M27500 pair. The cable selector requires a documented finished diameter and the requested conductor count. The two listed Type K unjacketed pairs have a nonround envelope that requires a separate fit check.

## BMW fixture

Open `CatalogReview133_Library.tbh`. Search `E30` in **Catalog** and **Connectors**. BMW 61131378419 has the supplied yellow outer low-beam Custom name and 61131378417 has the supplied white inner high-beam Custom name. The names appear beside Part number. The full string is available in the cell tooltip. Double-click or press F2 to edit and Enter to finish. Use **OK** to save. Search `yellow E30`, `E30, low` and `white high` to check the aliases.

The fixture demonstrates explicitly chosen sealed repair leads and logical schematic positions. Both repair-lead ranges include 1.0 mm². Physical BMW numbering, polarity, aftermarket housing retention and external boot fit require separate evidence.

## Eaton pinout and boot checks

Search `8STA61620PN` in **Connectors** and enlarge the primary pinout. Key N is at the top of the front mating face. A, B, C and D are the four #12 contacts clockwise from the top. Positions 1 through 16 are #22D. The circles display the published 2.40 mm and 0.76 mm maximum contact diameters proportionally. Hover over a contact for its size and individual current limit. Use the source control to review [Eaton TF700-11](https://www.eaton.com/content/dam/eaton/products/wiring-devices-and-connectivity/connectors-cable-assemblies/8sta-series-lightweight-miniature-connector/eaton-motorsport-souriau-connectors-catalog-tf700-11-en-us.pdf#page=9).

The Eaton contact options and shell-16 boot styles require exact ordering and fit evidence before automatic approval. The existing **Bootable** column, boot options and installed fit panel remain available. The DTP and DT/DTM fixtures exercise housing relationships, protection and BOM behavior. The master requirements and coverage reports enumerate open drawing and dimensional checks.
