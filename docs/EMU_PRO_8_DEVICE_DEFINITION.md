# ECUMaster EMU PRO 8 device definition

This is a **library foundation**, not a schematic placement feature. The
[version 1 definition](../resources/device-library/ecumaster-emu-pro-8-v1.json)
uses the stable device ID `ecumaster.emu-pro-8` and is built into the core
resource `:/device-library/ecumaster-emu-pro-8-v1.json`. There is no user
library import, project migration, picker entry, or automatic placement in
this batch.

## Source and review

[ECUMaster EMU PRO 8 Pinout v1.0](https://ecumaster.com/files/EMU_PRO/EMU_PRO_8_Pinout_v1.0.pdf),
revision **1.0, 2023-02-24** (p. 7), PDF SHA-256
`3478b243d33b7b301c78369b87c896867645b994dc5cc0fbbb23e085f2fe98fd`.
Page 1 specifies the harness-side AMP SUPERSEAL 1.0 housings. Pages 4–6
give the device-reference-to-function mapping. The pin **Name** values,
including their parenthetical qualifiers, were checked against the rendered
tables and the independent compact reference in master §39.78.

| Role | Exact TE Connectivity housing | Positions | Function source |
|---|---|---:|---|
| A | `4-1437290-1` | 34 | p. 4 |
| B | `1473416-1` | 26 | p. 5 |
| C | `4-1437290-0` | 34 | p. 6 |

The 94 entries describe ECUMaster device functions. They do not specify a
connector viewing direction, molded cavity marking, circuit label, or wire
assignment. The source's drawings and installation prose are not reproduced.
The TE catalog records remain independent and unchanged. Sharing a housing
part number does not make another project connector an ECU device member.

## Standalone JSON schema v1

- `schemaVersion` identifies this format, independently of `.tbh` and the
  professional-parts catalog. `definitionVersion` identifies the reviewable
  data release for a stable `id`; neither field is the PDF revision.
- `manufacturer` and `name` identify the device. `source` includes the title,
  HTTPS link, revision, ISO date, lowercase SHA-256 of the reviewed PDF, and
  one-based housing and revision page numbers. The URL is provenance only.
- `connectors` lists the explicit package roles. Each role is a unique uppercase
  A–Z letter, with an exact `housing.manufacturer` and `housing.partNumber`,
  a `positionCount`, a one-based `functionPage`, and `pins`.
- Each pin has an explicit integer `position` and manufacturer `baseFunction`.
  The device reference is role plus position, e.g. `A21`. Pin arrays are
  normalized to numerical order by `io::readDeviceDefinition`; array order
  is not a physical representation. Repeated **function names** can be valid
  (e.g. power ground); repeated **positions** in a role cannot.
- The QtCore reader rejects incomplete/duplicate positions, invalid source
  identity and unknown keys. The independent PRO 8 test oracle checks the
  factual mapping and exact housing roles; a generic parser cannot determine
  whether a structurally valid pin name was mis-transcribed. The reader has
  no network access and never changes the parts catalog or a project.

## Maintainer checks and next dependency

Build the existing release preset, then run
`ctest --preset release -R '^tst_devicedefinition$' --verbose` (or the full
`ctest --preset release`). The suite has a named row for every position,
validates provenance and the three exact housing references, exercises missing
and duplicate positions and semantic mutations, and checks the ordinary
housing catalog and an existing project save/reopen. No customer GUI test is
requested for this batch.

The dependent placement change must add a named device search result separate
from ordinary hardware and persist an instance ID, definition/source version,
role and Base Function separately from editable Circuit / User Label and
Wired to. That change owns the actual placement action, second-ECU behavior,
wired/custom protection, Undo/Redo, Save/Reopen, and one set of BOM quantities.
Requirements **043/089** and master §§39.24.4–5, 39.75, 39.78 govern that work.
Only when it is available and verified should the customer receive a Windows
application ZIP, a matching test-project ZIP, a numbered test sheet, and real
screenshots. Do not re-test the existing CatalogReview1.22 PRO 8 picker.
