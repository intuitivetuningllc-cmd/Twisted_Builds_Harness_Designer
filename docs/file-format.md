# `.tbh` file format

Current schema version: **7**. The extension and entry names are defined in
`src/core/io/FileFormat.h`.

A `.tbh` file is a zip container of UTF-8 JSON documents. JSON is written indented with object
keys sorted alphabetically, so the extracted documents diff cleanly in version control.

Saving is atomic: the file is written to a temporary file next to the target, then renamed.

## Entries

| Entry             | Content                                                     |
|-------------------|-------------------------------------------------------------|
| `manifest.json`   | Schema version and timestamps. Required.                    |
| `harness.json`    | Harness metadata and settings. Required.                    |
| `connectors.json` | Array of connectors (with pins). Optional, default `[]`.    |
| `wires.json`      | Array of wires. Optional, default `[]`.                     |
| `cables.json`     | Array of cables grouping wires (twisted / shielded). Optional, default `[]`. Schema 4. |
| `splices.json`    | Array of splices. Optional, default `[]`.                   |
| `freeEnds.json`   | Array of free ends (flying leads, eyelets...). Optional, default `[]`. |
| `layout.json`     | Layout: `{ "nodes": [...], "segments": [...], "notes": [...] }`. |
| `schematic.json`  | Schematic sheets and placements (positions, collapse, visible rows, sheet). |
| `library.json`    | Parts library entries this harness uses (embedded on save). |
| `bom.json`        | BOM rows added by hand (the rest of the BOM is generated).  |

Any other entry (for example from a newer version of the app) is kept byte-for-byte when
the file is re-saved.

## Conventions

- **Ids** are stable strings (UUIDs for new items). References always use ids.
- **Lengths** are millimeters, whatever the harness display unit. Keys end in `Mm`.
- **Optional strings** are written as `""` when empty.
- **Unknown keys** inside entity objects, `harness.json` and `settings` are preserved on save.
  Unknown keys inside wire ends, `gauge`, `position` and the top level of `layout.json` are not.
- Absent fields take their default. A field with the wrong JSON type is an error that names
  the location, e.g. `connectors[1].pins[0]: field "label" must be a string.`

## Validation on load

Loading fails with a message if:

- the zip, the manifest, or any JSON entry cannot be read;
- `schemaVersion` is missing, below 1, or newer than this build supports;
- ids are duplicated within a collection (pins: within their connector);
- a connector has fewer than 1 or more than 999 pins;
- a wire end, a wire `routeSegmentIds` entry, a layout node `refId` or a segment node
  reference points to something that does not exist, or a layout node `refId` does not
  match its type, or two layout nodes reference the same item;
- a segment connects a node to itself or has a negative length.

`wireTypeId` and `sleevingId` are library references and are not validated yet.

## `manifest.json`

```json
{
  "appVersion": "0.1.1",
  "buildChannel": "Test Build",
  "catalogRevision": "1.46",
  "createdAt": "2026-01-02T03:04:05.678Z",
  "modifiedAt": "2026-01-02T04:00:00.000Z",
  "schemaVersion": 7
}
```

`createdAt` is kept across saves. `modifiedAt` is set on every save. CatalogReview1.46 adds optional `catalogRevision` and `buildChannel` branding metadata; the reader continues to accept schema 1 through 7. The metadata does not alter the project, library, device definition or migration formats.

## `harness.json`

```json
{
  "author": "",
  "description": "",
  "name": "Untitled harness",
  "partNumber": "",
  "revision": "",
  "settings": {
    "lengthRoundingIncrementMm": 1,
    "packingFactor": 0.7,
    "serviceLoopPercent": 0,
    "sleevingDiameterMarginPercent": 10,
    "stripAllowanceMm": { "pin": 6, "ringTerminal": 8.5 },
    "twistTakeUpPercent": 5,
    "wasteFactorSleevingPercent": 5,
    "wasteFactorWirePercent": 5
  },
  "units": "in"
}
```

- `partNumber`: the harness part number, printed in the PDF title block. Added after schema 2
  without a version bump: it is optional (absent = `""`), and older builds keep it on save
  because unknown `harness.json` keys are preserved.
- `units`: `in` | `mm` | `cm` (display unit only; default `in` when absent).
- `twistTakeUpPercent` (schema 4, default 5): extra length for the twist of a built twisted
  cable's conductors, as a percentage of each conductor's run (an approximate default).
- `cutLengthAdderPercent` (optional, CatalogReview1.41): independent percentage of routed
  axial length. The new-project default is 20. An absent value retains the earlier
  calculation until the user adopts the allowance. Built twist applies to shared
  segments, purchasing waste applies once to the grouped quantities, and final cut
  overrides retain precedence.
- `calculatedLayTakeUp` (optional boolean): use documented/measured pair diameter and
  pitch, or the accepted concentric construction estimate for the applicable motion.
  Missing inputs retain the explicit shop estimate and report that fallback.
- `acceptedConstructionPlan` (optional project settings extension): fingerprint of the
  relevant harness and referenced library snapshot, mode, accepted run identities,
  segment IDs, modeled elements and positions in millimeters, layers and slots,
  pitch, direction, axial and ideal helical lengths, filler material/part/cut/trim,
  and run estimates and transitions. Optional `layMultiplier` and
  `layOverrideSource` record the accepted normal or documented override pitch.
  A fingerprint mismatch suppresses derived
  construction BOM quantities until recalculation. Filler is material only and has
  no electrical continuity or pin identity. CatalogReview1.43 adds optional
  `approvedFillerStock` (material, exact part number, insulated OD, end trim,
  optional available length and cost per metre, and source article snapshot),
  `allowMixedFiller` and `lockedFillerKey` to the accepted plan. Each filler
  element may carry `article` (catalog identity, ordering designation, gauge,
  insulation evidence, tolerance and measured stock reference) and
  `availableMm`. Missing extensions retain the legacy manual calculation.
  Catalog OD and tolerances stay in the article while measured stock overrides
  use the separate element OD. Purchasing and filler tables derive from the
  accepted plan without creating electrical entities or persistent BOM extras.
  Preferred stock approvals can also be saved in the local application profile.
- Optional `rotationDegrees` on schematic placements and layout connector nodes
  records the display orientation. Geometry, pin IDs and laid-out lengths remain
  independently stored.
- Optional wire `measuredOdMm` and `odMeasurementSource`, and cable
  `constructedOdMm` and `odMeasurementSource`, record a specifically sourced
  measured diameter for planning. Purchased cable uses the jacket diameter.
  Optional wire `minimumBendRadiusMm`, `constructionSeparationRequired` and
  `conductorMaterial` record declared construction and crimp constraints.
- Optional layout segment `primaryPassOverMm` and `primaryAssemblySequence`
  document the insertion path for sleeve selection. Connector
  `bootConditionalAcceptance` records the accepted article and specific housing,
  manufacturer and backshell scope. The BOM reevaluates that scope and geometry.

- `stripAllowanceMm` keys: `pin`, `splice`, `flyingLead`, `eyelet`, `ringTerminal`, `bare`.
  A missing key means 0 mm.

## `connectors.json`

```json
[
  {
    "backshellPartNumber": "",
    "description": "",
    "gender": "female",
    "id": "c-ecu",
    "label": "ECU-A",
    "manufacturer": "",
    "notes": "",
    "partNumber": "",
    "pins": [
      {
        "circuitText": "5V REF",
        "id": "ecu-p1",
        "isCavityPlug": false,
        "label": "A1",
        "notes": "",
        "plugPartNumber": "",
        "sealPartNumber": "",
        "terminalPartNumber": ""
      }
    ]
  }
]
```

- `gender`: `none` | `male` | `female`.
- `factory` (schema 3, optional, default `false`, written only when `true`): the connector is
  part of an existing (factory) harness: drawn dashed, not counted in the BOM except the
  terminals and seals of pins with non-factory wires, and left off pinouts unless such pins
  exist.
- `backshellPartNumber`, `strainReliefPartNumber` (schema 3, may be empty): the connector's
  backshell and the strain relief fitted at it (e.g. a zip tie or clamp on the backshell),
  counted in the BOM (strain relief with the layout ties).
- `bootPartNumber` and `bootCatalogRef` are optional connector metadata preserved in
  `Connector.extra`. Selecting a separate boot sets both fields. Removing it clears both.
  The housing retains its full `partNumber` and `catalogRef`, including any adapter suffix.
  Selecting an adapter alone does not add a boot to the BOM. Each explicitly selected
  boot on a non-factory connector counts once. If its identity or housing compatibility
  no longer resolves, the BOM flags a review line with the saved number in the description
  and leaves its orderable number empty. The project keeps the selection for review.
- Pin order in the array is the default schematic display order. On a standalone connector,
  pin `label` is free text. A placed device member uses its documented device pin reference
  (for example, `A2`) as the label. The reference identifies a schematic pin.
- `deviceMember` is an optional object on each connector placed as part of a device.
  Its `instanceId` is shared by just that device's members. It records the `role`,
  `definitionId`, `definitionVersion`, `sourceRevision`, `sourceUrl` and `functionPage`.
  Connector and pin IDs still hold all electrical and physical project references.
  The group has no separate BOM item. Copying members creates a new instance ID for
  the copied set. Showing the same connector on another sheet retains its identity.
- Each mapped pin stores optional `baseFunction` as the exact manufacturer text.
  This is independent of editable `circuitText` and connections in `wires.json`.
  Opening a file reads the saved membership and pin functions directly. The live catalog
  and bundled device definition can change without rewriting the saved functions.
  Both fields are additive in schema 5. Files saved before this feature load without
  device membership or Base Functions. No migration or device inference is needed.
- `isCavityPlug`: the cavity is fitted with a blind plug; `plugPartNumber` is that plug
  (schema 3). The BOM counts plugs from `plugPartNumber` and, if set, a seal from
  `sealPartNumber`.

## `wires.json`

```json
[
  {
    "baseColor": "RED",
    "circuitId": "C001",
    "endA": { "type": "pin", "connectorId": "c-ecu", "pinId": "ecu-p1" },
    "endB": { "type": "free", "freeEndId": "fe1" },
    "gauge": { "system": "awg", "value": 20 },
    "id": "w1",
    "lengthOverrideMm": 1234.5,
    "name": "5V REF",
    "routeSegmentIds": [],
    "stripeColor": "",
    "wireTypeId": ""
  }
]
```

- Wire end `type`: `pin` (`connectorId`, `pinId`), `splice` (`spliceId`) or `free`
  (`freeEndId`, an entry of `freeEnds.json`).
- `gauge.system`: `awg` | `mm2`.
- `stripeColor`: `""` means no stripe.
- `wireFamily` is an optional catalog construction name such as `M22759/18`. It persists
  when the wire has no exact article. `wireTypeId` references the selected article when one
  has been resolved. Projects embed the referenced catalog record and its dimensional evidence
  in `library.json`. Existing files and native wire types continue to use the same IDs.
- `lengthOverrideMm`: omitted when there is no manual override.
- `routeSegmentIds`: manual route override; empty means route automatically.
- `circuitId` (schema 3): the circuit number printed on cut lists and pinouts. New wires
  get `C` + the next number (three digits or more); it is free text and may be edited.
  Duplicates load fine and are reported in the Problems panel.
- `conductorKind`: written as `single` by schemas 1-3; no longer written, ignored on read.
- `factory` (schema 3, optional, default `false`, written only when `true`): the wire is part
  of an existing (factory) harness: drawn dashed, left out of the BOM, cut list and pinouts.
- `leadA` / `leadB` (schema 3, optional, default `auto`, written only when not `auto`):
  `left` | `right`, the lead of the splice or free end at that end the wire leaves from on
  the schematic (the item's own left/right). `auto`: a splice wire meets the dot, a free end
  wire the lead facing the wire's other end. Ignored on pin ends.

## `cables.json`

Schema 4. Each cable groups existing wires that run together: twisted, shielded, both, or a
bought multi-conductor cable. Every conductor stays an ordinary wire in `wires.json`, with
its own ends.

```json
[
  {
    "id": "cb1",
    "label": "CAN",
    "wireIds": ["w1", "w2"],
    "twisted": true,
    "layLengthMm": 25.4,
    "shieldWireId": "w3",
    "source": "built",
    "partNumber": "",
    "jacketOdMm": 4.2,
    "shieldPartNumber": "",
    "notes": ""
  }
]
```

- `wireIds`: the conductors, at least two, each once. A wire may be a conductor of several
  cables (for example two twisted pairs, each a cable, plus an overall shielded cable holding
  all four wires).
- `twisted`: default `true`. `layLengthMm` (optional): length of one full twist, printed only.
- `shieldWireId`: the shield (braid or foil) as a wire of its own, so each of its ends can go
  to a pin, splice, eyelet or bare end. `""` = not shielded. A shield wire belongs to one
  cable only and is never a conductor of any cable.
- `source`: `built` (loose wires twisted / shielded by the builder) | `bought` (a ready-made
  cable). `partNumber` and `jacketOdMm` (optional, outer diameter) describe a bought cable;
  `shieldPartNumber` the braid or foil of a built one.
- Loading refuses a cable with fewer than two wires, a missing or repeated wire, or a shield
  that breaks the rules above. Deleting a wire removes it from its cables; a cable left with
  fewer than two conductors is deleted.

## `splices.json`

```json
[ { "id": "sp1", "label": "S1", "partNumber": "" } ]
```

- `symbol` (schema 3, optional, default `none`, written only when set): `ground` |
  `chassisGround` | `power`, drawn on the schematic only so a ground or supply point stands
  out. The splice itself (layout, BOM) does not change. Unknown values are refused.

## `freeEnds.json`

A wire end that is not on a connector or splice. Placed on the schematic on its own; one or
more wires end on it.

```json
[ { "id": "fe1", "kind": "ringTerminal", "label": "GND", "terminalPartNumber": "RING-M6" } ]
```

- `kind`: `flyingLead` | `eyelet` | `ringTerminal` | `bare` | `cut` (schema 3: where a wire
  was cut, e.g. a factory wire cut to splice in an add-on; never counted in the BOM).
- `symbol` (schema 3, optional): as on splices. With `power` the `label` names the supply,
  e.g. `"12V+"`.
- `pairedCutId` (schema 3, optional, `cut` ends only, written only when set): id of the other
  cut end of the same cut (both ends share one layout point). Must name an existing free end.
  Absent for cuts made before v0.1.1's pairing; such cut ends are joined by hand.

## `layout.json`

```json
{
  "nodes": [
    { "id": "n1", "position": { "x": 0, "y": 0 }, "refId": "c-ecu", "type": "connector" }
  ],
  "segments": [
    {
      "id": "seg1", "label": "", "lengthMm": 250, "nodeA": "n1", "nodeB": "n2",
      "sleevingCoverage": "full", "sleevingId": "", "bend": { "x": 0.5, "y": 0.25 }
    }
  ],
  "accessories": [
    {
      "coverLengthMm": 38.1, "coverSleevingId": "seed-hs2-3-8", "id": "acc1", "kind": "label",
      "notes": "", "offsetMm": 50.8, "partNumber": "LBL-1", "segmentId": "seg1", "text": "ECU-A"
    }
  ],
  "notes": [
    { "id": "note1", "position": { "x": -40, "y": 120 }, "text": "Signal is blue, not yellow" }
  ]
}
```

- Node `type`: `connector` | `branch` | `splice` | `flyingLead` | `eyelet`. `refId` is the
  connector id (`connector`), splice id (`splice`), or free end id (`flyingLead`, `eyelet`;
  eyelet is also used for ring terminals). `branch`
  nodes have no reference. Any node may have an empty `refId` (unassigned).
- `sharedRefIds` (optional, `splice`, `flyingLead` and `eyelet` nodes only): further splice
  or free end ids at the same point in the loom as the node's own `refId`: splices side by
  side (the same distance from a connector), or the two cut ends of a cut wire. Written only
  when non-empty. The node must have a non-empty `refId`. Files written before v0.1.1 name
  this list `sharedSpliceIds` (splice ids only); it is still read.
- At most one node may reference the same item (through `refId` or `sharedSpliceIds`).
- `position` is for drawing only. `lengthMm` is the entered branch length and is
  authoritative.
- `sleevingCoverage`: only `full` in schema 1.
- `protectionLayers` (schema 5): ordered inside to outside over the existing primary
  `sleevingId`. Each entry owns a stable `id`, `sleevingId`, `offsetMm`, and optional
  `lengthMm`. Omit length for whole-branch coverage. `fromNodeB` changes the measuring
  endpoint. `sizing` is `automatic`, `manual`, or `locked`. Optional measurements
  `measuredUnderlayMm` and `installationClearanceMm` are diameters. `visible` controls
  the drawing. `notes` are free text. Locks can retain the last evaluated OD and fit.
  `protectionLocked` on the segment locks sizing across its layers. Schema 4 and older
  keep their existing primary sleeves and dimensions when opened in this preview.
- Schema 6 adds an optional `cutLengthOverrideMm` plus its required `cutLengthReason`
  to protection layers. The override changes their BOM material quantity before waste.
  The installed coverage, branch length and fit geometry remain the values above.
  `lockedMinimumUnderlayMm` retains the low end of the sizing baseline where available.
- `addOnSleeving` (optional, default `false`, written only when `true`): on a segment that
  carries only factory wires, the sleeving is added by this build (e.g. over a cut and splice
  into the factory harness) and counts in the BOM. Without it such a segment's sleeving is
  taken to be the factory harness's own and left out. Older versions keep the key unread.
- `bend` (optional, drawing only): the segment is drawn as a quadratic Bezier curve whose
  control point is `A + x * (B - A) + y * n`, where A and B are the positions of `nodeA`
  and `nodeB` and `n = (-(B - A).y, (B - A).x)` (B - A turned 90 degrees). Being relative
  to the ends, the curve follows when the nodes move. Absent = straight. `{ "x": 0.5,
  "y": 0 }` is also straight. It does not affect `lengthMm`.
- `notes` (optional): free text on the layout canvas: `{ "id", "text", "position" }`.
  `position` is the top left of the text; drawing only. Note ids are unique across
  `layout.json` and `schematic.json`.
- `bend` and `notes` (here and in `schematic.json`) were added without a `schemaVersion`
  change: files without them load as before.
- `accessories` (schema 3): things fitted along the loom and counted in the BOM. `kind`:
  `label` (an identification label; `text` is what is printed on it, `coverSleevingId` +
  `coverLengthMm` an optional protective cover such as clear heat shrink, counted in the
  sleeving totals) or `tie` (zip tie / strain relief; no cover). Each sits on `segmentId`,
  `offsetMm` from the segment's `nodeA` along its entered length. `partNumber`, `notes` free
  text. The segment must exist.

## `schematic.json`

Presentation only: where items sit on the schematic canvas.

```json
{
  "placements": {
    "c-ecu":   { "collapsed": false, "maxVisibleRows": 40, "x": 0, "y": 0 },
    "sp1":     { "collapsed": false, "maxVisibleRows": 0, "x": 420, "y": 160 },
    "fe1":     { "collapsed": false, "maxVisibleRows": 0, "x": 700, "y": 80 },
    "w4":      { "collapsed": false, "maxVisibleRows": 0, "x": 520, "y": 0 }
  }
}
```

- Keys are connector, splice or free end ids.
- A key that is a wire id holds a dragged wire route: `x` is the scene x of the wire's
  vertical run (`y`, `collapsed` and `maxVisibleRows` are unused). Wires without one route
  their vertical run halfway between the ends. Older versions drop these entries on load,
  so the file stays readable; no `schemaVersion` change.
- `maxVisibleRows`: connector rows shown before the box scrolls; `0` shows all rows.
- `sheets` (optional): the schematic's sheets (pages), in order:
  `[ { "id": "sheet1", "name": "Engine" }, { "id": "k3f9", "name": "" } ]`. An empty
  `name` displays as "Sheet N" by position. Missing or empty means one sheet with id
  `sheet1`. Sheet ids must be unique. Each sheet has its own canvas coordinates.
- `sheet` (optional, on connector, splice and free end placements and on schematic notes):
  the id of the sheet the item is on. Missing, empty or an id that names no sheet means the
  first sheet (unknown ids are cleared on load). Wire route placements have none: a wire is
  drawn on the sheets of its ends, and as a lead to an off-sheet tag where they differ.
- `alsoOn` (optional, on connector, splice and free end placements): further sheets the
  same item is shown on, with its position on each: `{ "k3f9": { "x": 0, "y": 40 } }`. The
  item stays one item (one connector or splice in the layout and BOM); `x`/`y`/`sheet` are
  its home sheet. Entries naming no sheet, or the home sheet, are dropped on load.
- A key `<wire id>#sheet` holds the sheets a wire is shown on: `sheet` (the one it was
  drawn on) plus `alsoOn` keys for further sheets (their `x`/`y` are unused). It stays one
  wire. It is drawn in full on each of those sheets that shows both its ends; without any,
  on the first sheet (in order) showing both; else as a lead to an off-sheet tag at each
  end. Dropped on load when the wire or its `sheet` is gone.
- A dragged wire route (key = wire id) is kept per sheet the same way: `x` on its `sheet`,
  `alsoOn` for the others. Schema 5 adds a `bendModes` object keyed by sheet ID. A
  value of `point` uses both coordinates as a waypoint, `auto` resets the route to
  automatic, and a missing entry preserves the legacy vertical-run coordinate.
  Schema 6 adds an optional `additionalBends` object keyed by sheet ID, with arrays
  of further ordered `{"x": ..., "y": ...}` waypoints after the first position.
- Connector `schematicPinsLeft` and `schematicReverseRows`, and wire `schematicRouteStyle`
  (`45`, `90`, `direct`, or the legacy default), change drawing presentation only.
- `sheets`, `sheet`, `alsoOn` and `#sheet` keys were added without a `schemaVersion` change: older files load as one
  sheet, and older versions keep the keys but draw every sheet on one canvas.
- `layoutFirstConnectorIds` (optional schematic metadata): logical connector IDs created by
  direct layout placement. A listed connector without a schematic placement is intentionally
  unplaced on the schematic. Its ID, pins, layout node and purchasing identity remain in the
  project. Adding a schematic placement reuses that connector; undo restores the unplaced state.
  The optional field does not change the file schema. Legacy connectors with no coordinates
  retain their existing first-sheet auto-placement behavior.
- `notes` (optional): free text on the schematic canvas, same shape as the layout notes:
  `[ { "id": "note2", "position": { "x": 500, "y": -80 }, "text": "Check ECU pinout" } ]`.
- `frame` (schema 3, optional, schematic notes only): `{ "width": 320, "height": 200 }`
  makes the note an outline, e.g. around the connectors of one assembly: a dashed box of
  that size from `position`, with `text` as its title (may be empty). Both sizes must be
  greater than zero. Older versions keep the key and draw the title as a plain note.
- Items without a placement are laid out automatically when the file is opened.
- Placements whose item no longer exists are dropped on load.

## `library.json`

The wire types, sleeving and connector parts the harness references, copied from the user's parts library
on every save so the file opens the same on another machine. The same format is used for
the per-user library file (`library.json` in the app data folder).

```json
{
  "sleevings": [
    {
      "approximate": true, "family": "PET expandable braid", "id": "seed-pet-1-4",
      "innerDiameterMm": 6.4, "kind": "braided", "sizeLabel": "1/4 in"
    },
    {
      "approximate": true, "family": "Heat shrink 2:1", "id": "seed-hs2-1-4",
      "innerDiameterMm": 6.4, "kind": "heatShrink", "recoveredDiameterMm": 3.2, "sizeLabel": "1/4 in"
    }
  ],
  "wireTypes": [
    {
      "approximate": true, "id": "seed-gxl", "name": "GXL",
      "outerDiameters": [ { "gauge": { "system": "awg", "value": 18 }, "odMm": 2.06 } ]
    }
  ]
}
```

- Wires reference a wire type by `wireTypeId`; segments reference sleeving by `sleevingId`.
- `kind`: `braided` | `splitLoom` | `heatShrink` | `other`. `recoveredDiameterMm` is only
  meaningful for heat shrink and is omitted otherwise.
- `approximate: true` marks shipped seed values the user has not verified; the app labels
  them as approximate.
- When opening, the user's own library wins for ids present in both; embedded entries fill
  in ids the user's library lacks.

### Connector parts (`connectorParts`, `pinParts`; v0.1.1)

```json
{
  "connectorParts": [
    {
      "approximate": true, "cavityLabels": ["1", "2"], "description": "2-way receptacle",
      "family": "Deutsch DT", "gender": "male", "manufacturer": "Deutsch",
      "partNumber": "DT04-2P", "plugs": ["114017"], "seals": [], "terminals": ["0460-202-16141"]
    }
  ],
  "pinParts": [
    {
      "approximate": true, "description": "Size 16 pin", "insulationMaxMm": 3.0,
      "insulationMinMm": 1.35, "kind": "terminal", "manufacturer": "Deutsch",
      "partNumber": "0460-202-16141",
      "wireMax": { "system": "awg", "value": 14 }, "wireMin": { "system": "awg", "value": 16 }
    }
  ]
}
```

(Example values for the format only, not verified part data.)

- Connector parts are identified by `partNumber`, unique per list; pin parts by `kind`
  (`terminal` | `seal` | `plug`) plus `partNumber`. Connectors and pins refer to them by the
  part numbers they store (`partNumber`, `terminalPartNumber`, `sealPartNumber`,
  `plugPartNumber`, free end `terminalPartNumber`); those are what is embedded on save.
- `cavityLabels`: one per cavity, in order. `terminals` / `seals` / `plugs`: part numbers made
  for this housing.
- `wireMin` / `wireMax`: conductor sizes the terminal takes (AWG or mm2, compared by
  cross-section; either order). `insulationMinMm` / `insulationMaxMm`: insulation outer
  diameter range. Each is omitted when not specified.
- Older readers ignore these keys; files using them are schema 3.

## `bom.json`

Only the rows the user adds by hand are stored; wire, sleeving and part lines are generated
from the model every time.

```json
{
  "extras": [
    { "description": "Cloth tape, 19 mm", "id": "x1", "notes": "", "partNumber": "TAPE-19",
      "quantity": 2.5, "unit": "roll" }
  ]
}
```

## Schema changes

Bump `kSchemaVersion` and add a `migrate_vN_to_vN+1` step to `src/core/io/Migrations.cpp`
for every change older readers cannot handle. Files with a newer schema than the build
supports are refused, never silently downgraded.

### History

- **2**: free ends became entities in `freeEnds.json`. In schema 1 a wire end held the free
  end itself (`{ "type": "free", "kind", "label", "terminalPartNumber" }`), and its schematic
  placement and layout node used the key `<wireId>/a` or `<wireId>/b`. The 1 to 2 migration
  gives each such end an id, moves it to `freeEnds.json`, and rewrites the wire end, the
  placement key and the layout `refId`.
- **3** (v0.1.1): pins gained `plugPartNumber`. Schema 2 files kept a cavity plug's part
  number in `sealPartNumber`; the 2 to 3 migration moves it to `plugPartNumber` on pins with
  `isCavityPlug` and clears the seal. Wires gained `circuitId`; the migration numbers
  wires without one C001, C002, ... in file order. Other v0.1.1 schema additions also go in
  schema 3: `factory` on connectors and wires, the `cut` free end kind, wire
  `leadA`/`leadB`, splice and free end `symbol`, cut end `pairedCutId` and schematic note `frame` (no migration;
  absent means not factory, `auto` leads, no symbol and a plain note).
- **4** (v0.1.1): `cables.json` (twisted / shielded cables). Nothing to migrate; the bump
  keeps older versions, which would carry `cables.json` along unread, from editing its wires
  away. Wires no longer write `conductorKind`.

### Boot catalog (`bootParts`)

The per-user library can contain an optional `bootParts` array. Boot identity is the
trimmed manufacturer and orderable part number, matched case-insensitively. Each item
has `kind`, `manufacturer`, `partNumber`, `family`, `description`, `material`, and
`adhesive`. Optional `minTemperatureC` and `maxTemperatureC` are in °C, and
`lengthMm`, `widthMm`, and `heightMm` describe the overall envelope in millimeters.
`datasheets` holds URLs or drawing references. `compatibleConnectors` lists connector
housing part numbers. `verified` defaults to false and requires a reference when true.
It records the catalog editor's verification against that reference.

`openings` is an ordered array. Each entry has a distinct drawing `label` and optional
`expandedIdMm` and `recoveredIdMm`. Known dimensions are positive and a recovered ID
cannot exceed the expanded ID. Straight, angled, and inline boots have two openings.
T and Y breakouts have three, and multi-leg breakouts have four or more.

The separate geometry library `bootParts` defaults to empty. The connector selector
uses documented `connector-boot` entries from `catalogParts` and embeds the chosen
entry in the project. A trusted straight, 45° or 90° boot record must name the
full housing part number in `compatibleConnectors` and cite a manufacturer source
that covers this pairing if the source lists supported fields.
The maker defaults to the boot maker unless
`details.compatibleConnectorManufacturer` explicitly identifies the housing maker.
Family, appearance and diameter alone cannot establish a pairing. This choice covers
the product pairing only. Installed diameter and routing clearance need separate checks.
Projects without these optional fields continue to open with no boot selected.

## Parts CSV import (Parts Library > Import Parts CSV...)

Parts CSV adds catalog entries to the user's library (`src/core/io/PartsCsv.h`).
One row per part; the first line names the columns, in
any order (case and anything in parentheses ignored; unknown columns ignored). Comma or
semicolon separated, quotes allowed, UTF-8. *Save CSV Template...* writes an example.

| Column | Used for | Value |
|---|---|---|
| Type | all (required) | `housing`, `terminal`, `seal`, `plug`, or `boot` |
| Part number | all (required) | boot rows replace a matching manufacturer and part number; other rows use the existing part number and kind rules |
| Manufacturer, Description | all | text |
| Family | housings and boots | product family text |
| Contacts | housings | `male`/`pins`, `female`/`sockets` or `none` |
| Cavities | housings (required) | label pattern: `1-12`, `A1-A8, B1-B8` |
| Terminals, Seals, Plugs | housings | part numbers separated by `;` or `,` |
| Wire from, Wire to | terminals | `20 AWG`, `0.5 mm2`; no unit = AWG |
| Insulation min, Insulation max | terminals, seals | outer diameter in mm |

Rows with a field problem are skipped and listed by line number. An unclosed quoted field
rejects the entire CSV and reports the starting line of its record. Imported connector and cavity
parts are treated as user data.

### Boots in Parts CSV

Use a row with `Type` set to `boot`. Both **Manufacturer** and **Part number** are
required. **Export Boots CSV...** produces a file that can be imported with the same
headers and includes all boot rows regardless of the active filters.

| Column | Value |
|---|---|
| Boot kind | `straight`, `45-degree`, `90-degree`, `t-breakout`, `y-breakout`, `multi-leg`, or `inline-transition` |
| Material, Adhesive type | text |
| Minimum temperature (C), Maximum temperature (C) | signed numbers or blank |
| Overall length (mm), Overall width (mm), Overall height (mm) | positive numbers or blank |
| Datasheets, Compatible connectors | JSON string arrays in single spreadsheet cells, e.g. `["Drawing A"]` |
| Openings | JSON array in one spreadsheet cell, e.g. `[{"label":"A"},{"label":"B"}]`. Add numeric `expandedIdMm` and `recoveredIdMm` when known. |
| Verified | `true` or `false`; blank means unverified. A true value needs a datasheet or drawing reference. |

Use a decimal point for measurements. When generating CSV directly, quote cells containing
JSON arrays and double the quotes inside them. A spreadsheet's CSV export handles this
escaping. JSON persistence preserves additional boot and opening fields. CSV transfers the
documented catalog fields and opening records.

## Device definition library (standalone schema v1)

See the [EMU PRO 8 device definition contract](EMU_PRO_8_DEVICE_DEFINITION.md)
for the separate versioned asset. It adds no `.tbh` fields and is not a
professional catalog pack or a saved device instance.

## Professional catalog version 1

The professional catalog adds optional `catalogParts` and `catalogVersions` arrays to
the library JSON. The catalog schema has its own version, independent of the
`.tbh` container schema. Existing wire-type, sleeving, connector, contact and boot
records keep their native IDs and JSON arrays. The Catalog Preview writes
`library-stage-2a.json` in the preview app-data folder. Until that file exists, it
reads the Boot Library Preview's `library.json` as a starting point. Saves and the
connector seeding path target the new file. Older builds can drop unknown fields when
rewriting a catalog, so leave each preview's file in its original role.

The **Catalog** tab generates blank CSV templates, field definitions and AI research
instructions from `src/core/io/CatalogCsv.cpp`. Use the master template or a category
template with the same contract. One record represents an exact manufacturer and
orderable part number within a category and type. Keep these identifiers as text,
including leading zeros. In Excel, use the text/CSV import wizard and set identifier
columns to **Text**. Opening a CSV directly in a spreadsheet may convert identifiers
or interpret imported text as formulas. Use text import for files you did not create.
UTF-8, quoted multiline cells, escaped quotes and JSON cells are supported. Columns
can be reordered. A blank template imports zero rows.

Native rows in universal exports capture a complete **Native record JSON** object.
Their existing IDs or part numbers remain authoritative. Existing native editors
and the legacy Parts CSV reader still apply to earlier designs. Professional records
can be edited in the Catalog tab. They are available for future part assignment work.

An unbalanced or misplaced quote, invalid UTF-8, or an unknown or duplicate header
rejects the file. Field errors produce skipped rows with diagnostics. New rows can be
selected in the preview. Conflicts require explicit replacement, and locked records
keep their existing values. Identical records are duplicates. External claims of
**Reviewed** are downgraded on application to **Source-backed**. A user can review
technical evidence in the catalog editor and then mark the record reviewed.
Different values for the same identity within one universal CSV are skipped until
the file is corrected.

Use `Source records JSON` for multiple source documents and revisions. Fields cover
document number, revision, dates, status, original/current/alternate links and the
page or table used. Source links open only on an explicit click and accept HTTP or
HTTPS. Service range, installation temperature, and measured thermal evidence are
independent. Thermal tests store a signed delta and test conditions relative to the
unprotected specimen. They leave the material service limit unchanged.

An offline catalog pack is a JSON file with `catalogPackVersion` and
`catalogParts`. Load it through **Import CSV / Pack**. The preview uses the same
identity and conflict rules as CSV. Accepted records retain the pack version, and the
library records which pack versions supplied accepted changes. The bundled Nomex and
TE Connectivity files under `resources/catalog/` are available through **Catalog Packs**.
The TE pack distinguishes values from the exact product page and linked drawings.
Review the drawing before using the recorded dimensions for an installation.

### Catalog parts in existing selectors

Sleeving uses documented application minimum and maximum bundle diameter where
available. Heat shrink uses the supplied expanded ID and recovered ID separately.
An incomplete fit range can be assigned manually and shows unknown fit. Source
dimensions stay at full precision in CSV, JSON, and calculations.

Wire records with `details.gauge` and `details.insulatedOdMm` appear in the
wire type selector. Professional housings require an explicit `cavities` array.
Contacts, seals, and plugs also appear in their existing cavity selectors if the
part number is unambiguous. Ring terminals are available on ring and eyelet
ends. Bought cable choices use the catalog jacket OD and
respect the known conductor count. Existing selectors that store a bare part
number keep legacy entries on a collision. Competing manufacturer part numbers
stay catalog-only until the harness format can distinguish those identities.
Select **Duplicate** to change the manufacturer or part number on a professional
record. Used records are embedded with the existing harness library entries.

### Integrated workspace drawing locations (CatalogReview1.5)

`settings.workspaceGridOrigin` stores the Layout origin (`x`, `y` scene drawing
units); each `schematic.sheets[]` entry has its own `workspaceGridOrigin`. Both
default to (-250, -250). A legacy 1.4 `drawingZones` frame contributes its old
top-left origin when an explicit origin is absent; old overlay metadata is
preserved but no longer rendered as a separately sized frame. No object moves.
Initial workspace is 16 columns A–P and 10 rows 0–9; square pitch is 250 mm
in metric and 152.4 mm in imperial. The visible grid automatically grows in
whole cells to include all drawing contents. Extent is derived, not an address
constraint; adding objects never moves the origin. Left-of-origin columns use
-A, -B, etc.; rows above the origin use -1, -2, etc. Negative locations use
explicit column/row wording. Changing display units intentionally changes the
pitch and recomputes addresses, not entered physical lengths, routes or BOM.
Screen rulers and reserved corner key follow the workspace; PDF uses the same
origin, pitch, extent and axis labels. A Problems entry references its actual
sheet or layout branch/location, and clicks navigate to the affected endpoint,
route or layer, not an unavailable layout item. Schema 7 is retained because
this is optional presentation metadata; older builds do not render the new grid.
`settings.schematicWireClearance` is a visual-only obstacle margin (default 18
drawing units, adjustable 4–60). Endpoint leads may cross their own clearance
envelope only perpendicularly; other obstacles remain excluded. Parallel
automatic routes use additional bounded clearance where feasible. Manual bend
points and the actual electrical connections/physical lengths are unchanged.

### Tape and wrap layers (schema 7)

In the Branch Layer Manager, choose a professional Tape / Wrap record in the
additional protection-layer part selector. The layer stores the same stable
catalog reference and installed coverage as other layers plus
`tapeOverlapPercent` (0 to less than 100), `tapeStartTurns` and `tapeEndTurns`
(additional anchor turns at the measured-from and opposite ends). These are
installation choices, not assumed manufacturer requirements. The actual record
is embedded in the harness library. The ideal, unstretched cylindrical helical
length before waste is `coverage / pitch * hypot(pi * OD, pitch)`, where
`pitch = width * (1 - overlap / 100)`, plus the extra end turns. Different
local protection intervals are evaluated separately. Roll count is rounded up
after the project waste factor or explicit `tapeWastePercent` override, only if
a source-backed roll length is known. `tapeClockwise` records the wrap direction
as viewed from the measured-from endpoint (direction does not alter quantity).
The outer diameter is a conservative estimate based on whole overlap plies and
typical tape thickness, not a measured installation dimension. Invalid or
unavailable width/OD evidence yields an unresolved BOM quantity (not an
invented value); a measured manual cut quantity with reason can be recorded.
Review stretch, cable shape, temperature and application-specific wrap practice.
Older readers reject schema 7 rather than undercounting the tape as straight
sleeving. Existing schema 1–6 projects open with their quantities unchanged.

### Label sizing

Existing label/accessory records remain compatible. The opt-in **Size Label / Clear
Cover** dialog stores a `labelSizing` object on the accessory with measured legend
length/text, finished label length, optional measured maximum OD on the label and
minimum OD at cover ends,
maximum radial build including overlap, insertion clearance and design temperature.
Default lengths are 1.25 times measured legend length and 1.25 times finished
label length respectively. Explicit lengths are editable. The cover is centered at
the accessory distance and must stay within the branch. The selector ranks exact
clear shrink records by checks on local OD, documented expanded/recovered ID,
insertion clearance and service range; selection remains explicit. A maximum
measurement does not establish the minimum OD at the ends. The BOM uses documented
axial change only for opt-in sized covers; legacy cover lengths remain unchanged.
Problems reports changed text, unsuitable or unknown cover fit and coverage.

### Local clamp and boot diameter review; evidence sheets

For a placed tie or strain relief, **Review Clamp Size** compares the local
outer protection OD at the accessory offset to documented clamp application
ranges. Only explicit selection changes the assigned part; the exact catalog
reference is embedded. Mounting fastener, footprint, temperature and load
requirements are not inferred from OD. Problems flags mismatches and unknowns
after later edits. Physical Face / Compatible Parts on a connector compares the
endpoint OD when there is exactly one connected layout branch. A boot can only
be checked when its source documents the bundle-side opening and dimensions:
`details.bundleOpeningLabel` maps to an exact `openings[].label`. A range check
does not confirm housing, insertion path, or breakout installation. No boot
assignment or substitution takes place in this dialog.

Build Package PDF (when additional protection or opt-in sized labels exist)
prints protection quantities, source-qualified material service ranges, signed
measured reductions, test conditions and source references in separate evidence
sheets. Unknowns remain explicit; tests cannot be combined additively and the
report does not predict conductor temperature or validate an installation.

### Offline library recovery and future updates

The preview app retains the same Stage 2A profile outside the executable folder.
`library-stage-2a.json` is the active library; before replacing a valid changed
file, the app atomically stores its exact previous contents in
`library-stage-2a.previous.json`. Invalid input is never automatically overwritten.
The Update Library menu lists both locations and supports review of missing
bundled catalog records and offline CSV/JSON packs. Review conflicts explicitly;
new previews do not rewrite deliberate deletions, locks or custom records.
Close all app instances before backing up or restoring these files, keep a
separate dated copy first, and never replace the active file with an unreadable
snapshot. Keep project files outside the extracted application folder. Existing
projects and libraries need not be moved by the application. The portable
preview has build commit and preview-name markers; this is an offline foundation,
not an installer or automatic downloader. A future updater should verify a
signed release manifest, stage a separate directory, validate binaries and data
schema compatibility, and offer rollback only after explicit user approval.


### CatalogReview1.6 clean preview baseline

The optional catalog schema-1 fields `cavityCount` (integer 1–999) and
`keyCode` (manufacturer's exact code; `unlettered` for an ordering table
without a lettered key) are additive; they do not change the harness schema.
If `cavities` is present, its nonempty list must have the documented count.
No default designation is inferred. Count-only source-backed housings are
projected as logical slots in the normal housing selector, explicitly marked
with `cavityLabelsUnverified`; selection requires confirmation. These are
not manufacturer cavity markings, and no physical face is generated.
Existing pins retain labels when resizing count-only housings. The connector
extra flag persists with a project. The exact catalog snapshot is retained.
A manufacturer's drawing is still required for physical layout, keying and pin
markings.

The development profile uses `library-catalog-review-1.6.json` and
`library-catalog-review-1.6.previous.json`, with no fallback to older preview
library files. First initialization persists only the reviewed baseline.
Subsequent launches load the saved file; deliberate custom edits/deletions
are not reversed. Restore Defaults explicitly replaces this preview file
only after confirmation and normal Parts Library OK/save. Older profiles are
untouched; this bounded preview reset is not a production migration policy.
The portable artifact includes a schema-generated reviewed CSV that the
packaged executable validates by importing and re-exporting it.


### CatalogReview1.7 workspace and catalog presentation

The workspace has an initial minimum of 26 columns A–Z and 26 rows 0–25.
Pitch is unchanged (250 mm metric, 152.4 mm imperial). Bounds are derived
from the persisted origin and visible content; valid larger legacy frame
metadata supplies a minimum bound, not a separate overlay. Larger content
extent is preserved and negative/AA+ addresses remain stable. No harness
schema migration or physical-dimension change is required. The print and
screen grid share the same bounds; PDF axis and key margins are enlarged.

The accepted 1.6 user library path remains in use. 1.7 supplies one exact-P/N
DTM04-12PD evidence refinement: the untouched 1.6 record is atomically enriched
with the exact product page and documented row count/key information. Locked,
edited or deliberately deleted records are never restored or overwritten.
The base pack version remains unchanged, with the record's evidence review
revision in details/source metadata. Physical cavity labels and face remain
unavailable. Images are original offline recognition illustrations generated
in app code, or an exact drawing-derived face for an already documented
physicalFaces record. Images do not add fields or imply compatibility.
### CatalogReview1.9 exact selector assignments (schema unchanged)

Explicit connector/header catalog selection records the existing stable
`catalogRef` and the record's `catalogType` in the connector's preserved
extra metadata. Count-only schematic positions retain
`cavityLabelsUnverified`. Manual identity changes clear the stale catalog
reference/type; older connectors without these keys continue to load.
The referenced raw catalog record is embedded on save, including exact
header source/type and mate metadata. Ambiguous P/N targets are withheld
from the shared selector rather than changing existing saved assignments.

Label/tie selection uses the existing accessory `partNumber` and
`extra.catalogRef`, keeping text, placement, cover, measurements and
notes intact. Older manual-entry assignments remain supported. A cable
tie's package quantity does not alter its one-piece BOM count. No new
required fields or format version.

### CatalogReview1.10 selection and label-sizing metadata (schema unchanged)

An explicitly selected backshell retains `extra.backshellCatalogRef` in
the connector, independently of its housing reference and P/N. The exact
catalog record is embedded on save; manual P/N changes clear the stale
reference, and housing changes do not remove the installed accessory.

`settings.extra.labelSizingDefaults` optionally records `labelMultiplier`
and `coverMultiplier` (both default to 1.25). A label's existing
`extra.labelSizing` object preserves its physical `legendMm`, `labelMm`,
and fitting metadata; optional `coverMm` is the desired finished length
even if no cover is selected. Explicit `labelMode` and `coverMode` are
`automatic` or `manual`; optional `labelMultiplier` and `coverMultiplier`
are per-label overrides, otherwise the project defaults apply. Existing
positive saved lengths without a known mode are conservatively manual.
The normal `coverLengthMm` remains the installed length for an assigned
cover and drives existing BOM/cut calculations. No separate cover material
is invented for an unassigned cover. These optional keys do not change the
schema version or data/library profile; earlier previews may ignore the
new intent metadata, so keep a separate copy when editing with an older
version.

### CatalogReview1.11 multiline label wording and font suggestion (schema unchanged)

Existing accessory `text` remains the authoritative literal JSON string.
New edits normalize CRLF/CR and Unicode line/paragraph separators to LF;
hard line breaks, blank/trailing lines, spaces and tabs are retained.
No editor-width wrapping or extra saved wording property is introduced.

Optional keys in `extra.labelSizing`: `fontFamily` (requested, default Arial),
`fontPointSize` (default 12), `printedSource` (`font` or `measured`),
`resolvedFontFamily`, `fontGlyphFamilies` (the resolved font used for the
estimate, with no silent per-glyph font merging), `fontLayoutPolicy`
(`hard-lines-720dpi-tabs4-v1`), `suggestedWidthMm` and
`suggestedHeightMm` (available font estimates), optional
`manualLegendMm` (retained measured/manual input). Existing `legendText`
is the exact accepted wording basis; `legendMm` is the accepted effective
printed length, independent of the two finished-length modes. Old saved
lengths without a source mode remain measured/manual. Reopening only
proposes a new draft when the basis differs; the stored dimensions remain
until explicit application. Unavailable glyphs/empty wording cannot
produce a usable font estimate.

Cover length remains stored in the normal `coverLengthMm`; only its duplicate
sidebar input is removed. On explicit detach/reselect, previously unsized
legacy labels may retain `extra.detachedCoverLengthMm` without opting into
sizing/axial correction; sized labels retain desired `coverMm`.
No harness schema migration or catalog/library path change. Older previews
may ignore the font/measurement metadata or flatten wording if edited there;
keep separate backup copies before falling back.

### CatalogReview1.12 label dialog (schema unchanged)

First-time sizing without a saved fixed length retains Automatic defaults;
explicit automatic/manual modes and existing legacy lengths are unchanged.
Previously unsized, explicitly detached legacy covers use the existing
`extra.detachedCoverLengthMm` as a retained fixed length in the sizing
state, not a new unsized cover. No new required fields, length conversion,
numerical tolerance, library or file-format version change.


### CatalogReview1.15 optional label fit/placement metadata

The existing schema remains backward compatible. The `offsetMm` on a label is
always its entered segment center offset from node A; old files retain it
unchanged. Optional `extra.labelAnchor` contains `mode` = `connector-edge`,
`connectorId`, `nodeId`, `datum` = `layout-endpoint` or `measured-wire-exit-offset`, `datumOffsetMm`, the ordered
prefix `route` segment IDs, `fromNodeB` and `gapMm` to the nearest finished label
edge. Invalid routes retain the last center and need explicit review. A
project may store `defaultEdgeGapMm` in `settings.extra.labelSizingDefaults`;
absence derives the starting gap from intended placement.

An explicitly applied `extra.labelSizing.labelFitVersion` = 1 is opt-in. The
`measurementBasisReviewed` flag confirms measurements still apply after text/font changes. Independent `printWidthMm`, `measuredPrintHeightMm`, font-estimated
`suggestedHeightMm`, `installedTextWidthMm` and `installedTextHeightMm`.
`legendMm` remains the effective axial sizing basis (installed W when
explicitly measured, otherwise planning print W); no shrink-ratio glyph
transform is assumed. Optional `printerProfile`, `measuredPrintableHeightMm`,
`measuredPrintableWidthMm`, `rawMarkerCutMm` describe pre-recovery stock
measurements. Optional `measuredSubstrateOdMm` (uniform round), `measuredPerimeterMm`
(limiting usable perimeter, not circular OD), `localProtrusionOdMm`,
`radialBuildMm`, `measuredCoveredOdMm`, `measuredEndAOdMm`, `measuredEndBOdMm`,
`measuredMinimumOdMm` (minimum of both end contact zones), `clearanceMm`
(maximum OD on actual pass-over path), `installationPath`, `temperatureC`,
`diametricalSlideAllowanceMm`, `diametricalGripAllowanceMm`,
`installationProcessReviewed` describe distinct measured/supported geometry.
Optional `installedReservedPerimeterMm` (round circumference only), `datumKeepoutMm` and `measuredActualExpandedIdMm` record separately measured unusable perimeter, connector obstruction length, and the actual selected tube expanded ID. Absent measurements are Unknown. `coverRecoveryBasis` distinguishes unknown,
full-recovery bound applicable and measured/trimmed; `coverCutToleranceMm`
and `coverCutOverrideMm` are optional raw-cut inputs before waste. The assigned
cover length is still the requested finished coverage; conditional installed
minimum/maximum and planned raw cut are calculated separately. Legacy
quantities are not rewritten merely by opening a file. No new schema
version/reset is required; previous unknown keys remain retained.

Installed lacing protection layers may store optional `installedLacingCatalogRef` in their existing extra fields. This exact catalog reference is independent of `installedLacingMaterial` (readable/manual identity) and `installedLacingPeakBuildMm` / `installedLacingBuildBasis` (local assembly input). Project saves snapshot the referenced catalog record. Missing reference retains legacy manual text. No schema bump or inference from as-supplied tape dimensions.

### Integral single-position contacts

A connector catalog record can store the boolean `details.integralContact` in
its existing type details. This identifies a complete assembly with its
contact included. The BOM omits a blank terminal line only for an explicit
`catalogRef` with a matching, sourced and trusted single-position connector,
one schematic position and no loose terminals listed. It keeps explicitly
entered terminal numbers on both new and factory connectors. Older profiles,
unresolved selections and records without the flag retain their usual checks.
The existing catalog CSV and embedded JSON carry this value without a schema
change. Older applications preserve the details but can flag a blank terminal.

### Personal catalog names

The user library may store `catalogUserLabels` as an object keyed by the existing
`catalog:<sha256>` record reference. Each value is a string. The empty string
explicitly clears an older name. The metadata applies to professional and native
records, including locked records. The record's manufacturer, type, technical
data, and reference remain unchanged. Existing `userLabel` values are displayed
when there is no personal override. Intentional catalog CSV export includes the
effective names in `User label`. Factory updates preserve the local values.
Only the effective name for a referenced professional part is carried with its
embedded project snapshot. The full personal profile map stays local.

### Installed boot fit evidence

An exact `connector-boot` record may provide a `details.installedFit` array. Each
evaluation entry identifies its exact `housingRef`, an optional `adapterRef`,
and a manufacturer drawing `sourceIndex`. Currently `profile: "round-shrink"`
requires an `assemblySequence`, confirmed retention and clearance, and worst-case
diameters in mm. Specify `passOverMaxMm`, `suppliedMinMm`, `seatMinMm`, `seatMaxMm`,
`allowedSeatMinMm`, `allowedSeatMaxMm`, `engagementMinMm`, and
`requiredEngagementMm`. Each item in `outlets` needs a drawing `label` and
`substrateMinMm` and `substrateMaxMm`. Matching multiple outlets requires an
explicit `bootOpeningLabel` in each corresponding layout segment's extra fields.

A branch point can store `breakoutCatalogRef`, `breakoutPartNumber`, `breakoutOpenings`, `breakoutMeasuredOdMm` and `breakoutIncludeInBom` on its layout node. `breakoutOpenings` maps each connected segment ID to one unique drawing label in H/J/K/L. `breakoutMeasuredOdMm` optionally gives the measured `minimum` and `maximum` finished OD in millimeters for each segment ID. Saving a project stores the exact referenced article with the project. A deleted or added leg invalidates the saved mapping until it is edited. The BOM includes one item for a valid mapping when the user explicitly includes the article.

Connector boots may carry `details.bootApplications`. An application names the exact connector maker and ordering number, mounting method, evidence level, source index and any required hardware. Application evidence and dimensionally verified installation are separate. Heat-shrink `openings` store uncoated supply and free-recovery limits. Molded openings use `nominalIdMm` with an `axis` for a diameter or rectangular dimension. Entries can refer to their drawing by zero-based `sourceIndex`.
Modeled protection-stack OD supports review. A passing installed assessment
requires measured or tolerance-bounded OD for each outlet. Incomplete drawings,
unconfirmed retention, and conflicting interface records remain unknown. The
installed fit assessment does not replace the connector boot relationship index.

### Connector product links and boot evidence

Optional `details.imageLinks` entries use `version: 1`, `kind`, `evidence`,
`url` and the zero-based `sourceIndex` into the same record's `sources`. The
source must list the full part number in `applicableVariants`. The types
`product-page`, `photo`, `drawing` and `cad` use `exact` evidence.
`illustrative` uses `representative`. Optional `label`, `view` and
`attribution` are plain text. The catalog opens validated HTTPS links only
on explicit activation. Keep personal image paths and bytes outside these
fields and outside project snapshots.

An exact boot lists its housing numbers in `compatibleConnectors` and names
the housing manufacturer in `details.compatibleConnectorManufacturer` when
it differs from the boot maker. Optional `details.requiredBackshells` contains
the stable catalog references of separately selected compatible backshells.
When this field exists, assignment requires a sourced exact housing to
backshell to boot path and a matching selected `backshellCatalogRef`. Removing
the backshell leaves the saved boot visible for review and blocks its
automatic purchase line. A manufacturer exclusion uses
`details.bootFitExcluded` only when a manufacturer source names both that
field and the exact housing. The boot kind `70-degree` preserves the
manufacturer's distinct exit angle. Nominal dimensions and documented
housing compatibility alone do not verify installed bundle fit.

## CatalogReview1.38 device and boot metadata

The standalone embedded device-definition resource accepts schema versions 1 and 2. Version 1 retains the original PRO 8 numeric positions and roles. Version 2 adds explicit case-sensitive pin labels, multiple-character connector roles, an optional manufacturer device-side reference face, a separate battery-stud flag, and optional alternative manufacturer functions. An empty housing part number identifies an unresolved device-only port, without creating an orderable catalog identity. Existing `.tbh` schema remains compatible.

Device placements retain the existing `deviceMember` association and `baseFunction` fields. Pin `extra.alternativeFunctions` lists the manufacturer alternatives, and `extra.selectedFunction` retains an explicitly selected function while leaving the base designation and user circuit text independent. Connector `extra.deviceOnlyPort` and `extra.deviceBatteryStud` identify a device connection without an independently orderable housing. The battery stud is excluded from connector housing quantities.

Connector `extra.bootSelectionMode` is optional and accepts `manual`, `locked` or `automatic`. Missing mode defaults to manual and existing selected boot references remain intact. `extra.bootRearMeasurement` stores millimeter measurements and a measurement source for the actual housing and backshell identity. The measurement records minimum seat width/height, maximum seat corner radius, worst-case pass-over width/height and minimum radius, optional directly measured minimum perimeter and maximum rigid clearance diameter, and usable seating length. Values apply only to the recorded housing manufacturer, part number and backshell. A geometric screen reports conditional evidence until the complete installation is qualified.

## CatalogReview1.39 local profiles and typed metadata

Production uses the original organization `Twisted Builds`, application `Harness Designer`, and `library.json` in the platform application-data location. The explicitly configured development build (`-DTBH_DEVELOPMENT_PREVIEW=ON`) keeps the original isolated development organization, application and `library-catalog-review-1.6.json` filename. Both accept `--isolated-profile <directory>` for local verification with separate INI settings, library, photos and recovery data. The Parts Library recovery workflow opens historical JSON read-only and reviews additions, duplicates, eligible conflicts and locked entries before applying a pending edit. The active file is written atomically under a library lock. An existing unreadable file is protected. The previous library is backed up and preceding backup generations are retained by their content hash.

The existing project schema remains unchanged. `ConnectorBootAssignment` and `BootSelectionMode` validate the established `bootPartNumber`, `bootCatalogRef` and `bootSelectionMode` keys at the model boundary. Missing or unknown modes use manual behavior. An unrelated edit preserves an unknown mode token in the file. A deliberate mode change writes a supported token. Existing `LabelSizingState`, measured installation clearance and boot rear measurement fields retain their established serialized forms.

Layout segment extras may include Boolean `requiredTape` and `requiredLacing`. Absent values are optional. `optionalTapeNotRequired` and `optionalLaceNotRequired` preserve explicit branch waivers. These fields are read and written through the `ProtectionRequirements` accessor. A missing required material produces an actionable diagnostic. Missing optional material and routine installation guidance stay outside the Problems list. Existing acknowledgment and construction metadata remain in the project.

Professional catalog `details.sizingPolicy` can explicitly define `mode` (`largest-snug-recovery`), `scope`, `sourceUrl`, `document` and `locator`. Generic sizing defaults to the smallest passing candidate. For eleven reviewed DR-25 size records and four reviewed RT-375 stock variants, the separate largest-snug policy is scoped to documented product guidance and considers supplied and recovered inside-diameter limits. It does not apply the manufacturer's separate outside-diameter guidance to inside diameters. `details.substratePolicy` may identify a documented adhesive-tape preparation requirement for the exact sleeve. Older explicit `DR25-annular-area-nominal-v1` planning-model tokens are mapped to the generic annular-area planning model in the effective library. Original embedded metadata remains readable.

The factory catalog manifest lists load order, version and schema, exact authorized replacement identities, replacement dependencies, provenance, distribution review and SHA-256 of the UTF-8 resource with line endings normalized to LF. All original pack records continue to reside in their separate JSON resources. Unavailable or invalid packs and their dependants are reported independently. The distribution-register checksum uses the same line-ending convention. The distribution build requires documented approval for each bundled research resource. The development builds and catalog records remain local.
# CatalogReview1.40 connector integrity compatibility

The existing project and library schema remains compatible. A catalog housing resolves its independent documented position count and exact, case-sensitive cavity identifiers. Count-only definitions supply numbered logical positions; the physical face remains separately documented. `fixedCavityCount` identifies a fixed housing on an instantiated connector or a resolved native definition. `customConnector` records deliberate conversion to an independent custom definition and prevents automatic catalog cavity or physical-face claims. `cavityLabelsUnverified` identifies logical positions where physical identifiers are unavailable. The optional `previousCavityLabel` on a pin retains its earlier label after an explicitly reviewed remapping; the internal pin ID and every attached wire endpoint are preserved.

The known legacy import migration operates on exact native manufacturer/part identities whose one numeric label equals an independently documented larger count. `cavityCountMigration` retains migration version 1, original label and source. Recovery is repeat-safe and does not modify an existing file until the user accepts the Parts Library and the atomic backup/save operation completes. A genuine single-cavity connector and independent custom definitions retain their entered labels. Existing wired project pins are not renumbered by library migration. The Properties cavity review explicitly maps old pin IDs to target positions before the connector is changed in one undo transaction.

New eligible connectors store the existing `bootSelectionMode` token `automatic` and no assigned boot. Existing manual, locked, automatic and unknown future representations are retained during loading. A recommendation does not add hardware to a BOM until deliberately selected. The optional `finishedOdMm` field in the existing `bootRearMeasurement` object records a measured finished local harness diameter with its `measurementSource` and exact housing/backshell scope. It is used for a single outlet; multiple branches still require individual outlet mapping and measurements. Geometry, layout and raw part identity remain unchanged by display labels and decorative cable routing.
