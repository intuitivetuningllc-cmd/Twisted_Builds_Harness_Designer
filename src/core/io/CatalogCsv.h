// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QJsonArray>
#include <optional>

namespace tbh::io::catalog {

inline constexpr int schemaVersion = 1;

struct Type {
    const char *category;
    const char *name;
    const char *nativeArray = nullptr;
    const char *nativeKind = nullptr;
};

enum class ValueType { Text, Number, Integer, Array, Object, Boolean, Url };

struct Field {
    const char *key;
    const char *header;
    ValueType type = ValueType::Text;
    const char *categories = ""; // space-separated; empty applies to all
    const char *description = "";
    const char *tokens = ""; // space-separated, exact values
    bool required = false;
};

const std::vector<Type> &types();
const std::vector<Field> &fields();
bool applies(const Field &field, const QString &category);
bool isWebUrl(const QString &text);
QString fieldText(const QJsonValue &value);
QJsonValue fieldValue(const Field &field, const QString &text);
QString recordError(const QJsonObject &record);
QByteArray csvTemplate(const QString &category = {});
QByteArray dataDictionary(const QString &category = {});
QByteArray researchInstructions(const QString &category = {});
std::optional<QByteArray> templateArchive(QString *error);
QByteArray exportCsv(const Library &library, const QString &category = {});

enum class Change { Add, Duplicate, Conflict, Locked, Invalid };

struct Row {
    int line;
    Change change;
    QJsonObject incoming;
    QJsonObject existing;
    QString message;
};

struct Preview {
    QString error;
    QString packVersion;
    std::vector<Row> rows;
    int skipped = 0; // rows omitted from a missing-only review
    int rejected = 0;
};

// Comparison is against a snapshot of the library. Conflicts keep their existing
// value unless their source line is explicitly selected. Locked entries never change.
Preview previewCsv(const QByteArray &data, const Library &library);
Preview previewPack(const QByteArray &data, const Library &library);
Library apply(const Library &library, const Preview &preview, const QList<int> &replaceLines = {});
std::vector<QJsonObject> records(const Library &library);
QString identity(const QJsonObject &record);
// Lower scores rank first. A missing result means no match. Search normalization
// is independent of the persistent identity used for imports and project references.
std::optional<int> searchRelevance(const QJsonObject &record, const QString &query);

} // namespace tbh::io::catalog
