// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QJsonObject>
#include <QPushButton>
#include <QWidget>
#include <functional>

namespace tbh { struct Library; }
class QBoxLayout;
class QLabel;
class QUndoStack;

namespace tbh::app {

class PictureButton;

struct CatalogPhoto {
    QImage image;
    QString credit;
    QString sourceUrl;
    bool local = false;
    bool batch = false;
    QString view;
};

// Product photos are keyed by category, exact maker and complete ordering
// number, in the local profile outside both the catalog and project formats.
QString catalogPhotoKey(const QJsonObject &part);
CatalogPhoto catalogPhoto(const QJsonObject &part);
QList<CatalogPhoto> catalogBatchPhotos(const QString &key);
void reviewCatalogPhotoBatch(const QString &manifest, const Library &library, QUndoStack *history,
                             QWidget *parent, const std::function<void()> &refresh);
void removeCatalogBatchPhotos(const QString &key, QUndoStack *history, QWidget *parent,
                              const std::function<void()> &refresh);

namespace photoFile {
inline constexpr qint64 maxBytes = 16 * 1024 * 1024;
QString root();
QImage decode(const QByteArray &bytes);
QByteArray read(const QString &path);
QByteArray prepare(const QString &path, QString &error);
QByteArray prepare(const QByteArray &source, QString &error);
QString store(const QString &path, const QByteArray &bytes);
}

class PreviewPair final : public QWidget
{
public:
    PreviewPair(QWidget *left, QWidget *right, QWidget *parent);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QBoxLayout *m_layout;
};

class CatalogPhotoPane final : public QWidget
{
    Q_OBJECT
public:
    explicit CatalogPhotoPane(QUndoStack *history, QWidget *parent);
    void setPart(const QJsonObject &part);

private:
    void refresh();
    void choose();
    void edit(const QByteArray &bytes);
    void enlarge();

    QUndoStack *m_history;
    QJsonObject m_part;
    CatalogPhoto m_photo;
    QLabel *m_title;
    QLabel *m_status;
    PictureButton *m_enlarge;
    QPushButton *m_choose;
    QPushButton *m_remove;
};

// Shared thumbnail painting for photographs and verified design geometry.
class PictureButton final : public QPushButton
{
public:
    explicit PictureButton(QWidget *parent);
    void setPicture(QImage image);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QImage m_picture;
};

} // namespace tbh::app
