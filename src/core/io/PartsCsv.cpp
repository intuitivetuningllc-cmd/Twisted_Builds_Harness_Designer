// SPDX-License-Identifier: GPL-3.0-or-later
#include "io/PartsCsv.h"
#include "io/HarnessJson.h"

#include "model/Library.h"
#include "model/PinLabels.h"
#include "model/Queries.h"

#include <QAnyStringView>
#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QStringDecoder>

#include <algorithm>
#include <cmath>

namespace tbh::io {

namespace {
// Translation context for this file (picked up by lupdate).
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::io::PartsCsv)
};

// Splits CSV text into records: quoted cells may hold separators, quotes ("") and newlines.
std::vector<CsvRecord> parseRecords(const QString &text, QChar separator, QString *error)
{
    std::vector<CsvRecord> records;
    CsvRecord record{1, {}};
    QString cell;
    bool quoted = false;
    bool closed = false;
    int line = 1;
    auto endRecord = [&] {
        record.cells << cell;
        cell.clear();
        const bool blank = record.cells.size() == 1 && record.cells.first().trimmed().isEmpty();
        if (!blank)
            records.push_back(record);
        record = CsvRecord{line, {}};
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c == u'"' && i + 1 < text.size() && text[i + 1] == u'"') {
                cell += u'"';
                ++i;
            } else if (c == u'"') {
                quoted = false;
                closed = true;
            } else {
                if (c == u'\n' || (c == u'\r' && (i + 1 == text.size() || text[i + 1] != u'\n')))
                    ++line;
                cell += c;
            }
        } else if (c == separator) {
            record.cells << cell;
            cell.clear();
            closed = false;
        } else if (c == u'\n' || c == u'\r') {
            if (c == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n')
                ++i;
            ++line;
            endRecord();
            closed = false;
        } else if (c == u'"' && cell.isEmpty() && !closed) {
            quoted = true;
        } else if (c == u'"' || closed) {
            *error = Tr::tr("Line %1: misplaced quote or text after a closing quote. The CSV file was rejected.")
                         .arg(record.line);
            return {};
        } else {
            cell += c;
        }
    }
    if (quoted) {
        *error = Tr::tr("Line %1: unclosed quoted field. The CSV file was rejected.").arg(record.line);
        return {};
    }
    if (!cell.isEmpty() || !record.cells.isEmpty())
        endRecord();
    return records;
}

// The separator the header line uses most: ',' or ';'.
QChar detectSeparator(const QString &text)
{
    int commas = 0, semicolons = 0;
    bool quoted = false;
    for (const QChar c : text) {
        if (c == u'"')
            quoted = !quoted;
        else if (!quoted && (c == u'\n' || c == u'\r'))
            break;
        else if (!quoted && c == u',')
            ++commas;
        else if (!quoted && c == u';')
            ++semicolons;
    }
    return semicolons > commas ? u';' : u',';
}

// Header text to a column key: "Insulation min (mm)" -> "insulationmin", "P/N" -> "pn".
QString columnKey(QString header)
{
    static const QRegularExpression parenthesized(QStringLiteral("\\(.*\\)"));
    static const QRegularExpression notAlnum(QStringLiteral("[^a-z0-9]"));
    header = header.toLower().remove(parenthesized).remove(notAlnum);
    if (header == u"pn" || header == u"partno" || header == u"manufacturerpartnumber")
        return QStringLiteral("partnumber");
    return header;
}

enum class BootColumnType { Text, Number, List, Boolean };

struct BootColumn {
    const char *header;
    const char *key;
    BootColumnType type = BootColumnType::Text;
};

constexpr BootColumn kBootColumns[] = {
    {"Boot kind", "kind"}, {"Material", "material"}, {"Adhesive type", "adhesive"},
    {"Minimum temperature (C)", "minTemperatureC", BootColumnType::Number},
    {"Maximum temperature (C)", "maxTemperatureC", BootColumnType::Number},
    {"Overall length (mm)", "lengthMm", BootColumnType::Number},
    {"Overall width (mm)", "widthMm", BootColumnType::Number},
    {"Overall height (mm)", "heightMm", BootColumnType::Number},
    {"Datasheets", "datasheets", BootColumnType::List},
    {"Compatible connectors", "compatibleConnectors", BootColumnType::List},
    {"Openings", "openings", BootColumnType::List},
    {"Verified", "verified", BootColumnType::Boolean}
};

QStringList bootColumnHeaders()
{
    QStringList result;
    for (const BootColumn &column : kBootColumns)
        result << QString::fromLatin1(column.header);
    return result;
}

template<typename Cell>
std::optional<BootPart> readBootRow(Cell cell, QString *error)
{
    QJsonObject object;
    for (const char *key : {"manufacturer", "partNumber", "family", "description"})
        object[QLatin1StringView(key)] = cell(QString::fromLatin1(key).toLower());
    for (const BootColumn &column : kBootColumns) {
        const QString value = cell(columnKey(QString::fromLatin1(column.header)));
        const QLatin1StringView key(column.key);
        if (value.isEmpty())
            continue;
        switch (column.type) {
        case BootColumnType::Text:
            object[key] = key == QLatin1StringView("kind") ? value.toLower() : value;
            continue;
        case BootColumnType::Number: {
            bool ok = false;
            const double number = QLocale::c().toDouble(value, &ok);
            if (ok && std::isfinite(number)) {
                object[key] = number;
                continue;
            }
            break;
        }
        case BootColumnType::List: {
            const QJsonDocument doc = QJsonDocument::fromJson(value.toUtf8());
            if (doc.isArray()) {
                object[key] = doc.array();
                continue;
            }
            break;
        }
        case BootColumnType::Boolean:
            if (value.compare(u"true", Qt::CaseInsensitive) == 0 || value.compare(u"false", Qt::CaseInsensitive) == 0) {
                object[key] = value.compare(u"true", Qt::CaseInsensitive) == 0;
                continue;
            }
            break;
        }
        *error = Tr::tr("Invalid value in the “%1” column.").arg(QLatin1StringView(column.header));
        return std::nullopt;
    }
    return bootPartFromJson(object, error);
}

QByteArray csvRow(const QStringList &values)
{
    QStringList cells;
    for (QString value : values) {
        if (value.contains(u',') || value.contains(u'"') || value.contains(u'\r') || value.contains(u'\n'))
            value = u'"' + value.replace(u'"', QStringLiteral("\"\"")) + u'"';
        cells << value;
    }
    return cells.join(u',').toUtf8() + "\r\n";
}

QStringList splitList(const QString &text)
{
    static const QRegularExpression separators(QStringLiteral("[;,]"));
    QStringList list;
    for (const QString &item : text.split(separators, Qt::SkipEmptyParts)) {
        if (!item.trimmed().isEmpty())
            list << item.trimmed();
    }
    return list;
}

// Empty: nullopt and true. A positive number: it and true. Otherwise false.
bool readDiameter(const QString &text, std::optional<double> *value)
{
    if (text.trimmed().isEmpty()) {
        value->reset();
        return true;
    }
    bool ok = false;
    double v = QLocale::c().toDouble(text.trimmed(), &ok);
    if (!ok)
        v = QLocale().toDouble(text.trimmed(), &ok);
    if (!ok || v <= 0)
        return false;
    *value = v;
    return true;
}

template<typename T, typename Same>
void putLast(std::vector<T> &list, T item, Same same)
{
    const auto it = std::find_if(list.begin(), list.end(), [&](const T &existing) { return same(existing, item); });
    if (it != list.end())
        *it = std::move(item);
    else
        list.push_back(std::move(item));
}

} // namespace

std::vector<CsvRecord> readCsvRecords(const QByteArray &data, QString *error)
{
    QStringDecoder decode(QStringDecoder::Utf8);
    QString text = decode(data);
    error->clear();
    if (decode.hasError()) {
        *error = Tr::tr("The CSV file is not valid UTF-8.");
        return {};
    }
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);
    return parseRecords(text, detectSeparator(text), error);
}

QByteArray writeCsvRow(const QStringList &cells)
{
    return csvRow(cells);
}

PartsCsv readPartsCsv(const QByteArray &data)
{
    PartsCsv result;
    QString syntaxError;
    const auto records = readCsvRecords(data, &syntaxError);
    if (!syntaxError.isEmpty()) {
        result.problems << syntaxError;
        return result;
    }
    if (records.empty()) {
        result.problems << Tr::tr("The file is empty.");
        return result;
    }
    QHash<QString, qsizetype> columns;
    for (qsizetype i = 0; i < records[0].cells.size(); ++i)
        columns.insert(columnKey(records[0].cells[i]), i);
    if (!columns.contains(QStringLiteral("type")) || !columns.contains(QStringLiteral("partnumber"))) {
        result.problems << Tr::tr("The first line must name the columns, including \"Type\" and \"Part number\".");
        return result;
    }

    for (size_t r = 1; r < records.size(); ++r) {
        const CsvRecord &record = records[r];
        auto cell = [&](QAnyStringView key) {
            const qsizetype column = columns.value(key.toString(), -1);
            return column >= 0 && column < record.cells.size() ? record.cells[column].trimmed() : QString();
        };
        auto problem = [&](const QString &message) {
            result.problems << Tr::tr("Line %1: %2").arg(record.line).arg(message);
        };
        const QString type = cell("type").toLower();
        const QString partNumber = cell("partnumber");
        if (partNumber.isEmpty()) {
            problem(Tr::tr("no part number."));
            continue;
        }
        if (type == u"boot") {
            QString error;
            if (auto part = readBootRow(cell, &error))
                putLast(result.bootParts, std::move(*part), sameBootPart);
            else
                problem(Tr::tr("%1: %2").arg(partNumber, error));
            continue;
        }
        if (type == u"housing" || type == u"connector") {
            ConnectorPart part;
            part.partNumber = partNumber;
            part.manufacturer = cell("manufacturer");
            part.family = cell("family");
            part.description = cell("description");
            const QString contacts = cell("contacts").toLower();
            if (contacts == u"male" || contacts == u"pins" || contacts == u"pin")
                part.gender = Gender::Male;
            else if (contacts == u"female" || contacts == u"sockets" || contacts == u"socket")
                part.gender = Gender::Female;
            else if (!contacts.isEmpty() && contacts != u"none") {
                problem(Tr::tr("%1: contacts must be male, female or none.").arg(partNumber));
                continue;
            }
            QString error;
            const auto pattern = cell("cavities");
            const auto countText = cell("cavitycount");
            bool countOk = false;
            const int count = countText.toInt(&countOk);
            std::optional<QStringList> labels;
            if (pattern.isEmpty() && countOk && count >= 1 && count <= kMaxPins) {
                QStringList logical;
                for (int i = 1; i <= count; ++i) logical << QString::number(i);
                labels = logical;
                part.extra[u"cavityLabelsUnverified"] = true;
                part.extra[u"fixedCavityCount"] = count;
            } else {
                labels = expandPinPattern(pattern, 1, false, &error);
            }
            if (!countText.isEmpty() && (!countOk || count < 1 || count > kMaxPins || (labels && labels->size() != count))) {
                problem(Tr::tr("%1: cavity count disagrees with the explicit labels. Use Cavity count alone for logical positions, or enter the complete labels.").arg(partNumber));
                continue;
            }
            if (!labels) {
                problem(Tr::tr("%1: cavities: %2").arg(partNumber, error));
                continue;
            }
            part.cavityLabels = *labels;
            part.terminals = splitList(cell("terminals"));
            part.seals = splitList(cell("seals"));
            part.plugs = splitList(cell("plugs"));
            putLast(result.connectorParts, std::move(part),
                    [](const ConnectorPart &a, const ConnectorPart &b) { return a.partNumber == b.partNumber; });
            continue;
        }
        PinPart part;
        if (type == u"terminal" || type == u"contact")
            part.kind = PinPartKind::Terminal;
        else if (type == u"seal")
            part.kind = PinPartKind::Seal;
        else if (type == u"plug" || type == u"cavity plug" || type == u"blind plug")
            part.kind = PinPartKind::Plug;
        else {
            problem(Tr::tr("%1: type \"%2\" is not housing, terminal, seal, plug or boot.").arg(partNumber, cell("type")));
            continue;
        }
        part.partNumber = partNumber;
        part.manufacturer = cell("manufacturer");
        part.description = cell("description");
        bool ok = true;
        for (const auto &[key, gauge] : {std::pair{"wirefrom", &part.wireMin}, std::pair{"wireto", &part.wireMax}}) {
            if (cell(key).isEmpty())
                continue;
            *gauge = parseGauge(cell(key));
            if (!*gauge) {
                problem(Tr::tr("%1: \"%2\" is not a wire size such as 18 AWG or 0.75 mm2.").arg(partNumber, cell(key)));
                ok = false;
                break;
            }
        }
        if (!ok)
            continue;
        if (!readDiameter(cell("insulationmin"), &part.insulationMinMm)
            || !readDiameter(cell("insulationmax"), &part.insulationMaxMm)) {
            problem(Tr::tr("%1: insulation diameters must be positive numbers in millimeters.").arg(partNumber));
            continue;
        }
        putLast(result.pinParts, std::move(part), [](const PinPart &a, const PinPart &b) {
            return a.kind == b.kind && a.partNumber == b.partNumber;
        });
    }
    return result;
}

QByteArray partsCsvTemplate()
{
    QByteArray data = QByteArrayLiteral(
        "Type,Part number,Manufacturer,Description,Family,Contacts,Cavities,Terminals,Seals,Plugs,"
        "Wire from,Wire to,Insulation min (mm),Insulation max (mm)\r\n"
        "housing,EXAMPLE-H4,Example Co,4-way plug,Example series,female,1-4,EXAMPLE-T1;EXAMPLE-T2,"
        "EXAMPLE-S1,EXAMPLE-P1,,,,\r\n"
        "terminal,EXAMPLE-T1,Example Co,Socket,,,,,,,20 AWG,16 AWG,1.4,3.0\r\n"
        "terminal,EXAMPLE-T2,Example Co,Socket,,,,,,,0.75 mm2,1.5 mm2,,\r\n"
        "seal,EXAMPLE-S1,Example Co,Wire seal,,,,,,,,,1.4,2.1\r\n"
        "plug,EXAMPLE-P1,Example Co,Cavity plug,,,,,,,,,,\r\n");
    data.insert(data.indexOf("\r\n"), QByteArray(",") + bootColumnHeaders().join(u',').toUtf8() + QByteArray(",Cavity count"));
    return data;
}

QByteArray writeBootPartsCsv(const std::vector<BootPart> &parts)
{
    const QStringList headers{QStringLiteral("Type"), QStringLiteral("Part number"),
                              QStringLiteral("Manufacturer"), QStringLiteral("Description"),
                              QStringLiteral("Family")};
    QByteArray data = csvRow(headers + bootColumnHeaders());
    for (const BootPart &part : parts) {
        QStringList values{QStringLiteral("boot"), part.partNumber, part.manufacturer, part.description, part.family};
        const QJsonObject object = bootPartToJson(part);
        for (const BootColumn &column : kBootColumns) {
            const QJsonValue value = object.value(QLatin1StringView(column.key));
            if (value.isArray())
                values << QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
            else if (value.isDouble())
                values << QString::number(value.toDouble(), 'g', 17);
            else if (value.isBool())
                values << (value.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
            else
                values << value.toString();
        }
        data += csvRow(values);
    }
    return data;
}

void mergeImportedParts(Library &library, const PartsCsv &imported, int *added, int *replaced)
{
    *added = 0;
    *replaced = 0;
    for (const ConnectorPart &part : imported.connectorParts) {
        const bool exists = library.connectorPart(part.partNumber);
        ++(exists ? *replaced : *added);
        putLast(library.connectorParts, part,
                [](const ConnectorPart &a, const ConnectorPart &b) { return a.partNumber == b.partNumber; });
    }
    for (const PinPart &part : imported.pinParts) {
        const bool exists = library.pinPart(part.kind, part.partNumber);
        ++(exists ? *replaced : *added);
        putLast(library.pinParts, part, [](const PinPart &a, const PinPart &b) {
            return a.kind == b.kind && a.partNumber == b.partNumber;
        });
    }
    for (const BootPart &part : imported.bootParts) {
        const bool exists = library.bootPart(part.manufacturer, part.partNumber);
        ++(exists ? *replaced : *added);
        putLast(library.bootParts, part, sameBootPart);
    }
}

} // namespace tbh::io
