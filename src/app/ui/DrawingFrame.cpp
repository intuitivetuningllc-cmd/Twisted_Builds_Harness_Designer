// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DrawingFrame.h"

#include "Document.h"
#include "commands/HarnessCommands.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPainter>
#include <QSpinBox>

namespace tbh::app {
namespace {
class Tr {
    Q_DECLARE_TR_FUNCTIONS(tbh::app::DrawingFrame)
};
}

void paintDrawingFrame(QPainter *painter, const DrawingFrame &frame)
{
    painter->save();
    const QRectF rect = frame.rect;
    QPen pen(QColor(116, 132, 150), 1);
    pen.setCosmetic(true);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(rect);
    QFont font = painter->font();
    font.setPixelSize(16);
    painter->setFont(font);
    for (int i = 0; i < frame.columns; ++i) {
        const double w = rect.width() / frame.columns;
        const double x = rect.x() + i * w;
        painter->drawText(QRectF(x, rect.top() - 22, w, 20), Qt::AlignCenter, QString::number(i + 1));
        if (frame.internalLines && i)
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    }
    for (int i = 0; i < frame.rows; ++i) {
        const double h = rect.height() / frame.rows;
        const double y = rect.y() + i * h;
        painter->drawText(QRectF(rect.left() - 36, y, 34, h), Qt::AlignCenter, zoneRowName(i));
        if (frame.internalLines && i)
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
    painter->restore();
}

void editDrawingFrame(Document *document, const QString &key, const QRectF &items, QWidget *parent)
{
    auto *model = document->model();
    auto current = drawingFrame(model->harness().settings, key);
    QRectF initial = items.isEmpty() ? QRectF(-100, -100, 1200, 900) : items.adjusted(-60, -60, 60, 60);
    auto frame = current.value_or(DrawingFrame{initial});
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr::tr("Drawing coordinate frame"));
    auto *form = new QFormLayout(&dialog);
    auto *enabled = new QCheckBox(Tr::tr("Show and print drawing coordinates"), &dialog);
    enabled->setChecked(current.has_value());
    form->addRow(enabled);
    const auto field = [&](const QString &label, int min, int max, int value) {
        auto *input = new QSpinBox(&dialog);
        input->setRange(min, max);
        input->setValue(value);
        form->addRow(label, input);
        return input;
    };
    auto *x = field(Tr::tr("Origin X (drawing units)"), -100000, 100000, qRound(frame.rect.x()));
    auto *y = field(Tr::tr("Origin Y (drawing units)"), -100000, 100000, qRound(frame.rect.y()));
    auto *w = field(Tr::tr("Frame width (drawing units)"), 100, 100000, qRound(frame.rect.width()));
    auto *h = field(Tr::tr("Frame height (drawing units)"), 100, 100000, qRound(frame.rect.height()));
    auto *rows = field(Tr::tr("Lettered rows"), 1, 100, frame.rows);
    auto *columns = field(Tr::tr("Numbered columns"), 1, 100, frame.columns);
    auto *lines = new QCheckBox(Tr::tr("Internal coordinate lines"), &dialog);
    lines->setChecked(frame.internalLines);
    form->addRow(lines);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Settings updated = model->harness().settings;
    const DrawingFrame edited{QRectF(x->value(), y->value(), w->value(), h->value()), rows->value(), columns->value(), lines->isChecked()};
    setDrawingFrame(updated, key, enabled->isChecked() ? std::optional(edited) : std::nullopt);
    if (updated != model->harness().settings)
        document->undoStack()->push(new SetHarnessSettingsCommand(model, updated));
}
} // namespace tbh::app
