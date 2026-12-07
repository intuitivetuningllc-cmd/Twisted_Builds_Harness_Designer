# CatalogReview1.9 — existing library selection completion

Scope: canonical Master Sections 25–26, documentation revision
`d7db5df2a1f76bb3f839d100438b106b32865082`. The 1.6 reset is finished.
No catalog pack, user-library path, schema, or starter record changes.

## What changed

- Catalog details use the same eligibility as the actual typed selectors.
  The five tape records name Manage Layers / Add Additional Protection
  Layer or Add Tape / Wrap. Both clamps name Review Clamp Size; conflicting
  151-01457 remains explicitly unknown for fit. The 1028-027-0405 backshell
  names its DTM04-4P compatible field, not universal fit.
- The shared Connector Part number dropdown includes TE Connectivity
  6437288-2, 2-6437285-6 and 2-6447232-4. Each retains 34 recorded
  positions and the documented mate 4-1437290-1. The count-only prompt
  still distinguishes schematic positions from exact molded markings.
  Catalog-to-selector collisions across connector/header types or makers
  are withheld rather than choosing one by iteration order. Native custom
  entries remain; an already explicitly assigned catalog record retains its
  stable reference when a later ambiguity hides it from the shared selector.
  No mating hardware is automatically added, Factory is unchanged, and
  the board header itself is a single connector BOM piece. Wired fixed
  board pins do not imply unnamed loose crimp terminals; explicitly entered
  terminal/plug/seal parts remain counted as before.
- On an existing Layout Label or Zip tie / strain relief, use **Catalog…**
  beside Part number. The picker shows exact maker, P/N, description, kind,
  evidence and available source links. Label stock: 5273550001 or
  0173830001; tie: 111-01914. Other imported matching records with exact
  distinct identities are eligible. Selection modifies only P/N and
  catalogRef with one undoable change; Cancel does not assign. Manually
  editing P/N or kind clears stale reference, preserving custom entry.
- Existing referenced-record embedding retains the stock and header
  records on save/reopen, including a leading-zero string SKU. Exact
  selected stock identities are kept separate in existing Parts BOM/CSV
  lines where the same P/N belongs to different catalog identities.
  Package quantity 100 is procurement metadata: one placed tie stays one
  BOM piece. Stock selection does not change label text, locations,
  dimensional/coverage settings, protective cover or notes.

## Selection scope

Target on the unchanged 151-entry starter: 143 typed selection paths,
8 intentionally catalog-only, compared to the 129 visible classifications
and 8 already-existing but unreported paths in the Master audit. This is
capability metadata, not a design certification or quantity of products
with fully verified geometry. Remaining catalog-only: SPEC 55 2160313004
conflicting insulated OD; DTM4S-BT, 259472-000, 975754-000, 090186-000 molded
boots; 346656-000 and 775210-000 shield/drain SolderSleeves; 878677-000
adhesive. DTM04-12PD physical map and other documented evidence gaps remain
open. No new boot, shield, adhesive, formboard, device or online features.

## Short user acceptance checklist

Close the earlier app normally, extract the 1.9 portable ZIP once and
launch the exe. Existing user library and project storage remain in place.
Use a small test project; no import/reset is needed.

1. **CR19-01 — Availability messages.** Search representative tape,
   151-01439/151-01457 clamps, and 1028-027-0405. Confirm each names its real
   path and 151-01457 retains the unknown/conflicting diameter fit.
2. **CR19-02 — Header selection.** In Schematic select a connector, open
   the library dropdown at Part number and choose a listed header.
   Confirm exact part/maker and 34 positions with count-only uncertainty.
   Cancel leaves existing assignment untouched; Apply/Undo/Redo should
   restore states. No automatic mating hardware or Factory flag.
3. **CR19-03 — Label stock.** On an already populated Layout Label use
   Catalog… beside Part number and change between the two marker stocks.
   Text, position, cover, manual sizing and notes remain unchanged; check
   Cancel and Undo/Redo. Manual custom part number remains available.
4. **CR19-04 — Tie and persistence.** Place a tie and select 111-01914 via
   Catalog…. One placed tie is one BOM piece; 100 is package metadata.
   Save/reopen the test project and verify exact assigned header, label
   (including 0173830001) and tie; export BOM and check quantities/identity.

1.6–1.8 user acceptance evidence retains its actual scope. This checklist
is changed-behavior acceptance, not a request to repeat unrelated checks.
