# CatalogReview1.22 - project units, installed lacing, clear cover

Extract the Windows x64 application ZIP to its own folder. Run
`bin/twisted-harness-designer.exe` from the extracted folder. Extract the
matching test-project ZIP separately. Use copies of the projects.

Both projects have one 200 mm **Lacing clear branch** from A (left) to B
(right), with an existing **ABC / D** label. Double-click the label tag to
open Size label and clear cover; do not Add Label. Measurements in Ready
are synthetic test inputs; they are not physical fit or installation claims.

[Actual branch and existing label](lacing-clear-branch.png)

## Test 1

Open Lacing_Clear_Missing.tbh. Layout > select A-B > Properties > Manage
Layers. Select the manual lacing row, click Edit > Browse. Search Alpha
Wire or 805060B. Expected: exact Alpha Wire 805060B appears; selecting it
does not fill the unknown peak.

[Catalog picker](lacing-picker.png) | [Unknown peak](lacing-unknown-peak.png)

## Test 2

Open a fresh Missing project. Double-click ABC / D. Scroll to Recommended
clear. Expected: each missing input is on a separate bullet. Fit details...
opens the fields (manual protection Browse remains available).

[Missing inputs](clear-missing.png) | [Fit details](clear-fit-details.png) | [Browse explanation](clear-missing-browse.png)

## Test 3

Open Lacing_Clear_Ready.tbh. Double-click ABC / D. Initially protection
is None. Click the lower Use Recommended button beside Recommended clear.
Expected: NB16104001 (TE RT-375 clear 3/8 in spool) is selected.

[Lower recommendation button](clear-ready.png) | [Applied part](clear-applied.png)

## Test 4

In the copy from Test 3, click OK, Apply settings, save and reopen the
file. Double-click ABC / D. Expected: NB16104001 remains selected.

[Reopened editor](clear-reopened.png)

## Test 5

Open a fresh Ready file. In Edit > Preferences, set Units for current
harness to Inches (in), then OK. Leave Default units for new harnesses
unchanged. Expected: the A-B branch now displays about 7.87 in.

[Preferences](units-preferences-in.png) | [Inch layout](units-layout-in.png)

## Test 6

On the same open project, Edit > Preferences > Units for current harness
> Millimeters (mm) > OK. Expected: the same branch displays 200 mm.

[Preferences](units-preferences-mm.png) | [Millimeter layout](units-layout-mm.png)

## Test 7

On the same copy, set current units to Inches again, save, close and
reopen the project. Expected: the branch still displays about 7.87 in.

[Reopened inch layout](units-reopened-in.png)

The optional Alpha Wire catalog record is included in both project snapshots.
To install it in a separate library, use Parts Library > Update Library >
Review missing installed lacing materials, review and apply, then OK.
