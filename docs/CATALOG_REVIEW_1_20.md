# CatalogReview1.20 — DR-25 range and Properties

Development preview, separate from the stable release. Existing user library
is **not** merged automatically. Update Library > Review missing DR-25 full
size range > review > Apply > main Parts Library OK. Existing/custom/locked
records remain unchanged. The earlier 2-record DR-25 dimensional update is
still available separately.

## Manufacturer evidence and remaining gaps

TE Connectivity RAYCHEM DR-25 black crosslinked elastomer, single wall, reel
(SP). Manufacturer pages linked by exact part number; the linked manufacturer
Customer Drawing DR-25 C2, sheet 1, supplies the expanded ID minimum, recovered
ID maximum, and fully recovered nominal wall. Catalog 1654025 p. 3-24 supplies
family tolerance and temperature notes; product page rounded values are retained
separately. 408-160187 Rev A §4.1.1 supplies the largest usable size guidance.
The 55–90% instruction uses as-supplied OD, not ID: it is not asserted as a
verified installation criterion here.

| Nominal in | Manufacturer PN | Drawing expanded/recovered ID, mm | Drawing nominal wall, mm |
|---|---|---|---|
| 1/8 | 5039324007 | 3.18 / 1.57 | 0.76 |
| 3/16 | 5039294018 | 4.75 / 2.39 | 0.83 |
| 1/4 | 5039274019 | 6.35 / 3.18 | 0.89 |
| 3/8 | 5039264026 | 9.52 / 4.75 | 1.02 |
| 1/2 | 5039304024 | 12.70 / 6.35 | 1.21 |
| 3/4 | 5039254029 | 19.05 / 9.52 | 1.45 |
| 1 | 5039244037 | 25.40 / 12.70 | 1.78 |
| 1-1/2 | 5039234011 | 38.10 / 19.05 | 2.41 |
| 2 | 5039314011 | 50.80 / 25.40 | 2.79 |
| 3 | 5039364006 | 76.20 / 38.10 | 3.18 |
| 4 | 4017984001 | 101.60 / 50.80 | 3.55 |

All 11 documented standard sizes covered by exact reel identities. The
previous two records are unchanged; the new 9 carry service -75 to +150 °C,
product-page minimum recovery 175 °C, catalog minimum shrink 150 °C and full
recovery 175 °C. Catalog nominal tolerances are recorded separately from drawing
nominals rather than mixing rounded values. 4-inch product page has no wall
value; its drawing supplies one. Reel length, distributor stock, actual
as-supplied OD, installed/restricted recovery wall, axial behavior, insertion
clearance and physical fit remain unverified; no arbitrary values supplied.
Other cut lengths/packages are not inferred. The family temperature evidence
also applies to the historical pair, without modifying their saved records.

## Customer checks

Use a copy of the customer project/library. The portable verification folder
includes CatalogReview120_DR25_Test.tbh (synthetic, not the S54 project).

### Test 1
Review the missing DR-25 full size range in the existing library.
Expected: nine new sizes if the two 1.19 records were installed, with existing
records unchanged after Apply and main OK. Report: pass/fail.

### Test 2
Search DR-25 in Parts Library.
Expected: eleven exact size records (1/8–4 inches) after the update. Report:
pass/fail.

### Test 3
On the supplied test project select the 0.41-inch branch and TE Connectivity
RAYCHEM DR-25 as sleeve type.
Expected: estimated 3/4-inch recommendation, PN 5039254029, not an automatic
assignment. Report: pass/fail.

### Test 4
Click Use Recommended Size on that branch.
Expected: 5039254029 is assigned. Report: pass/fail.

### Test 5
Narrow the Properties dock on a branch with long layer descriptions.
Expected: no horizontal scrolling or clipped warnings/buttons; vertical
scrolling remains available. Report: pass/fail.

### Test 6
Open a copy of the S54 project and inspect the formerly missing seed-hs2-1-2.
Expected: original approximate generic 1/2-inch heat shrink, not a guessed
manufacturer part. Report: pass/fail.

### Test 7
On a copied project, explicitly select a documented size for an unlocked
unresolved sleeve.
Expected: the selected exact identity replaces only that assignment.
Report: pass/fail.

### Test 8
Undo a sleeve reassignment.
Expected: the original exact identity returns. Report: pass/fail.

### Test 9
Open Branch Layer Manager on a taped branch.
Expected: readable manufacturer/family/part number rather than the internal
catalog identifier. Report: pass/fail.

No new physical fit claims. The synthetic 0.41-inch fixture is exactly 10.414 mm
with a 10% margin and circular bundle model; 3/4 inch is the largest candidate
meeting the existing passage and recovered ID checks. Adding ideal full
80%-overlap underlay tape tests the change to a 1-inch proposal, not physical
approval. Actual customer bundle OD, tape and installation path require review.
