# CatalogReview1.14 — library selection and unified label editor

This bounded review corrects the reported 1.13 Pro8 update/plug search and
connector-field search, plus the label workflow. It retains the 160-record
reviewed baseline, existing data profile, prior catalog records and project
format. No new manufacturer specifications, physical pin maps or device
packages are inferred. All source gaps remain documented.

## Existing user library

The previous profile location and filename are unchanged. Close the program
normally and **copy** the active library and previous snapshot into a separate
dated backup folder, using the paths shown by Update Library > Library storage
and backup location. That menu only displays paths; it does not make the copy.
Keep the original project and prior working portable software.

- **Review All Missing Library Updates** now includes the cumulative Pro8
  identities. It adds only selected missing records; existing records are
  not replaced. Superseded missing A/B/C definitions come from the current
  cumulative pack, not the obsolete baseline. Previously installed/deleted
  identities are unchecked; review deliberate restores explicitly.
- **Review Pro8 connector and termination update** remains the dedicated
  existing-record difference/replacement action. Existing conflicts are
  unchecked and locked records protected. Apply chosen rows then OK in the
  main Parts Library to save. Cancel discards pending changes. Do not use
  Restore Defaults or import the older B/C-only pack over the cumulative data.

## Focused manual acceptance — test copy only

| ID | Check |
|---|---|
| CR114-01 | Review All Missing, cancel once, then apply intended missing rows and click main Library OK. After reopening, search exact `4-1437284-3` in Catalog and Contacts, Seals & Plugs. Exact part ranks first. Select in Plug P/N of a normal unused Pro8 cavity, verify one piece/no loose seal, save/reopen. |
| CR114-02 | Type `pro8`, `PRO 8`, ECUMaster and reordered terms in connector Part number. Select the exact A/B/C row; verify maker, identity, pins and count-only warning. Escape or unselected search leaves existing connector unchanged. Custom opens an explicit manual-entry dialog. No ECU pin functions are applied when selecting ordinary hardware. |
| CR114-03 | Segment Add Label and right-click Add Label Here open the same complete editor. Cancel leaves no blank label/Undo item. Branch name remains editable separately. Distance initially follows clicked point or midpoint. |
| CR114-04 | Lengths first, Fit details second. Label Type and Protection layer choose exact records (searchable browse). Automatic/Manual independent, Manual override next to each mode, Arial 12 for new labels, multiline Enter, both 1.25 defaults. Check first-open controls/results/warning/buttons without manually resizing or outer scrolling on normal monitor. |
| CR114-05 | Actual axial/placement/known stock size failures appear immediately below Font/Size with uppercase headline and dimensions/remedy. A near-end label with None fits when its actual label interval fits; selecting cover may correctly fail. Clearing cover updates immediately. Unknown wrap circumference remains a separate gap. |
| CR114-06 | Back retains draft, Cancel discards, Apply creates/updates in one document Undo/Redo operation (including project-default impacts). Save/reopen and verify exact stock/cover, text/font, position, modes, lengths and installed quantities. |

Detailed additional fit measurements and project-default editing are on Fit
details. Calculated cover length when None is suggested metadata only; no
tubing BOM entry. The user may retain a current custom assignment. Conditional
Pro8 terminal fit, small-wire qualification, B-specific cavity restrictions,
6473423-1 key conflict and usable stock-wrap circumference remain unresolved.
No automatic software or library networking.

This is a substantive new review build. Functional checks, archive checksums
and prior successful downloads do not establish browser/antivirus clearance;
keep security protections enabled. If the new download is blocked, report
the exact warning rather than bypassing it. Use the prior accepted build as
fallback without overwriting your library or project.
