# CatalogReview1.13 — validated Pro8 catalog integration

This is a development preview, not a production release or a security-clearance
verdict. It retains CatalogReview1.12's implemented label and clear heat-shrink
corrections: cover choice on Lengths, independent Automatic/Manual length modes,
font-based suggestions, precise axial-length warning, and Apply settings / Back
to edit. Those three user acceptance checks (CR112-01–03) remain pending.

## What is new

The executable now contains the independent cumulative Pro8 manufacturer
catalog pack. On a **new** profile, the 151 original reviewed records plus the
validated cumulative update initialize 160 professional records. Five new
headers and four accessories are added, and three existing housings enriched:

- A 4-1437290-1 retains all three existing mates.
- B 1473416-1: 6473423-1 (key conflict remains Unknown), 6473418-2.
- C 4-1437290-0: 6437288-1, 2-6437285-5, 2-6447232-3.
- Contacts 3-1447221-3, 3-1447221-4, 3-1447221-5 and cavity plug 4-1437284-3.

The exact evidence, conditional conductor/OD bands, seal arrangements and
unresolved gaps are documented in the included Pro8 evidence reports. No
separate loose seals are invented. The -5 contact's 0.35 mm² eligibility and
sealed-assembly qualification remain Unknown; B-specific cavity restrictions
and 6473423-1 key code remain unresolved. Hardware selection does not certify
fit. The current fit engine does not evaluate conditional/cavity-specific
bands; a quiet Problems panel is not proof that a combination is qualified.

## Existing library: review, do not reset

The program continues using the accepted `library-catalog-review-1.6.json`
development-profile file. Opening it does not apply the Pro8 update, replace
custom records or restore deleted records. Before editing, make a separate
backup of the library and project (Parts Library > Update Library > Library
storage and backup location). Keep the old application as a fallback.

1. Open an isolated project copy or an empty project. Open Parts Library.
2. Choose **Update Library > Review Pro8 connector and termination update**.
   This is the normal explicit import preview, not Restore Defaults. The same
   independent JSON is supplied in `reviewed-catalog/updates/` for offline
   import through Import CSV / Pack. Do not apply both copies unnecessarily.
3. Read each existing/incoming difference. New entries are selected by default;
   uncheck unwanted additions. Existing conflicts are unchecked, and locked
   entries cannot be replaced. Only select replacements after comparing the
   record and retaining your own edits. Prior B/C headers may differ only
   in the pack-version field; the preview labels this and you can keep them.
4. Apply the selected rows, then OK in Parts Library to persist the pending
   change (Cancel discards it). The existing automatic previous-file snapshot
   is written only when saving a changed library. Never import the older
   B/C full-record pack over the cumulative update: it lacks termination data.

## Short acceptance checklist

- Confirm title/About show CatalogReview1.13; normal startup and Restore Down
  still work. Use a project copy, not the production Pro8-S54 project.
- Cancel the Pro8 review once and confirm your library is unchanged; reopen
  the review, inspect conflicts/locked entries and apply only intended changes.
- Search exact Pro8 housing and accessory numbers. Inspect A/B/C's mate lists,
  datasheet links, Unknown -5 qualification, and the header key conflict.
  Assign one contact and one unused-cavity plug in a test project. Confirm the
  installed plug is one BOM piece (not 50,000) and no loose seal is invented.
  Save/reopen and inspect the same assignments and evidence.
- Run CR112-01–03 from the included CatalogReview1.12 checklist: cover choice
  and readable tabs; Automatic defaults and truthful length warning; Apply / Back
  / Cancel, persistence and Undo/Redo. Prior manual acceptance is not inferred.

## Delivery boundary

CatalogReview1.12 was blocked by Chrome with an unspecified dangerous-file
classification. That investigation remains unresolved. This preview is a new
substantive catalog-integrated application build, not the old archive renamed
or recompressed. Functional CI and ZIP integrity checks are not antivirus or
Chrome clearance. Leave browser and antivirus protections enabled; if the new
download is blocked, stop and report the exact warning. Do not override warnings,
disable protection or run the blocked file. No runtime networking or updater.
