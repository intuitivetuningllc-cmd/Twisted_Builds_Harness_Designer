// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "calc/WireLength.h"
#include "model/HarnessModel.h"

#include <QListWidget>

namespace tbh::app {

class Document;
class SchematicScene;

struct ProblemDestination {
    bool layout = false;
    QString sheetId;
    EntityKind kind = EntityKind::Wire;
    QString id;
    std::optional<QPointF> position;
    QString location;
};
ProblemDestination locateProblem(const HarnessModel &model, const calc::Problem &problem, const SchematicScene *scene = nullptr);

// Lists calc::findProblems() for the open harness, refreshed after every change.
class ProblemsPanel : public QListWidget
{
    Q_OBJECT

public:
    explicit ProblemsPanel(Document *document, QWidget *parent = nullptr, SchematicScene *scene = nullptr);

signals:
    void countChanged(int count);
    void problemActivated(tbh::calc::Problem::Kind kind, const QString &itemId, const QString &layerId);
    void protectionReviewRequested(const QString &segmentId, const QString &layerId);

private:
    void scheduleRefresh();
    void refresh();

    Document *m_document;
    SchematicScene *m_scene;
    bool m_pending = false;
};

} // namespace tbh::app
