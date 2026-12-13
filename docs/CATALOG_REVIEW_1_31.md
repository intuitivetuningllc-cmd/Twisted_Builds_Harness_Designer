# CatalogReview1.31 | Connector pinouts

**Customer testing is paused.** The Windows 1.30 package remains unchanged. This document describes the 1.31 development branch, application version 0.1.1.

## Why so many previews were empty

Of the 394 connector and header records in the 766-part 1.30 default catalog, 13 contained a complete physical drawing. The other 381 had a count without mapped cavities. The viewer required a physical drawing, and our earlier checks exercised a handful of working examples. Counting searchable records concealed the missing diagrams.

## Drawing coverage

The standard catalog has 269 multi-position parts. Of those, 250 now have contact positions with a stated viewing direction, totaling 3,814 labeled positions. One has letters only and 18 lack a supported position map or complete label set. The 125 one-pole RADLOK diagrams are counted separately.

| Standard family | Verified face | Insert only | Single pole | Labels only | Unverified |
|---|---:|---:|---:|---:|---:|
| DEUTSCH DT | 54 | 0 | 0 | 0 | 0 |
| DEUTSCH DTM | 26 | 4 | 0 | 0 | 3 |
| DEUTSCH DTP | 11 | 0 | 0 | 0 | 0 |
| DEUTSCH HD30 | 0 | 58 | 0 | 0 | 0 |
| DEUTSCH HDP20 | 0 | 62 | 0 | 0 | 0 |
| DEUTSCH AS Standard | 0 | 3 | 0 | 1 | 0 |
| AMP SUPERSEAL 1.0 | 21 | 2 | 0 | 0 | 14 |
| SICMA | 1 | 0 | 0 | 0 | 0 |
| SOURIAU 8STA | 3 | 5 | 0 | 0 | 1 |
| Amphenol RADLOK | 0 | 0 | 125 | 0 | 0 |
| **Total** | **116** | **134** | **125** | **1** | **18** |

The separate 57-part Eaton pack adds 12 faces and 20 insert references with 450 labeled positions. Its remaining 25 parts stay unverified. These figures are separate from the default totals.

## How to read a preview

The Parts Library filter distinguishes five states. The preview is available in the catalog, mate details, properties and project hover. Open a thumbnail to enlarge it. Source links are optional and open externally.

- **Verified face** shows the drawing's direction and orientation feature. The outlines are simplified identification guides. A wire-entry drawing is viewed from the harness side. A mating drawing is viewed from the contact side. Never reverse an image to guess the other side.
- **Insert only** shows locations on a documented insert or grommet. Housing alignment or the complete variant drawing still needs independent confirmation. The software keeps wire assignments off this view.
- **Single pole** shows the two ends of one conductive path, including bulkhead terminations. It assigns no polarity, molded number or signal.
- **Labels only** lists known cavity IDs without guessing their locations.
- **Unverified** leaves the diagram empty.

Existing projects retain their labels. When explicitly choosing or reselecting a newly supported housing in Properties, **Use drawing labels** replaces labels in schematic order. Confirm the proposed order against the actual harness first. The connections stay with their pin IDs. **Use schematic positions** retains custom labels where possible. **Cancel** leaves the connector unchanged. An accepted edit supports Undo and Redo. Manually entering an MPN alone does not confirm assignments for a new supplemental face.

## Evidence and limits

The read-only resource in `resources/catalog/pinout-references.json` indexes exact part numbers, references and drawing locators. Shared normalized coordinates reduce duplication. Matching checks manufacturer, family, type, key, contact sex, count and recorded variant details. Existing face data has priority. No bulk edits, network downloads, photo imports, project migration or file format changes are required. Raw CSV exports still describe saved catalog records. Coverage must be checked through the application resolver.

- The TE DT and DTP drawings preserve letters on three-way DT and the two distinct rear views. TE DTM06-08SX A2 sheet 1 reads 1, 2, 3, 4 above 8, 7, 6, 5 with the ribs up. Verify the exact suffix before using the drawing. DTM06-2S, DTM04-3P, DTM06-3S-E007 and DTM06-12SA-E007 include supplementary references and remain insert only.
- For HD30 and HDP20 use TE [0425-013-1800 D](https://docs.rs-online.com/e1cc/A700000013471695.pdf) and [0425-014-2400 H](https://www.rxelectronics.ee/datasheet/c7/hdp24-24-23sn-l015%282%29.pdf). The 36 rear-grommet layouts cover 120 specific housings. A 24-9 and a 24-91 have different legends despite matching counts. Retain the P064 jumper and shell-indexing restrictions.
- PRO 8 B uses TE 1473416 P note 1 and 2-1437285-3 P sheet 4 for the 26-position wire-entry map. The ECUMaster function view stays separate. SICMA 211PC249S8033 uses the [EMU Black manual](https://www.ecumaster.com/files/EMU_BLACK/EMU_BLACK_manual.pdf#page=5), pp. 4–5.
- The [Eaton TF700-11 insert charts](https://www.eaton.com/content/dam/eaton/products/wiring-devices-and-connectivity/connectors-cable-assemblies/8sta-series-lightweight-miniature-connector/eaton-motorsport-souriau-connectors-catalog-tf700-11-en-us.pdf#page=6) distinguish small shells 01 and 02 from 04–24. Opposite markings follow the printed convention only and stay insert only. The [DEUTSCH AS manual](https://www.s-motorsport.com/docs/Deutsch_Autosport_connector_Technical_Manual.pdf#page=18) gives the 12-04 pin side. AS612-04SN stays at letters only pending a socket-side view.

## Open drawing requests

| Parts | Missing evidence |
|---|---|
| DTM04-2P, DTM06-3S, DTM06-3S-E004 | Complete numbering and viewing orientation for each exact shell. |
| 2-6437285-5, 2-6437285-6, 2-6447232-3, 2-6447232-4, 5-6447223-0, 6437288-1, 6437288-2, 6437288-4, 6437288-6, 6473418-1, 6473418-2, 6473423-1, 9-6437287-8, 9-6437287-9 | Numbered SUPERSEAL header contact views. PCB hole patterns, center marks and mating plug pictures cannot establish header numbering. |
| 8STA21626PA499 | The 16-26 drawing leaves one position unlabeled. Obtain a complete header drawing. |

Resolve the open drawings before expanding those claims. Printed or actual hardware confirmation remains separate. Keep all customer tests paused until the corrected Windows package and developer verification are reported. Use the full three-platform CI workflow, check the 394-part totals and all applicable dialogs, and confirm the package and fixtures have matching commit IDs.
