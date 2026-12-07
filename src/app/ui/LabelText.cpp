// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LabelText.h"

#include <QEvent>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QGlyphRun>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMimeData>
#include <QPainter>
#include <QRawFont>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextOption>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace tbh::app {

QString normalizeLabelText(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(u'\r', u'\n');
    text.replace(QChar(0x2028), u'\n');
    text.replace(QChar(0x2029), u'\n');
    return text;
}

LabelTextEdit::LabelTextEdit(QWidget *parent) : CommitTextEdit(parent)
{
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTabChangesFocus(true);
    const QFontMetricsF metrics(font());
    setTabStopDistance(metrics.horizontalAdvance(QStringLiteral("    ")));
    const int height = qCeil(metrics.lineSpacing() * 3) + 2 * frameWidth() + 22;
    setMinimumHeight(height);
    setMaximumHeight(height + 18);
    setAccessibleName(tr("Label text"));
    setToolTip(tr("Enter inserts a hard line break; Tab moves to the next control. Pasted tabs are preserved (four-space tab stops)."));
}

QString LabelTextEdit::labelText() const
{
    // toRawText retains non-breaking spaces; normalize paragraph separators.
    return normalizeLabelText(document()->toRawText());
}

void LabelTextEdit::setLabelTextIfDifferent(const QString &text)
{
    const auto normalized = normalizeLabelText(text);
    if (labelText() != normalized)
        setPlainText(normalized);
    document()->setModified(false);
}

bool LabelTextEdit::event(QEvent *event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter
            || key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo)) {
            event->accept();
            return true;
        }
    }
    return CommitTextEdit::event(event);
}

void LabelTextEdit::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        insertPlainText(QStringLiteral("\n"));
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        event->ignore(); // let the enclosing dialog reject its draft
        return;
    }
    CommitTextEdit::keyPressEvent(event);
}

void LabelTextEdit::insertFromMimeData(const QMimeData *source)
{
    if (source && source->hasText())
        insertPlainText(normalizeLabelText(source->text()));
}

HardLineLayout::HardLineLayout(const QString &text, const QFont &font, const QPaintDevice *device)
{
    const QFontMetricsF metrics(font, device);
    QTextOption option(Qt::AlignLeft | Qt::AlignAbsolute);
    option.setWrapMode(QTextOption::NoWrap);
    option.setFlags(QTextOption::IncludeTrailingSpaces);
    option.setTabStopDistance(std::max<qreal>(1, metrics.horizontalAdvance(QStringLiteral("    "))));
    for (const auto &hardLine : normalizeLabelText(text).split(u'\n', Qt::KeepEmptyParts)) {
        qreal left = 0, right = 0, top = 0, bottom = std::max<qreal>(1, metrics.lineSpacing());
        std::unique_ptr<QTextLayout> layout;
        if (!hardLine.isEmpty()) {
            layout = std::make_unique<QTextLayout>(hardLine, font, device);
            layout->setTextOption(option);
            layout->setCacheEnabled(true);
            layout->beginLayout();
            auto line = layout->createLine();
            if (line.isValid()) {
                // Natural width, unconstrained by any widget/viewport.
                line.setNumColumns(hardLine.size());
                line.setLeadingIncluded(true);
                line.setPosition(QPointF(0, 0));
                right = std::max(line.naturalTextWidth(), line.horizontalAdvance());
                bottom = std::max(bottom, line.height());
            }
            layout->endLayout();
            for (const auto &run : layout->glyphRuns()) {
                const auto raw = run.rawFont();
                if (!raw.isValid()) {
                    m_missingGlyphs = true;
                    continue;
                }
                if (!raw.familyName().isEmpty() && !m_families.contains(raw.familyName()))
                    m_families.append(raw.familyName());
                const auto glyphs = run.glyphIndexes();
                const auto positions = run.positions();
                for (qsizetype i = 0; i < std::min(glyphs.size(), positions.size()); ++i) {
                    m_missingGlyphs |= glyphs[i] == 0;
                    const QRectF ink = raw.boundingRect(glyphs[i]).translated(positions[i]);
                    if (ink.isEmpty()) continue;
                    left = std::min(left, ink.left());
                    right = std::max(right, ink.right());
                    top = std::min(top, ink.top());
                    bottom = std::max(bottom, ink.bottom());
                }
            }
        }
        m_rows.push_back({std::move(layout), QPointF(-left, m_size.height() - top)});
        m_size.setWidth(std::max(m_size.width(), right - left));
        m_size.setHeight(m_size.height() + bottom - top);
    }
}

HardLineLayout::~HardLineLayout() = default;

void HardLineLayout::draw(QPainter &painter, QPointF origin) const
{
    for (const auto &row : m_rows)
        if (row.layout)
            row.layout->draw(&painter, origin + row.origin);
}

LabelTextSuggestion suggestLabelText(const QString &text, const QString &family, double points)
{
    LabelTextSuggestion result;
    if (family.isEmpty() || !std::isfinite(points) || points < 1 || points > 300)
        return result;
    constexpr double dpi = 720;
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(qRound(dpi / 0.0254));
    device.setDotsPerMeterY(qRound(dpi / 0.0254));
    QFont requested(family);
    requested.setPointSizeF(points);
    requested.setStyle(QFont::StyleNormal);
    requested.setWeight(QFont::Normal);
    requested.setHintingPreference(QFont::PreferNoHinting);
    const QFont font(requested, &device);
    result.resolvedFamily = QFontInfo(font).family();
    const HardLineLayout layout(text, font, &device);
    const auto size = layout.size();
    result.sizeMm = QSizeF(size.width() * 25.4 / dpi, size.height() * 25.4 / dpi);
    result.glyphFamilies = layout.glyphFamilies();
    result.missingGlyphs = layout.missingGlyphs();
    result.usable = !text.trimmed().isEmpty() && !result.missingGlyphs
        && result.sizeMm.width() > 0 && result.sizeMm.height() > 0;
    // Render precisely the shaped rows used for the measurements, at a
    // bounded, explicitly nonphysical preview scale. No wrapping or font change.
    const qreal scale = std::min({1.0, 880.0 / std::max<qreal>(1, size.width()),
        216.0 / std::max<qreal>(1, size.height())});
    result.preview = QImage(qMax(16, qCeil(size.width() * scale) + 12),
        qMax(16, qCeil(size.height() * scale) + 12), QImage::Format_ARGB32_Premultiplied);
    result.preview.fill(Qt::white);
    QPainter painter(&result.preview);
    painter.setPen(Qt::black);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.translate(6, 6);
    painter.scale(scale, scale);
    layout.draw(painter, QPointF());
    painter.end();
    return result;
}

} // namespace tbh::app
