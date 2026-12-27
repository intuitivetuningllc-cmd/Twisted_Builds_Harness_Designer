// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QJsonArray>
#include <QHash>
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
enum class VerificationStatus { Unreviewed, SourceBacked, Conflict, LegacyReviewed, Unknown };
VerificationStatus verificationStatus(const QJsonObject &record);
struct SourceProvenance {
    QString title, authority, kind, documentNumber, revision, publicationDate, locator, accessStatus, reviewedAt;
    QString currentUrl, url;
    QStringList fields, alternateUrls;
};
std::vector<SourceProvenance> sourceProvenance(const QJsonObject &record);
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
    bool userLabelOnly = false;
    bool replaceUserLabel = false;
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
Preview previewCsv(const QByteArray &data, const Library &library, bool personalNames = true);
Preview previewPack(const QByteArray &data, const Library &library);
Library apply(const Library &library, const Preview &preview, const QList<int> &replaceLines = {});
std::vector<QJsonObject> records(const Library &library);
// Presentation only. Exports/imports use records() and retain all original identities.
struct CatalogPresentation {
    std::vector<QJsonObject> rows;
    QHash<QString, QJsonArray> nativeAlternatives;
};
CatalogPresentation presentation(const Library &library);
QString identity(const QJsonObject &record);
// Personal names belong to a stable record identity. A stored empty name
// explicitly clears a label carried by an older row or project snapshot.
QJsonObject withUserLabel(const Library &library, QJsonObject record);
void setUserLabel(Library &library, const QJsonObject &record, const QString &label);
// Lower scores rank first. A missing result means no match. Search normalization
// is independent of the persistent identity used for imports and project references.
std::optional<int> searchRelevance(const QJsonObject &record, const QString &query);

} // namespace tbh::io::catalog
