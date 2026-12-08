# EMU PRO 8 connector B/C — bounded mating-header evidence batch

**Reviewed:** 2026-12-08. Scope: Master Requirements 39.11–39.12.
This is an offline data update, not an application release or user acceptance.

## Evidence reviewed

- **TE current matching table (T):** [SUPERSEAL 1.0 Connectors for Industrial & Commercial Transportation, document ict-superseal1p0-cat-a4-1-1773985-2-en, revision 12-2025, printed/PDF page 9](https://www.te.com/content/dam/te-com/documents/industrial-and-commercial-transportation/global/ict-superseal-cat-a4-1-1773985-2-en.pdf#page=9), potting-header/receptacle matching table. The row identifies the exact housing and header, four-row position count, key and lock variant. Exact product pages linked below establish PCB mount orientation and pin-contact type. Page 10 flange/lever families are not inferred to mate.
- **TE B drawing (DB):** [1473416, rev P, sheet 1 of 1, Table 1](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=English&DocNm=1473416&DocType=Customer+Drawing&PartCntxt=1473416-1), plug housing single 26-position assembly, revision date 28 March 2011. [Original TE drawing mirrored in Octopart's document PDF, page 2](https://datasheet.octopart.com/1473416-1-TE-Connectivity-datasheet-37984558.pdf#page=2). Rendered and visually inspected the manufacturer title block, exact housing variant and Table 1, not a distributor's interpretation. Local PDF SHA-256 `f84e2cbcf0aec66e60bb241eab04686075ac9686d5e9a97964cb698b2013a45c`.
- **TE C drawing (DC):** [2-1437285-3, rev P, sheet 3 of 4, Table 1](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=English&DocNm=2-1437285-3&DocType=Customer+Drawing&PartCntxt=4-1437290-0), double-lock 34-position plug housing drawing. [Original TE drawing mirrored in Octopart's document PDF, page 4](https://datasheet.octopart.com/2-1437285-3-TE-Connectivity-datasheet-37988398.pdf#page=4). Rendered and visually inspected title block and Table 1, including exact C variant. Local PDF SHA-256 `60d606ed03cf70b659c5476c76c7824c5789d96a084eaa074af479bc0ce3590b`.
- **TE automotive catalog (J):** [Terminals & Connectors for Automotive Applications, 2018 document, page 96 model-number table](https://www.te.com/content/dam/te-com/documents/automotive/jpn/180525_AutomotiveConnector_web.pdf#page=96), corroborating exact single/compound relationships. The table identifies current-style tin-plated replacement model numbers; do not infer interchangeability by changing a prefix.
- **Device application (E):** [ECUMaster EMU PRO 8 Pinout v1.0, page 1 connector part-number table](https://ecumaster.com/files/EMU_PRO/EMU_PRO_8_Pinout_v1.0.pdf). Manufacturer product pages [1473416-1](https://www.te.com/en/product-1473416-1.html) and [4-1437290-0](https://www.te.com/en/product-4-1437290-0.html) separately confirm exact count and housing key code. E documents B as 26 positions, 3 top/2 bottom; C as 34 positions, 2 top/1 bottom. Device labels such as B/C are not manufacturer molded cavity markings.

TE's current manufacturer catalog/product pages were readable through web research, but direct local requests to the manufacturer PDF endpoint returned HTTP 403. The two exact housing drawing PDFs were obtained from the mirror, then rendered using the installed Windows PDF renderer (no new dependencies). Their original TE title blocks/data, not distributor sales text, provide the drawing evidence. The direct TE link and alternate mirror are retained in the record sources. Direct individual header drawing for 6473423-1 could not be downloaded locally, so its contradictory key metadata is unresolved. No physical image/map is added from incomplete cavity-marking evidence.

## Five current single-housing relationships

All five pairings appear in T's explicit part-number rows and the appropriate TE housing drawing Table 1. Positions, PCB orientation and pin contact type were independently checked on each exact header product page. The word “upper/lower” describes header locking variant, not software drawing-view direction.

| Housing | Header (exact TE product source) | Positions / rows | Key evidence | Lock | PCB orientation | Evidence decision |
|---|---|---:|---|---|---|---|
| B — 1473416-1 | [6473423-1](https://www.te.com/en/product-6473423-1.html) | 26 / 4 | T and J give 3; exact product page gives 4 | Upper | Right angle | DB Table 1 explicitly names this mate. Store exact documented relationship with warning; header verification `conflict`, `keyCode` omitted (Unknown). Confirm key code/physical compatibility with TE before ordering or installation. |
| B — 1473416-1 | [6473418-2](https://www.te.com/en/product-6473418-2.html) | 26 / 4 | 3 (T and exact product page) | Upper | Vertical | T 26-position vertical row, DB Table 1; source-backed. |
| C — 4-1437290-0 | [6437288-1](https://www.te.com/en/product-6437288-1.html) | 34 / 4 | 1 (T) | Upper | Right angle | T 34-position upper row, DC Table 1; source-backed. |
| C — 4-1437290-0 | [2-6437285-5](https://www.te.com/en/product-2-6437285-5.html) | 34 / 4 | 1 (T) | Lower | Right angle | T 34-position lower row, DC Table 1; source-backed. |
| C — 4-1437290-0 | [2-6447232-3](https://www.te.com/en/product-2-6447232-3.html) | 34 / 4 | 1 (T) | Upper | Vertical | T 34-position vertical row, DC Table 1; source-backed. |

B's 6473423-1 code conflict is not silently resolved by the catalog or by assuming suffix `-1` means a certain key. T/J and DB supply documentary evidence for the exact mating relationship, but that does not certify a physical sample with a contradictory key attribute. B's housing code 3 and C's housing code 1 remain supported and unchanged; none of the header relationships is proof that a particular header is installed inside the ECU.

## Compound and legacy evidence retained separately

These manufacturer-listed compound 60-position headers take **two** housings, not a one-to-one 26- or 34-position alternative. Keep them in `details.compoundHeaderEvidence`, not the single-housing `compatibleMates` array. Their precise section pin mapping, mechanical integration and compound selection workflow remain open.

| Exact 60-position header | Housing sections from manufacturer evidence | Lock / orientation | Evidence |
|---|---|---|---|
| [6473427-1](https://www.te.com/en/product-6473427-1.html) | B 1473416-1 (26, key 3) + A 4-1437290-1 (34, key 2) | Upper / right angle | T p9 60-position row, DB Table 1, J p96. |
| [6437288-3](https://www.te.com/en/product-6437288-3.html) | C 4-1437290-0 (34, key 1) + 3-1437290-7 (26, key 1) | Upper / right angle | T p9 60-position row, DC Table 1, J p96. |
| [6437288-5](https://www.te.com/en/product-6437288-5.html) | C 4-1437290-0 (34, key 1) + 3-1437290-7 (26, key 1) | Lower / right angle | T p9 contains a discrepant C number `4-143790-0`; DC Table 1 explicitly names 6437288-5 and J p96 model-number table gives the exact pair. Retain the discrepancy, not an inferred correction or single mate. |

DB also lists drawing-era 1473423-1 (26), 1473418-2 (26), 1473427-1 (60) for B. DC lists 1437288-1 (34), 2-1437285-5 (34), 2-1447232-3 (34), 1437288-3 (60), 1437288-5 (60) for C. These are explicit historic drawing references; exact current product pages for the five single-housing legacy variants could not be opened, and their full current configuration and lifecycle are Unknown. Kept as evidence notes (`details.drawingEraMateEvidence`), not as newly selectable records. Connector A's already-recorded 6437288-2, 2-6437285-6, 2-6447232-4 and its exact record are unchanged.

## Data patch and preservation

Patch: [`resources/catalog/updates/te-pro8-bc-mates-2026-12.json`](../resources/catalog/updates/te-pro8-bc-mates-2026-12.json), pack version `te-pro8-bc-mates-2026-12.1`. It contains two complete enriched existing housing records and five new exact `header` records with reciprocal references and zero-based source indexes. No geometry, cavity labels, contact lists or dimensional assumptions were added. A deliberately independent, reviewable pack avoids changing the baseline bundled resources/profile or requiring a recompile. It is **not applied** to the user's active library. No new package or runtime integration is generated. When installation is appropriate, the existing Import CSV / Pack preview will require explicit decisions for the two existing records; compare to any user edits, leave unselected/locked records intact, and do not replace user-specific information merely to obtain the new relationships.

### Verification performed

```
python tests/catalog/validate_pro8_bc_pack.py build/catalog-review-1.11-08a3fc1/templates/master-schema.json
python tests/catalog/validate_pro8_bc_pack.py build/catalog-review-1.12-650ef9d/templates/master-schema.json
```

Both pass using existing application-generated schema files; their SHA-256 values are identical (`8a4af62c66903ffefeb6d7b3443bce3f126cff97eaf1e40061098a33304913e5`). Strict duplicate-key JSON parsing, field/type/token and source URL/index checks, seven identities, reciprocal five references/counts/lock/orientation, conflicts and explicit Unknown key, no shared connector/header P/N collision, all existing source/alias values preserved, no fabricated cavities and compound/legacy separation all pass. A simulated merge against the 151 bundled professional records produces 156 (two replacements and five additions), preserving all unrelated records. `tst_catalogcsv.cpp` adds an actual future Qt preview/apply/conflict/locked/CSV round-trip regression; no local Qt/CMake/MSVC build toolchain is available, so that regression is **not executed** in this data-only batch. No hosted build or new package commissioned, no 1.12 binary executed, no scans repeated. `git diff --check` passed. Active user-library and previous-backup hashes unchanged; live project untouched. No acceptance result or whole-library completion is implied.
