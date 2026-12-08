# EMU PRO 8 A/B/C — termination accessory evidence and cumulative candidate

**Reviewed:** 2026-12-08 (America/New_York). Scope: Master §39.15; preserve the
previous B/C mate update at `307396384f0d80124d604a4bad837fc9cf6c33d9`.
This is an offline catalog candidate, not a qualified harness design, an
application release, or a completed import/selection acceptance test.

## Evidence register

| Ref | Primary evidence and exact locator | Findings and limits |
|---|---|---|
| T | [TE ICT SUPERSEAL 1.0, 1-1773985-2, revision 12-2025](https://www.te.com/content/dam/te-com/documents/industrial-and-commercial-transportation/global/ict-superseal-cat-a4-1-1773985-2-en.pdf#page=11), p11 contact table, p12 sealing-plug table | Three gold receptacle identities, strip form and catalog size/OD summaries; 1 mm-system white plug for empty cavities. Catalog ranges alone do not establish crimp or housing fit. |
| I | [TE/Tyco 411-78017 rev O, 10 Oct 2001](https://www.corsa-technic.com/item_docs/411-78017_O.pdf#page=1) (original manufacturer document mirrored; [TE document location](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=English&DocNm=411-78017&DocType=Specification+Or+Standard&PartCntxt=3-1447221-3)), p1 §1, pp2–3, p5 §6 | Explicitly names **all three exact housings**, all three exact contacts and 4-1437284-3. Instructions include checking installed hole plugs and avoiding housing disassembly. This supports hardware eligibility; it is not a cavity-specific wire qualification. |
| P | [TE 108-78140 rev A9, 11 Oct 2021](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=English&DocNm=108-78140&DocType=Specification+Or+Standard&PartCntxt=3-1447221-5), p1 §2, p2 §3.3 D, p21 product types | All three housings, -3/-4 contacts and exact plug are listed. General rated wire conditions are 0.5–1.25 mm², OD 1.6–2.2 mm; the drawing takes precedence over conflicting product-spec requirements. **-5 is absent from the product-types table and 0.3 mm² is outside these general conditions**, despite the product page linking this specification. Retain the I hardware evidence but do not claim the assembled 0.3-mm² seal is qualified. |
| C1 | [TE 114-78011 rev A1, 25 Mar 2025](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=English&DocNm=114-78011&DocType=Specification+Or+Standard&PartCntxt=4-1437284-3), p1 §2-1, p2 §2-2 | Exact -3/-4 contact application/crimp rows by conductor size and insulation type. Do not apply the nearby 1-2461132-2 thin-wall 0.5-mm² row to -4. |
| C2 | [TE 114-78014 rev A2, 6 Aug 2020](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=Japanese&DocNm=114-78014&DocType=Specification+Or+Standard&PartCntxt=3-1447221-5), English pp4–5 §2-1 Table 1 | Exact -5 small barrel with 0.3 mm² AVSS 0.3, OD 1.4–1.7 mm. No 0.35-mm² qualification. |
| D34 | [TE assembly drawing 2-1437285-3 rev P](https://datasheet.octopart.com/2-1437285-3-TE-Connectivity-datasheet-37988398.pdf#page=4), sheet 3 of 4 (PDF p4), section A-A and notes 2–4 | Exact A/C variants named in drawing. Bushing, sealing ring, locks and applicable wire/position limits. Original TE drawing, visually reviewed, not distributor-derived compatibility. |
| D26 | [TE drawing 1473416 rev P](https://www.te.com/en/product-1473416-1.html), sheet 1 of 1, dated 28 Mar 2011, note 1 and exact -1 sketch | Visually checked original drawing in earlier B/C batch. It refers to D34 for other features; the 34-position restriction list is not a verified 26-position list. |
| DC | [Original TE receptacle drawings, mirrored](https://www.corsa-technic.com/item_dwg/3-1447221-3_etc.pdf), PDF pp1–2 (3-1447221-3 rev B2 sheets 1–2, exact -3/-4 rows); p3 (3-1447221-5 rev A sheet 1) | Visually inspected exact barrel variants, copper-alloy contact/stainless steel ferrule, nickel underplate, gold interface/tin crimp finish and reel quantity. B2 is older than the current B4 (-3) and P (-4) drawing links; retain historical values with this caveat. Current -5 rev A is corroborated. |
| F | Exact TE features: [3-1447221-3](https://www.te.com/en/product-3-1447221-3.html), [3-1447221-4](https://www.te.com/en/product-3-1447221-4.html), [3-1447221-5](https://www.te.com/en/product-3-1447221-5.html), [4-1437284-3](https://www.te.com/en/product-4-1437284-3.html); sections Features, Documents | Exact product identity, operating range, product summary, family-seal classification of contacts and packaging. Product-page values are not a substitute for application rows or drawings. |
| E | [ECUMaster EMU PRO 8 Pinout v1.0](https://ecumaster.com/files/EMU_PRO/EMU_PRO_8_Pinout_v1.0.pdf), p1 connector/terminal part list | Exact device A/B/C housings and three terminal part numbers. This is device-level corroboration, not TE physical cavity markings or waterproof qualification. Other device-listed hardware outside this batch is not added. |

## Exact hardware relationship / qualification matrix

| Candidate | A: 4-1437290-1 (34) | B: 1473416-1 (26) | C: 4-1437290-0 (34) | Status |
|---|---|---|---|---|
| 3-1447221-3 | I + P | I + P | I + P | Exact hardware documented; conditional crimp and housing-position restrictions apply. |
| 3-1447221-4 | I + P | I + P | I + P | Exact hardware documented; conditional wire/OD fit applies. |
| 3-1447221-5 | I + E; P gap | I + E; P gap | I + E; P gap | Exact hardware listed by the assembly instruction/device maker; **sealed assembly qualification Unknown**, not an approved 0.35-mm² contact. C2 qualifies only the specified crimp row. |
| 4-1437284-3 | I + P | I + P | I + P | Exact cavity plug documented; one installed plug closes one unused cavity. |

All four exact hardware identities are included with reciprocal housing lists;
the -5 description and structured qualification spell out its unresolved sealed
fit. Evidence-backed hardware eligibility is not an automatic fit recommendation.
No per-wire seal record, loose seal P/N, current rating, physical map or inferred
material substitution is added.

## Contact crimp evidence, preserving the conditional rows

The following rows are taken from C1/C2. Diameter is insulation OD in mm, not
conductor diameter. Each row stands alone; other wire constructions or sizes are
not qualified by interpolation. Boundaries are inclusive unless noted.

| Exact terminal / barrel | Conductor (mm²) | Wire type in specification | Insulation OD (mm) | Source |
|---|---:|---|---:|---|
| 3-1447221-3, normal | 0.75 | AVSSX / AESSX | 1.6–1.9 | C1 p2 |
| same | 0.85 | AVSS / CAVS | 1.6–1.9 | C1 p2 |
| same | 1.0 | ISO 19642-3 Thin Wall | 1.9–2.1 | C1 p2 |
| same | 1.25 | AVSS / CAVS | >1.9, ≤2.2 | C1 p2 |
| 3-1447221-4, small | 0.5 | AVSS / CAVS | 1.6–1.9 | C1 p2 |
| 3-1447221-5, new small | 0.3 | AVSS 0.3 | 1.4–1.7 | C2 English p5 Table 1 |

| Record | Catalog T | Exact product F | Drawing DC | Treatment |
|---|---|---|---|---|
| -3 | 0.75–0.85: OD 1.6–2.4; 1.25: OD 1.9–2.2 | 18–16 AWG, 0.75–1.25; OD 1.6–2.2 summary | Older B2: 0.75–1.25, OD 1.8–2.4 | Store exact C1 crimp rows, including 1.0 and exclusive 1.9 boundary; preserve the conflicting older/summary values separately. Current B4 drawing and installed fit must be confirmed where evidence differs. |
| -4 | 0.5: OD 1.6–2.2 | 20 AWG, 0.5, OD 1.6–1.9 | Older B2: 0.5, OD 1.6–2.2 | C1 and F support the narrower 1.6–1.9 crimp row; no approval of >1.9 from older/summary evidence; current P drawing pending. |
| -5 | 0.3: OD 1.4–1.7 | 22 AWG, 0.3–0.35; OD not published on exact page | Rev A: 0.3, OD 1.4–1.7 | C2, T and DC support 0.3 only. Record product-page 0.35 as unverified; do not infer equivalence from AWG rounding. P omits -5 and its rated wire conditions exclude 0.3, so sealed system qualification remains Unknown. |

The exact crimp and catalog summaries are separate structured evidence in
`details.contactApplicationBands`, `catalogSummary`, `productPageSummary`,
`drawingSummary` with source indexes. For all contacts, no flat `wireFrom`,
`wireTo`, `insulationMinMm` or `insulationMaxMm` is set. Code review of
`Library.cpp` and `PartFit.cpp` showed the present model projects and checks
these ranges independently (with tolerance), so a single envelope would permit
combinations not documented. The current application will have Unknown fit:
conditional-band/position-aware recommendations are deferred, not implemented.

**Materials and procurement:** All three contacts are stamped/formed 1-mm
gold receptacles with an open F-crimp, copper-alloy contact, stainless steel
ferrule (DC), gold over nickel on the contact interface and tin over nickel
on the crimp (T/DC); reel strip form, 7,000 per manufacturer package (F/DC).
F gives −40 to +125 °C operating limits; do not interpret this as independently
qualified assembled/wire performance. The exact cavity plug is polyacetal
(POM), no lubricant, −40 to +125 °C, bag of 50,000; F says natural, T says
white. Its description references 2.4-mm cavity diameter, not a verified
plug diameter. Exact plug dimensions Unknown; P2 drawing is listed, not
verified. Store package quantities separately from per-piece installed BOMs.
No purchase order, BOM change, or new application execution was performed.

## Housing seal arrangement and position constraints

* **A and C:** D34 section A-A and note 2 show the rear family-seal bushing
  and mating sealing ring, both red-brown silicone rubber, as components of the
  preassembled housing. Note 3 lists the following wire examples and insertion
  restrictions: AVSS 0.5–0.85 mm² with insulation OD 1.6–1.9 mm at all
  positions; AVSS 1.25 mm², OD 2.0–2.2 mm, **only manufacturer positions
  1, 9, 10, 17, 18, 25, 26, 34**. This is additional to the exact terminal
  crimp rows, not an unrestricted cross-product or a mapping of ECU A/C pins.
* **B:** Exact 1473416-1 assembly drawing D26 note 1 explicitly refers to
  D34 for other features, and I covers this assembly. The documented assembly
  arrangement therefore supports a preassembled family-seal bushing and
  perimeter ring, with material from the referenced drawing. P lists B and
  has general wire conditions, but B-specific cavity limits and the exact
  26-position large-wire eligibility list are **Unknown**. Never carry over
  A/C's eight position numbers to B.
* **All:** F calls the contacts family-sealed. I instructs against dismantling
  the housing. No exact separately orderable bushing/sealing-ring P/N or
  approved service procedure was established. They are part of the housing
  assembly, not documented separately installed per-wire seals; no loose seal
  choices or BOM duplicates created. Use the documented cavity plug for
  unused cavities. Sealed fit with 0.3, 0.35 and other combinations not
  documented by the housing drawing remains Unknown (including 1.0 thin-wall
  and A/C's 0.75 AVSSX/AESSX crimp row vs housing AVSS example).

## Source access and failed attempts

The current TE catalog, exact product pages, C1, C2, P and E were read via
manufacturer-hosted web documents. Direct local TE document downloads for
I/C1/C2 and the prior B/C drawings returned HTTP 403; I, DC, D34 and D26
were reviewed visually from original manufacturer PDFs hosted by third
parties, not reseller assertions. TE's direct controller links are sometimes
unavailable from a fresh web open; following the exact product-page document
link worked for the text-readable specs. The current contact drawings B4/P,
plug P2, Japanese 114-78013 and additional -5 instruction 411-78119 were
located or attempted but their technical contents could not be established;
the latter yielded no extractable text. No dimensions, provisions, or
separately orderable seals are inferred from these inaccessible documents.
Confirm unresolved details with TE, including whether newer exact housing
qualification covers the -5 sealed assembly. Source links and reviewed
revisions remain recorded; no third-party PDF is included in the catalog pack.

Locally inspected manufacturer PDF hashes (SHA-256, research copies in ignored
`build/` directories):

| PDF | SHA-256 |
|---|---|
| 411-78017-O-mirror.pdf | `a897f7d9045bcf220c51fdddb4b4306b5a815ccbb507ab94d1a4196514384bf3` |
| 3-1447221-drawings-mirror.pdf | `b3bfb6b6d83f33f691be6bd8f5a10bb66cc43add983949d44c1fdfdfc1d7d1c3` |
| 1473416-P-publisher-drawing-mirror.pdf | `f84e2cbcf0aec66e60bb241eab04686075ac9686d5e9a97964cb698b2013a45c` |
| 2-1437285-3-drawing-mirror.pdf | `60d606ed03cf70b659c5476c76c7824c5789d96a084eaa074af479bc0ce3590b` |

## Offline update order and preservation

- [Cumulative candidate JSON](../resources/catalog/updates/te-pro8-abc-termination-2026-12.json),
  `te-pro8-abc-termination-2026-12.1`: 12 records (three enriched housings,
  five prior header records, three new terminals and one new plug).
- A is based on its original full record; B/C begin with the **enriched**
  earlier update, not the starter baseline. All old keys/values are retained,
  old source arrays remain an exact prefix, all old detail fields remain
  unchanged, and the five header objects are byte-equivalent as parsed JSON.
  All eight prior single mate links survive; 6473423-1 remains `conflict`,
  `keyCode` omitted. No change to compound/legacy evidence, application
  aliases, device pin references, count-only status or separate header pack.
- A fresh baseline import needs no previous pack. In a scratch copy with
  only 151 baseline records, preview should show three existing conflicts
  and nine additions; simulated result 160. After importing the earlier
  B/C pack (156), cumulative preview should show four additions and eight
  conflicts (five header records differ only by the importer-stamped
  `packVersion`). Do not replace those headers solely to change the version
  label. Review the three housing conflicts against any local edits; locked
  records must remain intact, and any custom data needs a deliberate merge.
  **Do not import the older B/C pack over the cumulative pack afterward:**
  whole-record replacement by the old pack can erase termination evidence.
  Retain the older pack for historical comparison. User-library counts can
  differ; the above are baseline simulations only.
- Candidate remains unapplied; no starter resources, schema, program source,
  user-data profile, project or installed application changed. No new
  executable, packaging, CI dispatch or runtime network feature requested.

## Validation and remaining acceptance

Executed the old and new Python validators against both existing app-generated
`build/catalog-review-1.11-08a3fc1/templates/master-schema.json` and
`build/catalog-review-1.12-650ef9d/templates/master-schema.json` (identical SHA-256
`8a4af62c66903ffefeb6d7b3443bce3f126cff97eaf1e40061098a33304913e5`). All four
runs pass: strict JSON/schema/token checks, nested source indexes, 12 distinct
identities, 12 reciprocal hardware links, six discrete crimp bands with exact
boundary, 108-78140 A9 limitation, no flat fit envelope, no loose seal or guessed
physical map, old source/detail/alias/mate/key conflict preservation, and
equivalent simulated baseline 151→160 or sequential 151→156→160 merges.
Unrelated baseline records and previous pack retained, no shared P/N collision.
JSON serialization/reparse preserves the data. `git diff --check` passed.

`tests/core/tst_catalogcsv.cpp` adds a real Qt regression for preview, conflicts,
fresh/sequential replacement, catalog references, selector projections,
Unknown fit fields, locked-record preservation, duplicates and CSV round-trip.
It has **not been compiled or run**: Python is available but local Qt/CMake/MSVC
toolchain is not. No dependencies installed or workflow dispatched. Actual
application import, assignment, save/reopen, BOM quantities and round-trip
acceptance remain pending for this and the earlier mate batch. At that future
gate, use a scratch library/project, inspect source-backed vs conflict records
and conditional fit information, then verify intentional conflict decisions,
one plug per installed cavity, no added loose seals, and exact preserved header
relationships and user changes before any live-library update.

The development profile's active library SHA-256 remains
`df1f1b95c98df5739213f5ed8832404be4e8dc7fc042eb438339eb72c7b99bcb` and its
previous backup `f779087b32a1caf5ae284b91154cbfc8071e2bbe24c632157cc1dad5e50b80d3`,
matching the prior checkpoint. Pro8-S54 project was not opened or edited.
The Chrome block, support report (unsent), CR112-01–03, other data gaps,
physical maps, UI changes, boot recommendations and wider library completion
remain open. No blocked application launch, repeat scan or bypass/repackage.
