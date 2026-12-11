# CatalogReview1.21 - optional tape and installed lacing

Use the accepted CatalogReview1.21 Windows preview. No catalog update or new
program is needed. The three projects are synthetic examples with one 200 mm
**Optional materials branch** from connector **A** (left) to **B** (right).
A source-backed DR-25 3/8 in (5039264026) is assigned over a synthetic 5 mm
circular bundle. All three are in millimeters.

## Files (open copies)

- [Optional start](fixtures/catalog-review-1.21-optional/CatalogReview121_Optional_Start.tbh):
  both reminders present, no added layers.
- [Tape reviewed](fixtures/catalog-review-1.21-optional/CatalogReview121_Tape_Reviewed.tbh):
  tape marked not required, lacing reminder present, no added layers.
- [Lacing saved](fixtures/catalog-review-1.21-optional/CatalogReview121_Lacing_Saved.tbh):
  tape marked not required and an installed lacing example already saved.
- [ZIP fallback with all three projects and guide](fixtures/catalog-review-1.21-optional/CatalogReview121_Optional_Tests.zip).

[Actual layout close-up](fixtures/catalog-review-1.21-optional/optional-branch.png) |
[Exact Problems row](fixtures/catalog-review-1.21-optional/optional-problems-start.png) |
[Context-menu action](fixtures/catalog-review-1.21-optional/optional-tape-context.png)

## Test 1

Open **Optional start**. In Problems, right-click **NO TAPE ASSIGNED** for
Optional materials branch. Choose **Not required for this branch**.
Expected: only the tape reminder disappears; lacing remains.

## Test 2

With Test 1 just completed, choose Edit > Undo.
Expected: the tape reminder returns.

## Test 3

After Test 2, choose Edit > Redo.
Expected: the tape reminder disappears again.

## Test 4

Open **Tape reviewed**. In Layout select the A-B line, then Properties >
Manage Layers.
Expected: **Tape not required for this branch** is checked after reopening.
[Manager screenshot](fixtures/catalog-review-1.21-optional/optional-tape-review.png)

## Test 5

Open a fresh **Tape reviewed** file. Select the A-B line; choose the same
Sleeving size **5039264026** in Properties.
Expected: the tape reminder stays absent.

## Test 6

Open a fresh **Tape reviewed** file. Select the A-B line; choose the different
size **5039274019** (1/4 in) in Properties.
Expected: tape and lacing reminders each appear exactly once.

## Test 7

Open **Lacing saved**. Select the A-B line and click Manage Layers.
Expected: an installed TEST-LACE-01 polyester cord (synthetic) row is present
with coverage **50 to 110 mm from A**.
[Reopened manager](fixtures/catalog-review-1.21-optional/optional-lacing-reopened-manager.png)

## Test 8

In the same saved project's manager, select the installed lacing row and
click Edit.
Expected: Peak OD addition is **0.4 mm**; its basis explicitly says synthetic.
[Reopened lacing details](fixtures/catalog-review-1.21-optional/optional-lacing-reopened.png)

## Test 9

Open **Lacing saved** and inspect Problems.
Expected: the missing-lacing reminder is absent.

## Test 10

Open **Lacing saved**, select the A-B branch and open Manage Layers.
Expected: Tape not required remains checked.

The lacing example was created through Add Installed Lacing in the developer
test. No typing is required for customer tests. If you want to replay the
creation yourself on a copy of Tape reviewed: choose Add Installed Lacing,
enter TEST-LACE-01 polyester cord (synthetic), uncheck Whole branch, From A,
offset 50 mm, coverage length 60 mm, peak OD addition 0.4 mm, basis
"Synthetic local peak test input, not measured hardware", leave Install
below primary sleeve unchecked, OK, Save. These are test inputs, not
installation measurements or a recommendation to use a particular cord.
No lace spool quantity or uniform wall is inferred.
