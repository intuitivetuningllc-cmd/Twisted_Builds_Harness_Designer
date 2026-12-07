# CatalogReview1.8 — maximized startup and documented pinout detail

Scope: canonical Master requirements revision
`d689f625d2bfc45955b311b7a8b874bc30f26c64`, Sections 16–20 (095–096).
The accepted 1.6/1.7 library and project behaviors stay intact; this is
presentation only. There is no catalog schema, seed, profile, or model change.

## Startup

The existing GUI path calls `showMaximized()` rather than `show()`, then
opens the positional project file if supplied. The native window manager
sets the usable desktop area; normal frame controls, menus and Restore Down
remain. The existing constructor's restored size and independent Library
dialog geometry are unchanged. No forced monitor or exclusive fullscreen,
and no change to canvas grid/units or to intentional pan and zoom. Both
command-line catalog/template exports still return before GUI creation.
An empty startup did not previously emit the project-reset notification;
the constructor now schedules the same deferred fit for both initial canvases
that a project open uses. Deliberate zoom/pan still cancels a pending fit.

## DTM04-4P source review

- [Exact TE product page](https://www.te.com/en/product-DTM04-4P.html) lists
  the DTM04-4P drawing revision A.
- [Manufacturer drawing](https://www.te.com/commerce/DocumentDelivery/DDEController?Action=srchrtrv&DocFormat=pdf&DocLang=English&DocNm=DTM04-4P&DocType=Customer+Drawing&PartCntxt=DTM04-4P):
  direct download returned HTTP 403. The already-recorded
  [drawing mirror](https://conectoresdeutsch.com.br/wp-content/uploads/2023/04/44.pdf)
  returned the one-page Deutsch Company DTM04-4P envelope drawing, revision
  A. Viewed the entire rendered page on December 7, 2026 using the Windows
  PDF renderer; the numbered wire-entry view to the left of the side view
  shows 1 and 4 on the top row, 2 and 3 below, and the upper latch/retainer.
  Rounded nested surrounds, concentric grommet openings and the divided
  upper latch are visible. The opposite view is not used to infer a labeled
  mating face. No dimensional or compatibility data is added.

Select TE Connectivity DTM04-4P in Catalog or Connectors and use
**Enlarge verified pinout…** in the details pane. The live Qt graphics scene
redraws at the size of its resizable/maximizable dialog. Four bold callouts
remain outside the housing, with leaders to the existing normalized
positions. The higher-resolution thumbnail uses the same original art.
The view specifies wire-entry, not mating face, and latch/retainer at top;
exact SKU, drawing revision, original link, already-recorded alternate
drawing link and product page are shown. Curves, rim, holes and latch
segments are normalized recognition details, not measured geometry. No
manufacturer artwork is copied into the application. Nothing fetches
artwork at runtime: clicking a document link explicitly opens the browser.
This is a read-only bare housing view, not a device wiring map or harness
assignment. The existing project preview and wire-color functionality are
unchanged; other valid imported source-backed faces use their own data.

DTM04-12PD remains count-only (12 positions, Key D); the physical cavity
map, labels and view direction are not verified. The representative art has
no enlarge-verified-pinout link. No new claim, warning suppression, or
change to accepted Apply/Undo/Redo behavior.

## Short 1.8 manual checklist

1. Close old preview instances normally, extract 1.8 once, start the exe.
   Confirm the title/About says CatalogReview1.8, it opens maximized with
   the taskbar, menus and normal buttons, and Restore Down, resize and
   maximize again work. Open a project from the file command line or normal
   file launch if applicable; the first grid fits to the available workspace.
   Zoom deliberately and resize: the selected zoom must not be overridden.
   Confirm dock panels and previous library-dialog geometry are retained.
2. Open Parts Library, select DTM04-4P; click Enlarge verified pinout.
   Confirm clear, sharp labels in the 1/4 over 2/3 arrangement, visible
   source revision and orientation, no mating-face assertion, and readable
   enlargement while resizing/maximizing. Close without changing any data.
   The links should remain accessible; no online image service is required.
   Confirm DTM04-12PD still shows representative artwork and explicitly
   lacks a verified physical face. Do not reset/import packs solely to
   install this version.

The previous 1.7 user-confirmed Apply/Undo/Redo, Recent/Open, search and
import/export operations are accepted within the scope of Master Sections
18–19. Unreported 1.7 details remain unreported. There is no need to repeat
the accepted workflows just to accept 1.8 unless a specific regression is
found. Other feature and data expansions remain deferred.
