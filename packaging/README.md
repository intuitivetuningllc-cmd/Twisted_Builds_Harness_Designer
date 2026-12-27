# Packaging and releases

The `Release` GitHub Actions workflow (`.github/workflows/release.yml`) builds every package.
`CI` (`.github/workflows/ci.yml`) builds and tests on pull requests and manual runs only.

| Platform | Package | Built by |
|---|---|---|
| Linux x86_64 | `TwistedHarnessDesigner-<v>-x86_64.AppImage` | `linux/build-appimage.sh` in an AlmaLinux 8 container (glibc 2.28) with linuxdeploy and its Qt plugin |
| Windows x64 | `TwistedHarnessDesigner-<v>-setup.exe` and `-windows-x64.zip` | `cmake --install` (runs windeployqt, copies the MSVC runtime), then Inno Setup with `windows/installer.iss` |
| macOS 12+ universal | `TwistedHarnessDesigner-<v>-macos.dmg` | `cmake --install` (runs macdeployqt), ad-hoc `codesign`, `hdiutil` |

All packages use Qt 6.8.3 (LTS). The version comes from `project(VERSION ...)` in the top-level
`CMakeLists.txt`.

## Making a release

1. Set `project(VERSION x.y.z)` in `CMakeLists.txt` and merge to `main`.
2. Tag and push: `git tag vx.y.z && git push origin vx.y.z`.
3. The workflow builds, runs the tests on each OS, and creates a **draft** release with the
   four files. It fails if the tag does not match the project version.
4. Download and try each package, then publish the draft on GitHub.

A tag pushed from a branch also works: the draft release can be tested before the branch is
merged. If testing finds a problem, delete the draft and the tag
(`git push --delete origin vx.y.z && git tag -d vx.y.z`), fix it, and tag again.

## Upgrading an installed copy

- **Windows:** run the new `-setup.exe`. It finds the installed copy (same `AppId`), installs into
  the same folder with the same per-user/all-users choice, and replaces the old program files.
  No uninstall is needed. The portable zip is replaced by unzipping the new one.
- **macOS:** drag the new app onto Applications and choose Replace.
- **Linux:** replace the AppImage file.

Upgrading or uninstalling never removes user data: harness (`.tbh`) files stay where they were
saved, and preferences, the parts library and autosave recovery files are kept in the user's
settings/app-data locations.

To build the packages without releasing, run the `Release` workflow by hand (Actions tab >
Release > Run workflow); the files appear as workflow artifacts.

## Windows Catalog Preview

Extract the GitHub Actions `windows-x64-<SHA>` artifact once and run
`bin\twisted-harness-designer.exe`. The portable folder contains `BUILD-COMMIT.txt`
and a `catalog-templates/` directory with CSVs, dictionaries, and AI instructions.
The standalone `catalog-templates-v1-<SHA>` artifact contains the same files, also
with one extraction. CI generates the templates by running the staged executable
after CTest. The UI's optional ZIP export uses the same generator.
For manual acceptance, confirm the **Catalog Preview** title, review the bundled packs,
import and export an externally populated CSV, open a source link, and check that the
Boot Library Preview's catalog is still intact.

## Windows Boot Library Preview

Use the Windows artifact from a successful **CI** run for the development branch. CI
packages the staged app and its Qt and MSVC runtime dependencies after CTest passes.
Download the artifact named `windows-x64-<SHA>`, open its ZIP, then extract
`TwistedHarnessDesigner-windows-x64-<SHA>.zip` to a separate directory. The extracted
`BUILD-COMMIT.txt` identifies the checked-out commit. On a pull request it can be GitHub's
test merge commit. Run `bin\twisted-harness-designer.exe` and check that the window
title says **Boot Library Preview**.

The preview uses **Twisted Builds Development / Harness Designer Boot Library** for
Qt settings, catalog data, caches, and autosave recovery, and starts with its own
bundled defaults. It can run alongside v0.1.1. Leave the stable catalog in its original
profile. If testing existing catalog data, copy it into the preview profile while
the preview is closed and retain the original. Older builds can drop boot records
when rewriting a catalog copied back into their profile.

1. Open **Edit > Parts Library > Boots**. Add and edit a disposable boot, filter by
   kind and verification, and remove and undo a removal. Reopen the app and confirm
   that saved changes persist.
2. Export the disposable boot to CSV, then import it. Try a CSV with a missing closing
   quote and verify that the library reports the record's starting line and makes no changes.
3. Open a copy of a legacy `.tbh`, save it under a new name, and reopen that copy.
4. Launch stable v0.1.1 separately and confirm that its library and settings are intact.

## Building the AppImage locally

Needs Docker. From the repository root:

```sh
docker run --rm -v "$PWD":/src -w /src -e HOST_UID="$(id -u)" \
    almalinux:8 packaging/linux/build-appimage.sh
```

The AppImage lands in `dist/`. The build directory is `build/appimage`.

## Icons

`resources/icons/twisted-harness-designer.{png,ico,icns}` are drawn by `icons/make_icons.py`
(needs Pillow). To change the icon, edit the script or replace the three files.

## Signing

Nothing is signed with a publisher certificate yet. Windows SmartScreen and macOS Gatekeeper
warn on first open (README explains the steps). The macOS app has an ad-hoc signature only,
which Apple Silicon needs to run it at all. Signing needs an Apple Developer ID (plus
notarization) and a Windows code-signing certificate.
