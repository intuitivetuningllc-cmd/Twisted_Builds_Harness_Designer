// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/ProblemsPanel.h"

#include "Document.h"
#include "model/DrawingZones.h"
#include "model/Queries.h"

#include <QStyle>
#include <QTimer>

namespace tbh::app {

ProblemsPanel::ProblemsPanel(Document *document, QWidget *parent)
    : QListWidget(parent)
    , m_document(document)
{
    setWordWrap(true);
    HarnessModel *model = document->model();
    connect(model, &HarnessModel::harnessReset, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::entityAdded, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::entityChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::entityRemoved, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::settingsChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::libraryChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::placementChanged, this, &ProblemsPanel::scheduleRefresh);
    connect(model, &HarnessModel::sheetsChanged, this, &ProblemsPanel::scheduleRefresh);
    auto activate = [this](QListWidgetItem *item) {
        emit problemActivated(calc::Problem::Kind(item->data(Qt::UserRole).toInt()),
                              item->data(Qt::UserRole + 1).toString());
    };
    connect(this, &QListWidget::itemClicked, this, activate);
    connect(this, &QListWidget::itemActivated, this, [this, activate](QListWidgetItem *item) {
        activate(item);
        const QString layer = item->data(Qt::UserRole + 2).toString();
        if (!layer.isEmpty())
            emit protectionReviewRequested(item->data(Qt::UserRole + 1).toString(), layer);
    });
    refresh();
}

void ProblemsPanel::scheduleRefresh()
{
    if (m_pending)
        return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        refresh();
    });
}

void ProblemsPanel::refresh()
{
    clear();
    const auto problems = calc::findProblems(m_document->model()->harness(), m_document->model()->library());
    const auto &harness = m_document->model()->harness();
    const QIcon icon = style()->standardIcon(QStyle::SP_MessageBoxWarning);
    for (const calc::Problem &p : problems) {
        QString location;
        if (const auto *segment = m_document->model()->find<LayoutSegment>(p.itemId)) {
            if (const auto frame = drawingFrame(harness.settings, QStringLiteral("layout"))) {
                const auto zones = layoutBranchZones(harness, *segment, *frame);
                location = zones.isEmpty() ? tr("Layout: outside drawing frame")
                                           : tr("Layout branch zones: %1").arg(zones.join(QStringLiteral(", ")));
            }
        } else if (m_document->model()->find<Connector>(p.itemId)) {
            QStringList refs;
            for (int i = 0; i < int(harness.schematic.sheets.size()); ++i) {
                const auto &sheet = harness.schematic.sheets[size_t(i)];
                const auto pos = harness.schematic.positionOn(p.itemId, sheet.id);
                const auto frame = drawingFrame(harness.settings, schematicZoneKey(sheet.id));
                if (frame && pos) {
                    const auto zone = zoneAt(*frame, *pos);
                    if (!zone.isEmpty())
                        refs << sheetDisplayName(harness.schematic, i) + u' ' + zone;
                }
            }
            if (!refs.isEmpty())
                location = tr("Schematic: %1").arg(refs.join(QStringLiteral(", ")));
        }
        auto *item = new QListWidgetItem(icon, location.isEmpty() ? p.message : location + u'\n' + p.message, this);
        item->setData(Qt::UserRole, int(p.kind));
        item->setData(Qt::UserRole + 1, p.itemId);
        if (!p.layerId.isEmpty()) {
            item->setData(Qt::UserRole + 2, p.layerId);
            item->setToolTip(tr("Click to focus the branch. Activate to review this protection layer."));
        }
    }
    emit countChanged(int(problems.size()));
}

} // namespace tbh::app
