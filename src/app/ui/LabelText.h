// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui/properties/PanelWidgets.h"

#include <QFont>
#include <QImage>
#include <QSizeF>
#include <QStringList>
#include <memory>
#include <vector>

class QPainter;
class QPaintDevice;
class QTextLayout;
class QMimeData;

namespace tbh::app {

QString normalizeLabelText(QString text);

// Hard-line plain text, preserving intentional whitespace and editor-local undo.
class LabelTextEdit : public CommitTextEdit
{
    Q_OBJECT
public:
    explicit LabelTextEdit(QWidget *parent = nullptr);
    QString labelText() const;
    void setLabelTextIfDifferent(const QString &text);
protected:
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void insertFromMimeData(const QMimeData *source) override;
};

// Same shaped hard-line layout for measurement and painting. Width is the
// largest individual line's advance/ink envelope; each line has its own
// full vertical pitch plus any glyph extents outside that pitch.
class HardLineLayout
{
public:
    HardLineLayout(const QString &text, const QFont &font, const QPaintDevice *device = nullptr);
    ~HardLineLayout();
    QSizeF size() const { return m_size; }
    QStringList glyphFamilies() const { return m_families; }
    bool missingGlyphs() const { return m_missingGlyphs; }
    void draw(QPainter &painter, QPointF origin) const;
private:
    struct Row {
        std::unique_ptr<QTextLayout> layout;
        QPointF origin;
    };
    std::vector<Row> m_rows;
    QSizeF m_size{0, 0};
    QStringList m_families;
    bool m_missingGlyphs = false;
};

struct LabelTextSuggestion
{
    QSizeF sizeMm;
    QString resolvedFamily;
    QStringList glyphFamilies;
    bool usable = false;
    bool missingGlyphs = false;
    QImage preview;
};

// Physical metrics use a fixed 720 dpi paint device, not a screen, and a
// regular point-size font. Preview fits a fixed image without reflow.
LabelTextSuggestion suggestLabelText(const QString &text, const QString &family, double points);

} // namespace tbh::app
