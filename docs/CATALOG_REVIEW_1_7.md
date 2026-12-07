# CatalogReview1.7 — scoped presentation and evidence follow-up

Scope: canonical Master Requirements revision ee485bfc03745babb1756bcce3a05d1b5e0ee824,
Section 14.4, requirements 091–094. All seven 1.6 user acceptance checks were
reported passed; preserve those behaviors and the active writable catalog.
No new device preset, network, routing, manufacturing or speculative
compatibility features.

## Workspace and library

- The initial drawing extent is 26 × 26 square cells (A–Z / 0–25): 6500 ×
  6500 mm metric or 3962.4 × 3962.4 drawing units imperial, at the **same**
  250 mm / 152.4 mm pitch. It is presentation geometry, not a physical harness
  length. Origins, existing addresses, wire endpoints, branch lengths and
  BOM values are retained. Bounds still grow beyond A–Z / 0–25 and into
  negative coordinates; a valid larger legacy frame contributes its extent
  as a minimum bound, without restoring non-square cells. Screen and PDF share the calculation.
- Positions / key is shown only in Catalog / All categories and Connectors.
  The persistent header state/widths are retained when switching filters,
  and hidden state is recalculated from the actual category.
- The accepted library has the same 151 exact identities and 13 category
  counts. No new catalog identity and no seed reset. The user library remains
  `library-catalog-review-1.6.json`. Close other preview instances before
  opening 1.7, so an older application cannot save stale data.

## Item artwork and provenance

The preview is intentionally **offline** and project-authored. A normalized
exact-part identification illustration is rendered from the existing verified
DTM04-4P wire-entry face (drawing source identified in its record); it is not
a dimensioned drawing or a manufacturer photo. The other 150 starter records
use explicitly labeled original representative component-type artwork
(including a section of sleeving/shrink tube, connector exterior, ring,
splice sleeve, tape, ties, clamp and other components). Representative
housing art has no invented cavities, arrangement or key. No manufacturer
photo or drawing scan is copied into the application without redistribution
permission. Original artwork is bundled as app rendering code with the
manufacturer documentation link distinct from artwork provenance. The
illustrations are recognition aids, not evidence of fit, size or compatibility.
Unrecognized/unspecific hardware records have an explicit illustration
unavailable state; there is no substituted unrelated product. Exact images:
1/151, representative illustrations: 150/151, unavailable: 0/151 for this
starter. Imported/custom records may be unavailable. Technical links and all
stored numerical/provenance data remain accessible.

## DTM04-12PD source follow-up

[TE's exact product page](https://www.te.com/en/product-DTM04-12PD.html)
documents twelve pin positions, two rows, no blank cavity positions, Key D,
size 20 contacts, brown housing, 3.81 mm centerline and 7.11 mm row spacing.
The page links the customer drawings DTM04-12PX and DTM04-12PX-XXXX (listed
revision A1 in the latter filename). The former exact drawing download
returned HTTP 403 and neither exact drawing could be rendered through the
research access. Drawings for -L012 and -E003 are different variants; their
markings and geometry are not substituted. The exact cavity-label list,
view direction and physical geometry are **still unavailable**. The app
explains this in plain language, offers Use schematic positions / Cancel,
and identifies pending selection until it is committed. Accepting uses
12 logical positions while retaining existing labels, connections and
uncertainty; Cancel retains the original connector.

The exact product page and unavailable drawing references have been added
to the one existing record, with a source-review revision in details. The
one-time evidence enrichment is restricted to an exact match of the
untouched bundled 1.6 record. The writable library is not rebuilt and
custom, locked and deliberately deleted records remain unchanged. Prior and
new CSV can differ on that one evidence record, so explicit import review
continues to protect existing values. Reimporting an unchanged 1.7 export
remains duplicate-only.

## Short 1.7 manual checklist

1. Extract the portable ZIP once, run `bin\twisted-harness-designer.exe`,
   verify title/About CatalogReview1.7; close earlier preview instances
   before starting. No reimport or new data folder is needed.
2. In Schematic and Layout, zoom to fit. Confirm square A–Z / 0–25 minimum
   extent, 6 in or 25 cm size key, and readable headers (zoom in if the
   window is very small). Move/add an object beyond Z/25 and left/top:
   growth and stable addresses. Open an existing project and export a PDF;
   compare locations, pitch, branch lengths, wire connections and BOM.
3. In Library, check Catalog and Connectors show Positions / key; switch
   to every other category and confirm it is hidden. Resize a column,
   reopen and verify the same width.
4. Select DTM04-4P, DTM04-12PD, DR-25, tape, ring terminal and solder sleeve.
   Preview, provenance label and links should appear before specifications;
   exact image vs representative artwork is explicit. No invented pin map.
5. Select DTM04-12PD on a blank/small schematic connector. Pending state
   should say unchanged; Cancel retains previous part and pins. Accept
   Use schematic positions: correct manufacturer, exact part, 12 positions,
   Key D and unavailable physical map, no missing-record claim. Undo should
   restore previous state and keep unaffected connections.
6. Repeat 1.6 accepted search/tesa/RT375/PRO8 and same-CSV import tests.
   Check counts 0 added, 0 changed, 151 skipped, 0 rejected on a clean
   unchanged starter. Existing custom parts and projects persist; Restore
   Defaults remains explicit. No generic/demo rows are resurrected.

Keep all pending device/group, formboard, update and other feature requests
in the canonical Master Requirements; manual acceptance is distinct from CI.
