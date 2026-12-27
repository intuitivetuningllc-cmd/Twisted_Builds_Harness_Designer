# Verified application and catalog updates

Help contains two user-initiated update checks. The application requests the stable release listing for `intuitivetuningllc-cmd/Twisted_Builds_Harness_Designer` over HTTPS. It selects the greatest numeric three-component version among the first 100 published releases of the requested kind. Drafts, prereleases and malformed versions are excluded. Application tags use `vX.Y.Z` and catalog tags use `catalog-vX.Y.Z`. The updater allows only GitHub and its release asset hosts and enforces time and download size limits.

The build needs a trusted Ed25519 public key in `TBH_UPDATE_PUBLIC_KEY`, a 64-character hexadecimal string. The GitHub workflow uses a repository variable of the same name and an independently protected `TBH_UPDATE_SIGNING_KEY` secret in PEM format. Protect the private key and verify its public key fingerprint out of band before provisioning. Builds with an empty public key disable both verified update actions. The manual GitHub release link is available in Help.

For each platform, the signed asset list includes a manifest named `windows-x64-manifest.json`, `linux-x64-manifest.json` or `macos-manifest.json`. Catalog releases use `catalog-manifest.json`. The detached raw 64-byte signature has the same name with `.sig` appended. The verifier checks the exact input bytes through Monocypher 4.0.3, then enforces repository, release kind, platform, schema, compatible app version, release tag, fixed filename, size and SHA-256. The maximum download is 512 MiB for applications and 64 MiB for catalog updates.

An authenticated application download is staged under the active profile's `updates` directory with an atomic write. The operator installs it separately. The current installation stays available for rollback. An authenticated catalog pack must pass the native import preview and have the exact signed tag as its pack version. Only additions and duplicates qualify. A conflict, locked row, invalid entry or obsolete pack cancels the transaction. The user confirms the count before the native library store checks for concurrent edits and writes the backup and replacement. Existing factory revisions still use the explicit library review workflow.

## Release preparation

The release workflow requires all three platform jobs and the catalog distribution gate. It checks the four expected assets, signs the manifests, verifies the signatures and checksums and prepares a draft. The Windows installer, executable and macOS app require their own platform signing and verification before publication. The Ed25519 manifest signature covers the portable Windows ZIP, AppImage and disk image. The installer is listed in the checksum file. Review the draft, download and verify each package, check the source commit, and then publish with the appropriate latest-release setting. Use the same review process for a standalone catalog release. Keep backfills and catalog tags out of the latest application channel.

The release signer `tools/sign_release.py` requires a directory containing just the four final platform assets or the one approved catalog pack. It verifies the signing key against the configured public key and writes signed manifests and `SHA256SUMS.txt`. The command takes the directory, matching tag, `--key` path outside the checkout and optional `--minimum-app`. A catalog download must carry its own documented redistribution basis. The signer operates only on previously approved assets.

## Private library

For a local build, the startup option `--private-library <directory>` reads the verified private catalog and device files from a separate directory containing `resources/catalog/distribution-register.json`. Its LF-normalized digest is pinned at configure time. Each private file is checked before the resource snapshot becomes available. The existing user library and projects retain their own paths. Use `--isolated-profile <directory>` for acceptance checks.

The local-only CMake option `TBH_PRIVATE_LIBRARY_ONLY=ON` excludes the restricted catalog and device data from the application resources and requires the startup option. The distributable build rejects this configuration. For the complete local snapshot, run `python tools/audit_distribution.py build/private-review --private-library build/private-library` with a new target directory. Keep the snapshot and reports private.

[GitHub Releases API](https://docs.github.com/en/rest/releases/releases) ? [Monocypher Ed25519](https://monocypher.org/manual/ed25519) ? [Distribution review](CATALOG_DISTRIBUTION.md)
