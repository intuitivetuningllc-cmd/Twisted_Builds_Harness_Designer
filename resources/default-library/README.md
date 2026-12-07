# Clean CatalogReview1.6 preview baseline

The previously approximate native seed arrays (82 wire, sleeving, connector and
contact rows) are no longer loaded. The empty JSON is intentional. The six
manufacturer catalog packs under `resources/catalog/` are the authoritative
startup and Restore Defaults data. See [the coverage inventory](../../docs/CATALOG_REVIEW_1_6.md).
The old seeds remain in Git history and the unchanged 1.5/stable builds; they
are not migrated into the new preview library.

Source-backed does not mean complete, verified installation fit, or guaranteed
availability. Unspecified fields remain absent. Custom basic editors remain
available; their user-defined parts are not bundled manufacturer data.
