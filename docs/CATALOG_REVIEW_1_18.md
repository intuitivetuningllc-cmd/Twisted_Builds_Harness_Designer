# CatalogReview1.18 ? focused customer tests

Use a test copy of the project. In Parts Library, **Update Library ? Review DR-25 size and dimensional update**, review the addition and the quarter-inch replacement separately, apply the selected records, and accept the outer Parts Library with OK.

## Test 1
Action: Open a valid label draft on a branch without a sleeve.
Expected: NEED TO ADD SLEEVING FIRST, without a Save/selection block.
Report: Pass or fail.

## Test 2
Action: Choose the DR-25 family for a branch with an approximately quarter-inch bundle.
Expected: The exact size recommendation is displayed if the actual modeled underlay qualifies.
Report: Recommended part number or specific reason.

## Test 3
Action: Accept Use Recommended Size.
Expected: The exact selected sleeve is assigned without requiring tape or lace.
Report: Pass or fail.

## Test 4
Action: Inspect Problems after assigning a sleeve with neither optional material.
Expected: One nonblocking reminder for each absent material, with branch location.
Report: Pass or fail.

## Test 5
Action: Right-click an optional reminder and choose Not required for this branch.
Expected: That reminder resolves; Manage Layers lets you revisit the decision.
Report: Pass or fail.

## Test 6
Action: Assign a different sleeve size.
Expected: Absent optional material reminders reappear once.
Report: Pass or fail.

## Test 7
Action: Edit a tape layer to Install below primary sleeve.
Expected: The primary sleeve underlay changes, unlike an outside layer.
Report: Pass or fail.

## Test 8
Action: Add Installed Lacing in Manage Layers with an identified material and justified local peak OD addition.
Expected: Local peak geometry changes, with no fabricated uniform lace wall or consumption.
Report: Pass or fail.

## Test 9
Action: Open Label Type Browse when a documented diameter-based candidate is available.
Expected: Exact recommended identity matches the editor; estimated geometry is identified.
Report: Exact candidate or unavailable reason.

## Test 10
Action: Reopen a label after changing its construction.
Expected: Old completed-OD dimensions require applicability review.
Report: Pass or fail.

Installed-label physical calibration remains pending. No universal A18054 shrink factor is used.
