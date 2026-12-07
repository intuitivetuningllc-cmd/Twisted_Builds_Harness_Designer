# Master Requirements — permanent append-only register

Created 2026-12-06 from the existing repository requirements, Issue #1, Issue #2,
and the CatalogReview1.6 superseding handoff. The historical
[origin snapshots](MASTER_REQUIREMENTS_ORIGINS.md) preserve the full earlier
issue and user-requirements texts. The original
[PROJECT_PLAN](PROJECT_PLAN.md), [V0.1.1 plan](V0.1.1_PLAN.md),
and [file-format notes](file-format.md) remain intact and authoritative historical
records. Earlier milestone ideas are not removed.

**Maintenance rule:** append new IDs, origin, scope, status, evidence and date/version.
Never delete an entry. Strike only a completed, acceptance-supported requirement,
not partial implementation, a developer claim, a deferment, or a superseding
decision. Record a linked reopened defect if acceptance regresses. Old decisions
remain readable. For exact text and details, follow the origin IDs in the
archive; decisions and refinements are chronological, not replacements of
historical entries.

The separate updated Master Requirements attachment mentioned in the 1.6
handoff was not present in the available input. This register is reconstructed
from the existing repository and issue history, not a claim that the unavailable
document was merged. Append its additions when received.

## Product requirements register

Status abbreviations: **Accepted** = direct recorded user acceptance; **Pending acceptance**
= implemented/reported by developer but unconfirmed in this register; **Partial**
= remaining scope; **Deferred** = not selected for 1.6. Evidence is explicit,
not a blanket claim of completion. All ideas in the origin snapshots remain
part of the requirements.

| ID | Requirement | Origin | Status / evidence |
|---|---|---|---|
| MR-001 | Preserve stable v0.1.1, main/upstream, existing working previews; isolated fork development; no unapproved release/networking. | PROJECT_PLAN; ORIGIN-ISSUE-1/2; 1.6 handoff | Ongoing constraint |
| MR-002 | Boot catalog, geometry types, manufacturer/order number/material/adhesive/temp/datasheet, openings, diameter/dimensions, compatibility, CRUD, import/export, tests. | ORIGIN-ISSUE-1 | Partial; Stage 1 preview verified via CI, full Windows and design acceptance open |
| MR-003 | Single authoritative typed professional catalog; thirteen categories, fields, extensible schema, details, source/thermal/weight, verification. | ORIGIN-ISSUE-2, ORIGIN-7425977974, ORIGIN-7425604815 | Partial; catalog UI and CSV present, not full manufacturer coverage |
| MR-004 | Universal CSV import/export, schema-generated master/category templates, AI research instructions, field dictionary, preview, validation, duplicate/conflict handling, no data loss. | ORIGIN-7426097958, ORIGIN-ISSUE-2 | Pending acceptance; CI and actual CSV round-trip developer evidence; repeat 1.6 |
| MR-005 | ~~All thirteen categories available as separate tabs~~ | ORIGIN-7449396114, ORIGIN-7450712209 | Accepted — CatalogReview1.3, 2026-12-06, user acceptance ORIGIN-7450712209 |
| MR-006 | ~~Parts Library maximize and title-bar restore; persistent window size/geometry~~ | ORIGIN-7449396114, ORIGIN-7450712209 | Accepted — CatalogReview1.3, 2026-12-06, ORIGIN-7450712209; retain other controls |
| MR-007 | ~~Manufacturer product URL visible in the details panel~~ | ORIGIN-7448644367, ORIGIN-7448692545 | Accepted — Catalog Preview, user confirmation ORIGIN-7448692545 (2026-12-05/06 sequence) |
| MR-008 | Complete clickable top documentation, source revisions, audit trail and source status/updates; independent catalog packs. | ORIGIN-7425604815, ORIGIN-7449143081 | Partial |
| MR-009 | ~~Middle-button drag pan and middle double-click zoom to fit~~ | ORIGIN-7449661471 | Accepted — CatalogReview1.2 manual findings ORIGIN-7449661471, 2026-12-06 |
| MR-010 | Scroll-wheel zoom, integrated drawing grid/addresses, unit-aware pitch, sheet origins, grid growth, useful fit, PDF location references and clickable Problems. | ORIGIN-7425905452, ORIGIN-7448644367, ORIGIN-7450899102; CatalogReview1.5 handoff | Pending acceptance of 1.5; no drawing work in 1.6 |
| MR-011 | Single-sided schematic connector pins, rotate/flip and orientation. | ORIGIN-7449661471 | Pending acceptance; CatalogReview1.3 developer evidence |
| MR-012 | EAGLE-style 45°/90° wire routing, live preview, multiple editable bends, obstacle avoidance, parallel clearance and exact endpoints. | ORIGIN-7449661471, ORIGIN-7450899102, ORIGIN-7463331920 | Partial; developer 1.5 CI, manual regression findings preserved |
| MR-013 | Persistent Layer Manager, ordered independent layers, automatic sizing default, auto/manual/locked sizing, fit warnings, cut/finished length, coverage/editing, undo/split/merge and BOM. | ORIGIN-7425295841, ORIGIN-7425497612, ORIGIN-7425905452 | Partial |
| MR-014 | ~~Partial branch protection coverage and BOM quantities work~~ | ORIGIN-7450899102 | Accepted — CatalogReview1.3, 2026-12-06, user confirmed 22/25 checks and partial coverage/BOM |
| MR-015 | Tape placement, width/roll/overlap/wrap/anchor quantity and real choice, lacing methods and documented spacing. | ORIGIN-7425232968, ORIGIN-7463331920 | Partial; tape in 1.5, lacing evidence gaps |
| MR-016 | Label stock/font/size, finished/cut lengths and clear cover sizing, exact clear products, local coverage, BOM and PDFs. | ORIGIN-ISSUE-2, ORIGIN-7424977080 | Partial |
| MR-017 | Solder sleeves/shield/drain, cable/termination types, crimp track, tool and compatibility. | ORIGIN-7425350536, ORIGIN-ISSUE-2 | Partial; specialized placement and tooling deferred |
| MR-018 | Thermal protection rating and measured delta with test method/conditions; local design check, reporting; no inferred prediction. | ORIGIN-7425538508, ORIGIN-7425941534, ORIGIN-ISSUE-2 | Partial; predictive thermal simulation deferred |
| MR-019 | Exact manufacturer housing variants, mates, headers, terminals, plugs/seals, boot/backshell options, manufacturer-specific face with precise cavity geometry/pin labels/keying and wire colors/tracers. | ORIGIN-7450940807, ORIGIN-7460013786, ORIGIN-7460089491 | Partial; exact DTM04-4P only; no fabricated geometry; 1.6 library coverage expanded |
| MR-020 | Multi-keyword relevance, aliases, exact SKU, all documented matching keyed variants, source-supported default only. | ORIGIN-7450712209, ORIGIN-7450724795, ORIGIN-7450748886, ORIGIN-7463331920; 1.6 §3 | Pending 1.6 acceptance |
| MR-021 | ~~RT-375 exists and is retrievable by 375 search~~ | ORIGIN-7450748886 | Accepted — CatalogReview1.3, 2026-12-06 user correction; broader relevance remains MR-020 |
| MR-022 | Real source-backed catalog starts without generic/demo seed, all categories and accurate family coverage, exact tesa and RT-375, user-created parts, Restore Defaults. | ORIGIN-7449143081; 1.6 §§1–4 | Pending 1.6 acceptance; incomplete families remain open |
| MR-023 | Actual added/changed/skipped/rejected counts and no duplicate reimport/update, saved library persists. | ORIGIN-7449143081; 1.6 §§4–5 | Pending 1.6 acceptance |
| MR-024 | Safe single extraction portable ZIP, revision name in title/About/artifact, full matrix and actual artifact validation. | ORIGIN-7448438752, ORIGIN-7449363662; 1.6 §7 | Ongoing release gate; earlier preview verified, 1.6 pending |
| MR-025 | Permanent customer project/user library preservation, in-place upgrade, rollback and independent catalog update without recompilation. | ORIGIN-7449717648, ORIGIN-7449143081 | Deferred production policy; no destructive startup wipe |
| MR-026 | Opt-in online BOM sourcing and alternate offers, user consent and privacy; no runtime network until separately selected/authorized. | ORIGIN-7425719970 | Deferred |
| MR-027 | EMU PRO 8 device preset groups A/B/C. Manufacturer Base Function separated from Circuit/User Label and Wired to. | 1.6 §6 | Deferred; exact individual housing records only |
| MR-028 | Preserve original project plan milestones, backlog 1:1 formboard PDF/SVG, PDF BOM, connector face views, multiple harness variants, KiCad import, manual route overrides, keyboard-only drawing, translations. | PROJECT_PLAN §§12–14; CLAUDE.md; V0.1.1_PLAN | Partial/deferred; original plans preserved |
| MR-029 | All previously requested manufacturer families, no invented specs, current source/coverage inventory, actual SKU and conflicts; honest incomplete status. | ORIGIN-ISSUE-2, ORIGIN-7425977974, ORIGIN-7450899102; 1.6 §2 | Partial; 1.6 coverage inventory `CATALOG_REVIEW_1_6.md` |
| MR-030 | Full local/CI library-only tests including startup/restart, exact searches, selectors, no demos, CSV/pack no duplicates, project/BOM, Restore Defaults; final package/checklist. | 1.6 §§5,7 | Pending 1.6 acceptance |
| MR-031 | Permanent append-only master requirements and historical snapshots; merge separate updated Master Requirements when supplied. | 1.6 §6 | Partial; updated attachment still unavailable |
| MR-032 | Stabilize existing software after library, then small selected feature increments; do not implement new layout/routing/device/sourcing features in 1.6. | 1.6 superseding handoff | Deferred subsequent work |

## Superseding decisions (append-only)

- **MR-D001 → MR-022/025 (2026-12-06, CatalogReview1.6):** old preview data
  disposable; clean isolated active 1.6 catalog allowed. Supersedes earlier
  requirement to preserve obsolete preview imports; the production customer
  preservation requirement remains open. No unconditional wipe or unrelated
  deletion.
- **MR-D002 → MR-027 (2026-12-06, CatalogReview1.6):** individual EMU PRO 8
  housings only; group/preset and separate function/label/wired-to fields deferred.
- **MR-D003 → MR-020 (2026-12-06, CatalogReview1.6):** no invented six-position
  DTM A/B variants; TE common ordering table has unlettered six-position parts
  and A–D eight-/twelve-position variants. Default requires explicit evidence.
- **MR-D004 → MR-010–019/026/028 (2026-12-06, CatalogReview1.6):** library only;
  preserve all existing functionality and defer all new non-library features.
- **MR-D005 → MR-031 (2026-12-06):** independent source archive is retained;
  missing separate updated Master Requirements must be appended when received.

## MR-D006 — user-supplied canonical requirements recovered (2026-12-06)

The prior missing-attachment note is retained as history. The actual user-supplied [Master Requirements](../Twisted_Builds_Master_Requirements_2026-12-06.md) was found in Downloads and copied verbatim into the repository root. Its Section 11 IDs 001–090 and H01–H04 are canonical; Section 13 adds versioned developer evidence for 1.6 and a crosswalk to these historical MR IDs. Keep this reconstructed register and original origins; append subsequent status updates to the canonical document. The original user completion marks and unaccepted ideas are unchanged.
