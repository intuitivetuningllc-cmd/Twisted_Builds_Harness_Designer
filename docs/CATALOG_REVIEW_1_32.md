# CatalogReview1.32 developer preview

Customer testing is paused. The portable build uses application version 0.1.1. The project ZIP contains synthetic verification fixtures. Both archives carry build identifiers at their roots.

## Catalog and Custom name

Open **Edit > Parts Library**. In **Catalog** or any category, select a **Custom name** cell next to **Part number**. Double-click the cell or press F2. Enter saves the cell edit and Escape cancels it. **OK** saves the library changes. **Cancel** discards the dialog changes. The library Undo and Redo controls apply to name edits. Entering a blank name clears it.

Use `S54 PPS` as a test name on one connector. Search for `pps s54`, `S54, pps`, a partial name, and a name plus its exact part number. The display keeps the manufacturer's identity. Exact part-number matches rank first. The home profile and imported project copies retain the applicable name. **User label** remains the CSV field name.

An existing profile can review the supplied additions through **Update Library > Review All Missing Library Updates**. Inspect the changes before applying them. Locked and personalized records keep their technical choices and personal names. The new additions cover the reviewed Eaton identities, seven Autosport identities, and TE cut-length material references. Source and compatibility limits appear on the individual records.

## Pinout checks

In the **Connectors** library category, use the **Pinout** filter to see the five evidence levels. The `AS612-04SN` viewer shows the mating-side insert with B on the left when the broad key is up. The three documented 12-04 pin-side insert views show B on the right. Verify the exact part and viewing side. The DTM06-3S insert does not apply to DTM06-3S-E004. A labels-only entry gives IDs with no locations. Insert-only diagrams leave wire assignments off the view until the keyed housing is verified.

Open the pinout thumbnail or the Properties preview to inspect the diagram and linked documents. The diagram is available offline. Source links launch the system browser after the user clicks them. In `CatalogReview132_Custom_Name.tbh`, search for `pps s54` and inspect C101. The fixture preserves an exact connector identity with its embedded personal name.

## Boot checks

The **Bootable** column reports documented housing relationships. **Boot options** lists the evidence for each boot and any required adapter. The connector Properties and preview report installed fit separately. An exact housing relationship can still have unknown installed fit when the drawing or outlet limits are incomplete. For molded boots, the nominal tail opening is a drawing reference. It is insufficient for a cable fit claim without approved retention and substrate limits.

Use the provided DTP and Layout housing-switch projects for regression checks. Compare the standard `DTP4S-BT` with `DTP4S-BT-EN`. Keep `DTM4S-BT` for the documented standard housing and `RBT-DTM4` for the documented E007 interface. Confirm the selected boot and adapter in the Parts BOM.

The master requirements and private reconciliation record contain unresolved supplier identities, drawing gaps and missing installation limits. Keep the customer testing hold in effect until those requirements are satisfied.
