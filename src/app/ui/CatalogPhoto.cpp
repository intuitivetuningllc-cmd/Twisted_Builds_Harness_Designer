// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CatalogPhoto.h"

#include "io/CatalogCsv.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleOptionButton>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

namespace tbh::app {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::CatalogPhoto) };

constexpr qint64 maxPixels = 20 * 1000 * 1000;
constexpr int storedEdge = 1600;

QString photoPath(const QString &key)
{
    return photoFile::root() + u'/' + key + u".png"_s;
}
} // namespace

namespace photoFile {
QString root()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/product-photos"_s;
}

QImage decode(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > maxBytes) return {};
    QBuffer source;
    source.setData(bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader reader(&source);
    reader.setAutoTransform(true);
    const auto format = reader.format();
    const auto size = reader.size();
    if ((format != "png" && format != "jpeg") || !size.isValid()
        || qint64(size.width()) * size.height() > maxPixels)
        return {};
    return reader.read();
}

QByteArray read(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return {};
    return file.read(maxBytes + 1);
}

QByteArray prepare(const QString &path, QString &error)
{
    const QFileInfo file(path);
    if (!file.isFile() || file.size() > maxBytes) {
        error = Tr::tr("Choose a readable local JPEG or PNG up to 16 MB.");
        return {};
    }
    return prepare(read(path), error);
}

QByteArray prepare(const QByteArray &source, QString &error)
{
    const auto image = decode(source);
    if (image.isNull()) {
        error = Tr::tr("The photo could not be read. Choose a valid JPEG or PNG up to 20 megapixels.");
        return {};
    }
    const auto bounds = QSize(storedEdge, storedEdge);
    const auto size = image.width() > storedEdge || image.height() > storedEdge
        ? image.size().scaled(bounds, Qt::KeepAspectRatio) : image.size();
    // Keep only pixels. Source filenames, EXIF and personal metadata are
    // unnecessary for the user's local association.
    QImage pixels(size, QImage::Format_ARGB32_Premultiplied);
    pixels.fill(Qt::transparent);
    QPainter painter(&pixels);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(pixels.rect(), image);
    painter.end();
    QByteArray bytes;
    QBuffer target(&bytes);
    target.open(QIODevice::WriteOnly);
    if (!pixels.save(&target, "PNG")) {
        error = Tr::tr("The photo could not be prepared. Try another file.");
        return {};
    }
    return bytes;
}

QString store(const QString &path, const QByteArray &bytes)
{
    if (bytes.isEmpty()) {
        if (!QFile::exists(path) || QFile::remove(path)) return {};
        return Tr::tr("The local photo could not be removed. Check your profile permissions.");
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return Tr::tr("The local photo could not be saved. Check free space and profile permissions.");
    return {};
}
} // namespace photoFile

namespace {
class EditPhoto final : public QUndoCommand
{
public:
    EditPhoto(QString path, QByteArray before, QByteArray after, std::function<void(QString)> notify)
        : QUndoCommand(after.isEmpty() ? Tr::tr("Remove local product photo") : Tr::tr("Change local product photo")),
          m_path(std::move(path)), m_before(std::move(before)), m_after(std::move(after)), m_notify(std::move(notify))
    {
    }
    void redo() override { apply(m_after); }
    void undo() override { apply(m_before); }

private:
    void apply(const QByteArray &bytes)
    {
        const auto error = photoFile::store(m_path, bytes);
        if (!error.isEmpty()) setObsolete(true);
        m_notify(error);
    }
    QString m_path;
    QByteArray m_before;
    QByteArray m_after;
    std::function<void(QString)> m_notify;
};

QString identityField(const QJsonObject &part, QStringView key)
{
    return part.value(key).toString().trimmed().toCaseFolded();
}
} // namespace

QString catalogPhotoKey(const QJsonObject &part)
{
    const auto maker = identityField(part, u"manufacturer");
    const auto number = identityField(part, u"partNumber");
    const auto category = identityField(part, u"category");
    if (maker.isEmpty() || number.isEmpty() || category.isEmpty()) return {};
    const auto identity = QJsonDocument(QJsonArray{category, maker, number}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
}

CatalogPhoto catalogPhoto(const QJsonObject &part)
{
    const auto key = catalogPhotoKey(part);
    if (key.isEmpty()) return {};
    if (const auto photo = photoFile::decode(photoFile::read(photoPath(key))); !photo.isNull())
        return {photo, Tr::tr("User-provided photo · stored on this computer"), {}, true, false, {}};
    if (const auto photos = catalogBatchPhotos(key); !photos.isEmpty()) return photos.first();

    // A bundled image requires a reviewed manifest entry. There is no
    // fallback to URLs or images imported with a catalog record.
    static const auto manifest = [] {
        QFile file(u":/catalog-photos/index.json"_s);
        return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).array() : QJsonArray{};
    }();
    for (const auto &entry : manifest) {
        const auto asset = entry.toObject();
        if (catalogPhotoKey(asset) != key) continue;
        const auto resource = asset.value(u"resource").toString();
        const auto credit = asset.value(u"credit").toString();
        const auto license = asset.value(u"redistribution").toString();
        const auto source = asset.value(u"sourceUrl").toString();
        if (!resource.startsWith(u":/catalog-photos/") || credit.isEmpty() || license.isEmpty()
            || !io::catalog::isWebUrl(source))
            continue;
        const auto bytes = photoFile::read(resource);
        if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != asset.value(u"sha256").toString().toLatin1())
            continue;
        return {photoFile::decode(bytes), credit + u" · "_s + license, source, false, false, {}};
    }
    return {};
}

PreviewPair::PreviewPair(QWidget *left, QWidget *right, QWidget *parent)
    : QWidget(parent), m_layout(new QBoxLayout(QBoxLayout::LeftToRight, this))
{
    // The side-by-side layout must be allowed to shrink to its stacked width.
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->addWidget(left, 1);
    m_layout->addWidget(right, 1);
}

void PreviewPair::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int sideBySideMinimum = m_layout->itemAt(0)->minimumSize().width()
        + m_layout->itemAt(1)->minimumSize().width() + m_layout->spacing();
    m_layout->setDirection(event->size().width() < std::max(400, sideBySideMinimum)
        ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

PictureButton::PictureButton(QWidget *parent) : QPushButton(parent)
{
    setAutoDefault(false);
    setMinimumHeight(92);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
}

void PictureButton::setPicture(QImage image)
{
    m_picture = std::move(image);
    update();
}

void PictureButton::paintEvent(QPaintEvent *event)
{
    if (m_picture.isNull()) {
        QPushButton::paintEvent(event);
        return;
    }
    QStyleOptionButton border;
    initStyleOption(&border);
    border.text.clear();
    QPainter painter(this);
    style()->drawControl(QStyle::CE_PushButton, &border, &painter, this);
    const QRect available = rect().adjusted(5, 5, -5, -5);
    QRect imageRect(QPoint(), m_picture.size().scaled(available.size(), Qt::KeepAspectRatio));
    imageRect.moveCenter(available.center());
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(imageRect, m_picture);
}

CatalogPhotoPane::CatalogPhotoPane(QUndoStack *history, QWidget *parent)
    : QWidget(parent), m_history(history), m_title(new QLabel(tr("Product photo"), this)),
      m_status(new QLabel(this)), m_enlarge(new PictureButton(this)),
      m_choose(new QPushButton(this)), m_remove(new QPushButton(tr("Remove photo"), this))
{
    setAccessibleName(tr("Product photo pane"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_title);
    layout->addWidget(m_enlarge, 1);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setAccessibleName(tr("Product photo status"));
    layout->addWidget(m_status);
    auto *controls = new QHBoxLayout;
    controls->addWidget(m_choose);
    controls->addWidget(m_remove);
    layout->addLayout(controls);
    layout->addStretch();
    m_choose->setAutoDefault(false);
    m_remove->setAutoDefault(false);
    m_remove->setAccessibleName(m_remove->text());
    m_enlarge->setAccessibleName(tr("Enlarge product photo"));
    connect(m_enlarge, &QPushButton::clicked, this, &CatalogPhotoPane::enlarge);
    connect(m_choose, &QPushButton::clicked, this, &CatalogPhotoPane::choose);
    connect(m_remove, &QPushButton::clicked, this, [this] {
        if (m_photo.batch) {
            removeCatalogBatchPhotos(catalogPhotoKey(m_part), m_history, this, [pane = QPointer(this)] {
                if (pane) pane->refresh();
            });
        } else {
            edit({});
        }
    });
    refresh();
}

void CatalogPhotoPane::setPart(const QJsonObject &part)
{
    m_part = part;
    refresh();
}

void CatalogPhotoPane::refresh()
{
    m_photo = catalogPhoto(m_part);
    const bool available = !m_photo.image.isNull();
    m_enlarge->setPicture(m_photo.image);
    m_enlarge->setText(available ? tr("Enlarge product photo") : QString());
    m_enlarge->setEnabled(available);
    m_enlarge->setVisible(available);
    // Keep the pane heading at the top when there is no thumbnail to fill it.
    auto *column = static_cast<QVBoxLayout *>(layout());
    column->setStretch(column->count() - 1, available ? 0 : 1);
    m_status->setText(available ? m_photo.credit : tr("Product photo unavailable"));
    m_choose->setText(m_photo.batch ? tr("Choose personal override…")
        : m_photo.local ? tr("Replace local photo…") : tr("Choose local photo…"));
    m_remove->setText(m_photo.batch ? tr("Remove batch photos") : tr("Remove photo"));
    m_remove->setAccessibleName(m_remove->text());
    m_choose->setAccessibleName(m_choose->text());
    m_choose->setToolTip(tr("Photo changes are saved on this computer and can be undone in Parts Library."));
    m_choose->setVisible(m_history && !catalogPhotoKey(m_part).isEmpty());
    m_remove->setVisible(m_history && m_photo.local);
}

void CatalogPhotoPane::choose()
{
    const auto path = QFileDialog::getOpenFileName(this, tr("Choose photo of %1").arg(m_part.value(u"partNumber").toString()),
        {}, tr("JPEG and PNG photos (*.jpg *.jpeg *.png)"));
    if (path.isEmpty()) return;
    QString error;
    const auto bytes = photoFile::prepare(path, error);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Product photo"), error);
        return;
    }
    edit(bytes);
}

void CatalogPhotoPane::edit(const QByteArray &bytes)
{
    const auto key = catalogPhotoKey(m_part);
    if (!m_history || key.isEmpty()) return;
    const auto path = photoPath(key);
    const auto before = photoFile::read(path);
    if (before == bytes) return;
    m_history->push(new EditPhoto(path, before, bytes, [pane = QPointer(this)](const QString &error) {
        if (!pane) return;
        if (!error.isEmpty()) QMessageBox::warning(pane, tr("Product photo"), error);
        pane->refresh();
    }));
}

void CatalogPhotoPane::enlarge()
{
    if (m_photo.image.isNull()) return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Product photo — %1 %2").arg(m_part.value(u"manufacturer").toString(),
        m_part.value(u"partNumber").toString()));
    dialog.setWindowFlag(Qt::WindowMaximizeButtonHint, true);
    auto *layout = new QVBoxLayout(&dialog);
    auto views = catalogBatchPhotos(catalogPhotoKey(m_part));
    if (!m_photo.batch || views.isEmpty()) views.prepend(m_photo);
    auto *choice = new QComboBox(&dialog);
    choice->setAccessibleName(tr("Product photo view"));
    for (const auto &view : views)
        choice->addItem(view.view.isEmpty() ? tr("Primary photo") : view.view);
    choice->setVisible(views.size() > 1);
    layout->addWidget(choice);
    auto *photo = new PictureButton(&dialog);
    photo->setFocusPolicy(Qt::NoFocus);
    photo->setAccessibleName(tr("Product photograph"));
    layout->addWidget(photo, 1);
    auto *credit = new QLabel(&dialog);
    credit->setWordWrap(true);
    const auto showView = [&](int index) {
        const auto &view = views.at(index);
        photo->setPicture(view.image);
        credit->setTextFormat(view.sourceUrl.isEmpty() ? Qt::PlainText : Qt::RichText);
        credit->setText(view.sourceUrl.isEmpty() ? view.credit
            : u"<a href=\"%1\">%2</a>"_s.arg(view.sourceUrl.toHtmlEscaped(), view.credit.toHtmlEscaped()));
        credit->setOpenExternalLinks(!view.sourceUrl.isEmpty());
    };
    connect(choice, &QComboBox::currentIndexChanged, &dialog, showView);
    if (!views.isEmpty()) showView(0);
    layout->addWidget(credit);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.resize(760, 550);
    dialog.exec();
}
} // namespace tbh::app
