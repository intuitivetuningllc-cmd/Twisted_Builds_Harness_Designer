# Twisted Builds JSON interchange 3

This is the local 1.51 interchange contract. Native projects still use the schema 7 .tbh container. The catalog CSV retains its own version 1 format. A separate third-party interchange specification or sample was unavailable.

## Project

Use **File → Export Project Interchange (JSON)** to save the current document snapshot, including its embedded library. **Import Project Interchange (JSON)** checks the file before asking about unsaved work. An imported project opens as a modified, untitled project. Save As creates a schema 7 .tbh file.

The UTF-8 JSON object has six required keys.

| Key | Value |
| --- | --- |
| `format` | `Twisted Builds Harness Designer` |
| `schemaVersion` | Integer 3 |
| `kind` | `project` |
| `createdAt` | ISO 8601 UTC timestamp with milliseconds, or an empty string when unknown |
| `project` | Ten native JSON section values keyed by their container entry names |
| `extensions` | Object mapping additional relative entry names to canonical base64 strings |

The required sections are `harness.json`, `connectors.json`, `wires.json`, `cables.json`, `splices.json`, `freeEnds.json`, `layout.json`, `schematic.json`, `library.json` and `bom.json`. The native serializer and reader handle section content. The manifest is rebuilt during native Save As. Additional entries retain their original bytes. Extension names exclude absolute paths, parent traversal, backslashes, colons, NUL, the manifest and the ten reserved section names.

## Library

In **Edit → Parts Library → Interchange**, select **Export library (schema 3)** or **Review library import (schema 3)**. The library object uses the same `format` and `schemaVersion`, the kind `library` and a fourth key `library` containing the native library object. This includes catalog versions, local sensor records, review decisions and custom metadata. The catalog review option stages stock differences. Explicit whole-library replacement applies the native migration checks and rejects a change to a locked catalog article. Save the reviewed changes with the library dialog.

Files are limited to 256 MiB. Duplicate JSON keys, wrong versions and kinds, missing sections, invalid extension encoding and unsupported envelope keys are rejected. Writes use an atomic file replacement. Use private storage for exports containing owner data or restricted references.
