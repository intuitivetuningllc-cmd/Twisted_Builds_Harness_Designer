// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CatalogPhoto.h"
#include "io/CatalogCsv.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLockFile>
#include <QMessageBox>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

#include <optional>

namespace tbh::app {
using namespace Qt::StringLiterals;
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::CatalogPhotoBatch) };

QString indexPath() { return photoFile::root() + u"/batch-index.json"_s; }
QString assetPath(const QString &hash) { return photoFile::root() + u"/batch-assets/"_s + hash + u".png"_s; }

QString digest(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool isDigest(const QString &hash)
{
    static const QRegularExpression pattern(u"\\A[0-9a-f]{64}\\z"_s);
    return pattern.match(hash).hasMatch();
}

std::optional<QJsonObject> readIndex()
{
    QFile file(indexPath());
    if (!file.exists()) return QJsonObject{};
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const auto document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? std::optional{document.object()} : std::nullopt;
}

QString viewLabel(const QString &view)
{
    if (view == u"three-quarter") return Tr::tr("Three-quarter view");
    if (view == u"wire-entry") return Tr::tr("Wire-entry photograph");
    if (view == u"mating") return Tr::tr("Mating-end photograph");
    if (view == u"side") return Tr::tr("Side view");
    if (view == u"detail") return Tr::tr("Detail view");
    return {};
}

QString permissionLabel(const QString &permission)
{
    if (permission == u"personal-use") return Tr::tr("Personal use");
    if (permission == u"owned") return Tr::tr("Owner-provided");
    if (permission == u"redistribution-approved") return Tr::tr("Redistribution permission recorded");
    return {};
}

struct Row {
    QString part, key, view;
    QJsonObject metadata;
    QString error;
    bool replace = false, duplicate = false;
};

QString localImagePath(const QDir &folder, const QString &name)
{
    if (name.isEmpty() || !QDir::isRelativePath(name) || !QUrl(name).scheme().isEmpty()) return {};
    const auto path = QFileInfo(folder.filePath(name)).canonicalFilePath();
    const auto relative = folder.relativeFilePath(path);
    if (path.isEmpty() || QDir::isAbsolutePath(relative) || relative == u".." || relative.startsWith(u"../"))
        return {};
    return path;
}

class ChangePhotoIndex final : public QUndoCommand
{
public:
    ChangePhotoIndex(QJsonObject before, QJsonObject after, QHash<QString, QString> staged,
                     QWidget *parent, std::function<void()> refresh, const QString &title)
        : QUndoCommand(title), m_before(std::move(before)), m_after(std::move(after)),
          m_staged(std::move(staged)), m_parent(parent), m_refresh(std::move(refresh)) {}
    void redo() override { apply(m_before, m_after); }
    void undo() override { apply(m_after, m_before); }

private:
    void apply(const QJsonObject &expected, const QJsonObject &next)
    {
        QDir().mkpath(photoFile::root());
        QLockFile lock(indexPath() + u".lock"_s);
        QString error;
        if (!lock.tryLock())
            error = Tr::tr("The photo library is in use. Reopen the review and retry.");
        else if (readIndex() != std::optional{expected})
            error = Tr::tr("The photo library changed. Reopen the review and retry.");
        QStringList written;
        if (error.isEmpty()) {
            for (auto it = m_staged.cbegin(); it != m_staged.cend(); ++it) {
                const auto path = assetPath(it.key());
                if (digest(photoFile::read(path)) == it.key()) continue;
                const auto bytes = photoFile::read(it.value());
                if (digest(bytes) != it.key()) {
                    error = Tr::tr("A prepared photo is unavailable. Reopen the review and retry.");
                    break;
                }
                const bool existed = QFile::exists(path);
                error = photoFile::store(path, bytes);
                if (!error.isEmpty()) break;
                if (!existed) written << path;
            }
        }
        if (error.isEmpty())
            error = photoFile::store(indexPath(), QJsonDocument(next).toJson(QJsonDocument::Compact));
        if (!error.isEmpty()) {
            for (const auto &path : written) QFile::remove(path);
            setObsolete(true);
        }
        m_staged.clear();
        lock.unlock();
        if (!error.isEmpty() && m_parent) QMessageBox::warning(m_parent, Tr::tr("Product photos"), error);
        if (m_refresh) m_refresh();
    }

    QJsonObject m_before, m_after;
    QHash<QString, QString> m_staged;
    QPointer<QWidget> m_parent;
    std::function<void()> m_refresh;
};
} // namespace

QList<CatalogPhoto> catalogBatchPhotos(const QString &key)
{
    QList<CatalogPhoto> photos;
    if (!isDigest(key) || !QFile::exists(indexPath())) return photos;
    const auto index = readIndex();
    if (!index) return photos;
    for (const auto &entry : index->value(key).toArray()) {
        const auto data = entry.toObject();
        const auto hash = data.value(u"pixels").toString();
        if (!isDigest(hash)) continue;
        const auto bytes = photoFile::read(assetPath(hash));
        if (digest(bytes) != hash) continue;
        const auto image = photoFile::decode(bytes);
        if (image.isNull()) continue;
        const auto source = data.value(u"sourceUrl").toString();
        photos.append({image, Tr::tr("Local batch photo · %1 · %2").arg(data.value(u"credit").toString(),
            permissionLabel(data.value(u"permission").toString())),
            io::catalog::isWebUrl(source) ? source : QString(), true, true, viewLabel(data.value(u"view").toString())});
    }
    return photos;
}

void removeCatalogBatchPhotos(const QString &key, QUndoStack *history, QWidget *parent,
                              const std::function<void()> &refresh)
{
    const auto current = readIndex();
    if (!history || !current || !current->contains(key)) return;
    auto next = *current;
    next.remove(key);
    history->push(new ChangePhotoIndex(*current, next, {}, parent, refresh, Tr::tr("Remove batch photos for this part")));
}

void reviewCatalogPhotoBatch(const QString &manifest, const Library &library, QUndoStack *history,
                             QWidget *parent, const std::function<void()> &refresh)
{
    const auto before = readIndex();
    QFile file(manifest);
    const auto input = file.open(QIODevice::ReadOnly) && file.size() <= photoFile::maxBytes
        ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
    const auto entries = input.value(u"photos").toArray();
    const auto title = Tr::tr("Review product photo batch");
    if (!before || !history || input.value(u"version").toInt() != 1 || entries.isEmpty()) {
        QMessageBox::warning(parent, title, !before ? Tr::tr("The saved photo index could not be read. Its contents were kept.")
            : Tr::tr("Choose a valid version 1 manifest containing at least one photo."));
        return;
    }
    QTemporaryDir staging;
    if (!staging.isValid()) {
        QMessageBox::warning(parent, title, Tr::tr("A temporary folder could not be created for photo review."));
        return;
    }
    QHash<QString, int> identities;
    for (const auto &record : io::catalog::records(library))
        ++identities[catalogPhotoKey(record)];
    const QDir folder(QFileInfo(manifest).absoluteDir().canonicalPath());
    QList<Row> rows;
    QHash<QString, qsizetype> choices;
    QHash<QString, QString> staged;
    QHash<QString, QSet<QString>> installedParts;
    for (auto part = before->constBegin(); part != before->constEnd(); ++part)
        for (const auto &image : part.value().toArray())
            installedParts[image.toObject().value(u"pixels").toString()].insert(part.key());
    QHash<QString, QList<qsizetype>> batchImages;
    for (const auto &entry : entries) {
        const auto data = entry.toObject();
        Row row;
        row.key = catalogPhotoKey(data);
        row.part = data.value(u"manufacturer").toString() + u' ' + data.value(u"partNumber").toString();
        row.view = data.value(u"view").toString();
        const auto hash = data.value(u"sha256").toString().toLower();
        const auto credit = data.value(u"credit").toString().trimmed();
        const auto permission = data.value(u"permission").toString();
        const auto scope = data.value(u"scope").toString().trimmed();
        const auto source = data.value(u"sourceUrl").toString();
        const auto local = localImagePath(folder, data.value(u"file").toString());
        QByteArray original;
        QStringList errors;
        if (row.key.isEmpty() || identities.value(row.key) == 0)
            errors << Tr::tr("No exact category, manufacturer and part number match.");
        else if (identities.value(row.key) != 1)
            errors << Tr::tr("More than one catalog record has this photo identity.");
        if (viewLabel(row.view).isEmpty())
            errors << Tr::tr("Choose a documented photo angle.");
        if (credit.isEmpty() || scope.isEmpty() || permissionLabel(permission).isEmpty()
            || (!source.isEmpty() && !io::catalog::isWebUrl(source)) || (source.isEmpty() && permission != u"owned"))
            errors << Tr::tr("Supply a credit, valid source link when applicable, permission and its scope.");
        if (!isDigest(hash))
            errors << Tr::tr("Supply the image SHA-256.");
        if (local.isEmpty())
            errors << Tr::tr("The image is missing or outside the manifest folder.");
        else {
            const QFileInfo info(local);
            if (!info.isFile() || info.size() > photoFile::maxBytes)
                errors << Tr::tr("Choose a local JPEG or PNG up to 16 MB.");
            else {
                original = photoFile::read(local);
                if (isDigest(hash) && digest(original) != hash)
                    errors << Tr::tr("The image SHA-256 differs from the manifest.");
            }
        }
        if (errors.isEmpty()) {
            QString problem;
            const auto bytes = photoFile::prepare(original, problem);
            if (!problem.isEmpty()) errors << problem;
            else {
                const auto pixels = digest(bytes);
                if (!staged.contains(pixels)) {
                    const auto path = staging.filePath(pixels + u".png"_s);
                    const auto saved = photoFile::store(path, bytes);
                    if (saved.isEmpty()) staged.insert(pixels, path);
                    else errors << saved;
                }
                row.metadata = {{u"sha256"_s, hash}, {u"pixels"_s, pixels}, {u"view"_s, row.view},
                    {u"credit"_s, credit}, {u"sourceUrl"_s, source}, {u"permission"_s, permission}, {u"scope"_s, scope}};
            }
        }
        row.error = errors.join(u'\n');
        if (row.error.isEmpty()) {
            const auto id = row.key + u'/' + row.view;
            if (choices.contains(id)) {
                auto &other = rows[choices.value(id)];
                if (other.error.isEmpty() && other.metadata == row.metadata) row.duplicate = true;
                else {
                    row.error = Tr::tr("Conflicting photos or permissions for this exact part and view.");
                    other.error = row.error;
                }
            } else {
                choices.insert(id, rows.size());
            }
            for (const auto &existing : before->value(row.key).toArray()) {
                const auto metadata = existing.toObject();
                if (metadata.value(u"view") != row.metadata.value(u"view")) continue;
                if (metadata == row.metadata) row.duplicate = true;
                else row.replace = true;
                break;
            }
            const auto pixels = row.metadata.value(u"pixels").toString();
            const auto parts = installedParts.value(pixels);
            const auto wrongPart = Tr::tr("This image is already associated with a different exact part. Verify the variant.");
            if (parts.size() > (parts.contains(row.key) ? 1 : 0)) row.error = wrongPart;
            auto &matches = batchImages[pixels];
            for (const auto match : matches) {
                if (rows[match].key == row.key) continue;
                rows[match].error = wrongPart;
                row.error = wrongPart;
            }
            matches.append(rows.size());
        }
        rows.append(std::move(row));
    }

    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *help = new QLabel(Tr::tr("Review exact parts, angles and permission before installing. Personal photos stay in front of batch photos."), &dialog);
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *table = new QTableWidget(int(rows.size()), 5, &dialog);
    table->setAccessibleName(Tr::tr("Photo batch decisions"));
    table->setHorizontalHeaderLabels({Tr::tr("Install"), Tr::tr("Exact part"), Tr::tr("View"),
        Tr::tr("Permission"), Tr::tr("Decision")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setStretchLastSection(true);
    for (int i = 0; i < rows.size(); ++i) {
        const auto &row = rows.at(i);
        auto *check = new QTableWidgetItem;
        if (row.error.isEmpty() && !row.duplicate)
            check->setCheckState(row.replace ? Qt::Unchecked : Qt::Checked);
        else
            check->setFlags(check->flags() & ~Qt::ItemIsEnabled);
        table->setItem(i, 0, check);
        table->setItem(i, 1, new QTableWidgetItem(row.part));
        table->setItem(i, 2, new QTableWidgetItem(viewLabel(row.view)));
        table->setItem(i, 3, new QTableWidgetItem(permissionLabel(row.metadata.value(u"permission").toString())));
        const auto description = !row.error.isEmpty() ? row.error : row.duplicate ? Tr::tr("Duplicate, already present or listed.")
            : row.replace ? Tr::tr("Replace existing batch view. Select explicitly.") : Tr::tr("Ready to install.");
        auto *details = new QTableWidgetItem(description);
        details->setToolTip(description + u'\n' + row.metadata.value(u"scope").toString());
        table->setItem(i, 4, details);
    }
    table->resizeColumnsToContents();
    table->resizeRowsToContents();
    layout->addWidget(table);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.resize(900, 510);
    if (dialog.exec() != QDialog::Accepted) return;

    auto next = *before;
    QHash<QString, QString> files;
    for (int i = 0; i < rows.size(); ++i) {
        const auto &row = rows.at(i);
        if (!row.error.isEmpty() || row.duplicate || table->item(i, 0)->checkState() != Qt::Checked) continue;
        QJsonArray views;
        if (row.view == u"three-quarter") views.append(row.metadata);
        for (const auto &existing : next.value(row.key).toArray())
            if (existing.toObject().value(u"view").toString() != row.view) views.append(existing);
        if (row.view != u"three-quarter") views.append(row.metadata);
        next[row.key] = views;
        const auto hash = row.metadata.value(u"pixels").toString();
        files.insert(hash, staged.value(hash));
    }
    if (next != *before)
        history->push(new ChangePhotoIndex(*before, next, std::move(files), parent, refresh, Tr::tr("Install product photo batch")));
}
} // namespace tbh::app
