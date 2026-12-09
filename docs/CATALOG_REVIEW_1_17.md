# CatalogReview1.17 ? focused customer acceptance

Use the new portable build in its own folder and a copy of the test project. The catalog contents are unchanged. No new profile import is required.

## Test 1
**Action:** Open Add Label and click the blank Label Type search field, then type `das`.
**Expected:** The query is exactly `das`; None remains separately identified.
**Report:** Pass or fail.

## Test 2
**Action:** Tab into the Protection layer search field and type `RT375`.
**Expected:** The query starts blank and shows the matching clear choices without assigning one.
**Report:** Pass or fail.

## Test 3
**Action:** With a material already assigned, type a different query and press Escape.
**Expected:** The original exact material remains assigned and the query returns to blank.
**Report:** Pass or fail.

## Test 4
**Action:** With no completed substrate geometry available, open Label Type Browse.
**Expected:** Browse explains the missing input; no arbitrary row is marked Recommended.
**Report:** Pass or fail.

## Test 5
**Action:** When the editor shows a qualified recommendation, open its Browse chooser.
**Expected:** The same exact candidate is marked Recommended, without automatic selection.
**Report:** Pass, fail, or no qualified candidate (report the explanation shown).

## Test 6
**Action:** Explicitly select a material and apply the label, then save/reopen the test copy.
**Expected:** The exact identity is retained.
**Report:** Pass or fail.

## Test 7
**Action:** Change a material in the editor and Cancel.
**Expected:** The previous assignment remains unchanged.
**Report:** Pass or fail.

## Test 8
**Action:** Apply a material change and use Undo/Redo.
**Expected:** The assignment changes back and forward in one operation.
**Report:** Pass or fail.

## Test 9
**Action:** Open the label editor normally on your display.
**Expected:** Search fields, assignments, sizing and actions are visible without manual enlargement.
**Report:** Pass or fail.

The previously reported DYMO/clear search and selected 18056 warning passes remain recorded. Installed-label calibration remains pending; do not use a synthetic fit fixture as a physical measurement or assume an arbitrary candidate is approved.
