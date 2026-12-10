# CatalogReview1.21 - positive label / clear-cover test

Use the **already accepted CatalogReview1.21** Windows preview. No library update
or new program is needed. Download [CatalogReview121_Label_Test.tbh](fixtures/catalog-review-1.21-label/CatalogReview121_Label_Test.tbh)
and open a copy. All inputs are preloaded.

## Where to click

If the window title says **Add Label**, cancel the open Browse chooser, then cancel **Add Label** to return to the layout.

1. In **Layout**, find connector **A** at the left end of the 200 mm branch. Zoom in on the small rectangular tag hanging **below the branch near A**. Click the letters inside that tag. Selecting the branch line itself shows **Sleeving** and **Add Label** in Properties.
2. With the tag selected, click **Size Label / Clear Cover...** in Properties. Double-clicking the tag also opens this editor.
3. Check that the window title says **Size label and clear cover** and the text box already shows **ABC** on the first line and **D** on the second. Stay on **Lengths**. DYMO **18057** is already selected and the protection layer starts at **None**. The saved label contains the inputs for the clear-cover checks.

[Actual application layout close-up](fixtures/catalog-review-1.21-label/positive-label-branch.png) |
[Editor screenshot](fixtures/catalog-review-1.21-label/positive-label-editor.png)

## Test 1

Open a fresh copy of the project and double-click the existing label.
Click **Browse...** beside **Label Type**.

Expected: DYMO **18057** has **(Recommended)** beside it, matching the editor.
[Recommended label screenshot](fixtures/catalog-review-1.21-label/positive-label-browse.png)

## Test 2

Open a fresh copy of the project and double-click the existing label.
Click **Browse...** beside **Protection layer**.

Expected: TE **NB16104001** has **(Recommended)** beside it, matching the editor.
[Recommended cover screenshot](fixtures/catalog-review-1.21-label/positive-cover-browse.png)

## Test 3

Open a fresh copy of the project and double-click the existing label.
Click **Use Recommended** beside the clear-cover recommendation.

Expected: **NB16104001** becomes the selected protection layer instead of None.
[Assigned cover screenshot](fixtures/catalog-review-1.21-label/positive-cover-assigned.png)

Report one Pass/Fail for each test. To retain the change in your copy after
Test 3, click OK, review the confirmation and choose Apply settings, then save.

## Test assumptions - NOT measured S54 data

The project has a single synthetic 5 mm circular bundle (packing factor 1,
10% passage margin) and the supported DR-25 3/8 in primary sleeve 5039264026.
No tape or lace is installed. The label uses synthetic 12 mm printed axial
length and 3 mm pre-recovery and installed text height; completed round
substrate 6.35 mm, marker radial build 0.25 mm, over-marker maximum 6.85 mm,
both cover ends 6.35 mm, insertion-path maximum 7.2 mm, diametrical slide and
grip allowances each 0.2 mm, and service temperature 25 C. The process-review
checkbox is a synthetic test assumption; no physical process was performed.

The program compares supplied dimensions to source-backed catalog bounds.
The 3/8 in RT-375 has 9.5 mm minimum expanded ID and 4.74 mm maximum recovered
ID; the example fits the supplied 7.4 mm passage and 6.15 mm grip bounds.
[Installation review confirmation](fixtures/catalog-review-1.21-label/positive-cover-installation-review.png)
retains the print/installed fit review and conditional recovery; the
fixture is not a manufacturing qualification. On a copy of S54 the program
can compare exact candidates and flag missing/failed inputs, but actual
completed sleeve and marker dimensions, printer/media text dimensions and
usable perimeter, cover-end contacts, insertion path, service/process
applicability and axial recovery/cut tolerances still need real evidence.
