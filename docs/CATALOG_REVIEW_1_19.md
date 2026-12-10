# CatalogReview1.19 ? fractional tape envelope correction

Extract separately and use a test project copy. The catalog is unchanged from 1.18; no repeat update is needed if already applied. Otherwise use Parts Library > Update Library > Review DR-25 size and dimensional update, deliberately review/Apply the replacement and addition, then main Parts Library OK.

The controlled automated regression uses a synthetic circular 4.00 mm underlay (0.1574803 in), real tesa 51036-00060-02 nominal 0.26 mm thickness, below-primary full coverage, 20% overlap, zero anchor turns, 10% margin. The idealized range is 4.52?5.04 mm (about 0.18?0.20 in), passage requirement 5.544 mm (about 0.22 in). The exact DR-25 proposal among the two bundled records is 5039274019, not 5039264026. These are fixture inputs, not inferred measurements of your harness.

## Test 1
Action: Review DR-25 Properties on a test branch with 20% below-primary tape overlap.
Expected: The recommendation is calculated using the lower and upper underlay estimates, displayed in project inches. For the exact controlled fixture above it is 5039274019.
Report: Candidate part number or specific sizing reason.

## Test 2
Action: Explicitly accept Use Recommended Size on that test branch.
Expected: The same exact proposed part is assigned, with no change to the tape layer.
Report: Pass or fail.

## Test 3
Action: Undo and redo the accepted sleeve recommendation.
Expected: Prior and recommended part identities are restored in turn.
Report: Pass or fail.

## Test 4
Action: Change a below-primary tape layer to outside the primary sleeve.
Expected: Its buildup no longer contributes to the primary-sleeve underlay.
Report: Pass or fail.

## Test 5
Action: Inspect the recommendation for a test branch with missing underlay data.
Expected: Missing data is explained; no unsupported recommended size is assigned.
Report: Pass or fail.

Keep the 1.17 accepted searches, selection, persistence and visibility passes. No new empty or installed DYMO measurements are required to test the correction. Installed-label calibration remains pending; nominal tape/DR-25 geometry is not installed fit approval.
