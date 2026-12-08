# CatalogReview1.15 ? printable markers, clear protection and placement

This bounded review retains the accepted 1.14 workflows, current profile path,
project format, real catalog, custom/pinned records and historical acceptance.
It adds a separately versioned **14-record** reviewed offline material pack:
ten exact DYMO RHINO printable heat-shrink marker cartridges (white/yellow,
6/9/12/19/24 mm), and four distinct TE Raychem RT-375 CLEAR spool/stick
identities. Current complete bundled review has 174 exact records; customized
libraries need not have that count. No data is silently imported into an
existing profile.

## Update the existing library deliberately

Close the application normally and copy the active library and previous
snapshot into a dated backup. Update Library > Library storage and backup
location displays paths; it does not perform a backup. Keep the original
project and prior working portable software. Extract the new ZIP once, open
`bin/twisted-harness-designer.exe`, and work on a project copy.

Use **Parts Library > Update Library > Review missing DYMO and TE label
materials** (or Review All Missing Library Updates). Review and Apply only
the intended additions, then click the outer Library OK to save. Cancel
does not change saved data. Existing identities, locked/custom records and
intentional deletions are protected. No Restore Defaults, older pack
replacement or startup reset is needed.

## What the sizing quantities mean

- Text lines and blank lines remain axial hard lines. Font W is the widest
  line, H the stacked block height; Arial 12 is a desktop planning estimate,
  not printer capability. Measured pre-recovery width/height and usable
  printer/media band are separate from installed text W/H. Unknown recovery
  transforms are not deduced from tubing shrink ratio.
- Enter measured installed H and a limiting usable perimeter (or round OD
  with an explicit installed reserved/unusable perimeter) for the installed
  wrap check. A measured nonround perimeter does not establish pass-over OD.
  Full round circumference is an upper bound when the reserved area is
  unknown. Models are estimates even with documented wire OD. Unknown primary
  or additional layer thickness is not zero.
- Fit details separates substrate OD/perimeter, maximum installed marker
  build or measured over-marker OD, maximum pass-over OD (including a connector
  or boot only if actually passed), both cover-end contact ODs, and documented
  positive diametrical slide/grip allowances. Measure a localized knot high
  spot over the marker, rather than crediting it as uniform perimeter. The
  local tape model uses ceil(1/(1-overlap)) plus local anchor plies over a tape
  width; actual compression/stretch geometry requires measurement.
- Review service temperature and installation process. An outside
  expanded/recovered guarantee is not necessarily measured nonfit. RT-375
  selection favors the largest qualifying snug size. No universal clearance
  percentage or automatic recovered-wall assumption.
- New labels can reference a connected connector layout endpoint via an
  explicit path, with distance to the nearest finished label edge. The
  physical wire-exit offset and measured connector/boot keep-out can be
  supplied in Fit details. Legacy labels retain their saved center until
  explicitly converted. A changed/disconnected stored route needs review.
- Length multipliers remain 1.25 by default. A measured installed W, if
  supplied, is the axial basis; otherwise print W is only the planning basis.
  Raw marker cut and cover raw cut/tolerance are separate from finished
  dimensions and stock capacity. For RT-375 the full-recovery drawing gives
  0 to -10% axial change; 1.000 in minimum coverage needs at least 1.111...
  in raw length before negative tolerance. Possible upper occupancy must
  also fit; applicability to constrained recovery is not assumed. Measure or
  explicitly trim/apply verified lengths if necessary. Manufacturer supplied
  cutting tolerance table is stored as source data, not an automatic bench
  tolerance. None cover has no installed tubing or cover BOM contribution.

## Focused user acceptance (test copy)

| Check | What to verify |
|---|---|
| CR115-01 | Review/Cancel then apply the missing materials, outer OK, reopen. Search all exact DYMO white/yellow widths and clear RT-375 sizes/forms; 24 mm exact cable range remains Unknown. Current/locked/pinned identities preserved. |
| CR115-02 | Type DYMO, white/yellow, RT375, RT-375, 375, Raychem, RNF, 1/4, 3/8, 1/2, exact P/N directly into Lengths selectors. Highlight/filter/Escape do not assign. Explicit selection and Browse show matching exact identity; Current and Recommended remain separate. |
| CR115-03 | Enter two/three lines, including a blank and shorter final line. Preview W=max width, H increases. Compare known measured print H and installed H against separate limits. Fixture: measured installed OD .25 in and H 5.74306 in fails wrap even with None; unknown installed H must not suppress established media-capacity warning. Do not treat the example as the actual harness. |
| CR115-04 | Enter known local measured geometry or review layer estimate; tape/lacing/sleeve/marker construction, insertion path, both cover ends and allowances affect the qualified recommendations. Use Recommended is explicit. Check raw cut/upper cover interval and actual keep-out warnings. Missing fields stay Unknown. |
| CR115-05 | For a new label select connector at either end, set a nearest-edge gap, change text length, verify gap stays fixed while center changes. Legacy center conversion initially preserves position. Check branch/cover intrusion and review if path becomes invalid. |
| CR115-06 | Confirm Back retains draft, Cancel leaves data unchanged, Apply one Undo/Redo, and exact material/placement/modes/text/lengths/BOM reopen. Check first-open visible controls and warnings on your monitor. |

Do not fabricate printer capabilities, recovery transforms, wall thickness,
24 mm application ranges or connector obstruction geometry. General printer
driver/export, automatic knot geometry without data, physical connector/boot
workflows and ECU signal presets retain their separate future scope.
The old 1.12 browser warning remains unresolved; functional/artifact checks
are not security clearance. Keep normal protection enabled and retain 1.14
as fallback.
