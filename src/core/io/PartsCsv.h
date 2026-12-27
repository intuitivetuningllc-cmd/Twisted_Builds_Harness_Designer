// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Parts from a spreadsheet: one row per housing, terminal, seal, cavity plug or boot.
// Columns are found by their header, in any order; unknown columns are
// ignored. Comma or semicolon separated (whichever the header line uses), optional quotes,
// UTF-8 with or without a byte order mark.
//
// Columns (header text, case-insensitive):
//   Type            housing | terminal | seal | plug          (required)
//   Part number                                                (required)
//   Manufacturer, Description
//   Family          housings
//   Contacts        housings: male | female | none (also pins / sockets)
//   Cavities        housings: label pattern, e.g. "1-12" or "A1-A8, B1-B8" (required)
//   Terminals, Seals, Plugs   housings: compatible part numbers, separated by ";" or ","
//   Wire from, Wire to        terminals: e.g. "20 AWG", "0.5 mm2" (no unit = AWG)
//   Insulation min, Insulation max   terminals and seals: outer diameter in mm

#include "model/Harness.h"

#include <QByteArray>
#include <QStringList>

namespace tbh::io {

struct CsvRecord {
    int line = 0;
    QStringList cells;
};

// Shared UTF-8 tokenizer for legacy and versioned exchange. Syntax errors reject the file.
std::vector<CsvRecord> readCsvRecords(const QByteArray &data, QString *error);
QByteArray writeCsvRow(const QStringList &cells);

struct PartsCsv
{
    std::vector<ConnectorPart> connectorParts;
    std::vector<PinPart> pinParts;
    std::vector<BootPart> bootParts;
    // "Line 4: ..." for each row that was skipped, or why the file was not read at all.
    QStringList problems;
};

// Reads the rows. Imported parts are the user's own data: not approximate. A part number
// repeated in the file keeps its last row.
PartsCsv readPartsCsv(const QByteArray &data);

// A template with all headers and example connector and pin-part rows.
QByteArray partsCsvTemplate();

// Exports the whole boot catalog in the same format accepted by readPartsCsv.
QByteArray writeBootPartsCsv(const std::vector<BootPart> &parts);

// Replaces matching parts and appends new ones. Boots match by manufacturer and part
// number, pin parts by kind and part number, and housings by part number.
void mergeImportedParts(Library &library, const PartsCsv &imported, int *added, int *replaced);

} // namespace tbh::io
