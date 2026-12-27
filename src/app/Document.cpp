// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics/LocalDiagnostics.h"
#include "Document.h"
#include "calc/Protection.h"

#include "Preferences.h"
#include "io/TbhFile.h"
#include "io/Interchange.h"
#include "model/Library.h"

#include <algorithm>

namespace tbh::app {

Document::Document(QObject *parent)
    : QObject(parent)
{
    connect(&m_undoStack, &QUndoStack::cleanChanged, this,
            [this](bool clean) { emit modifiedChanged(!clean || m_recovered); });
    connect(&m_model, &HarnessModel::harnessReset, this, [this] { setConstructionPreview(nullptr); });
    newHarness();
}

void Document::setConstructionPreview(const calc::ConstructionPlan *plan)
{
    if (!plan && !m_constructionPreview) return;
    m_previewSleeveConflicts.clear();
    if (plan) {
        m_constructionPreview = *plan;
        const auto &h=m_model.harness();
        const auto &library=m_model.library();
        for (const auto &run : plan->runs) for (const auto &segment : h.layoutSegments)
            if (run.segmentIds.contains(segment.id) && !segment.sleevingId.isEmpty()) {
                const auto review=calc::reviewPrimarySleeve(segment,library,{run.bareOdMm,int(run.wireIds.size()),{}},
                    h.settings.sleevingDiameterMarginPercent);
                if (review.assigned && review.stack.primaryFit!=calc::SleevingFit::Fits)
                    m_previewSleeveConflicts.insert(segment.id);
            }
    } else m_constructionPreview.reset();
    m_constructionPreviewStale = false;
    emit constructionPreviewChanged();
}

void Document::invalidateConstructionPreview()
{
    if (!m_constructionPreview || m_constructionPreviewStale) return;
    m_constructionPreviewStale = true;
    emit constructionPreviewChanged();
}

Document::~Document()
{
    // The undo stack clears itself when destroyed, which would emit cleanChanged (and so
    // modifiedChanged) to receivers, such as the main window, that may already be gone.
    m_undoStack.blockSignals(true);
}

void Document::newHarness()
{
    setRecovered(false);
    Harness harness;
    harness.settings.cutLengthAdderPercent = 20.0;
    harness.info.name = tr("Untitled harness");
    harness.info.units = preferences::defaultUnits();
    harness.createdAt = QDateTime::currentDateTimeUtc();
    m_undoStack.clear();
    m_model.reset(std::move(harness));
    setFilePath({});
}

bool Document::open(const QString &path, QString *error)
{
    diagnostics::Span operation(u"project.open");
    auto harness = io::readTbhFile(path, error);
    if (!harness)
        return false;
    m_undoStack.clear();
    m_model.reset(std::move(*harness));
    setFilePath(path);
    setRecovered(false);
    return true;
}

bool Document::openRecovered(const QString &recoveryPath, const QString &originalPath, QString *error)
{
    if (!open(recoveryPath, error))
        return false;
    setFilePath(originalPath);
    setRecovered(true);
    return true;
}

Harness Document::snapshot() const
{
    // Embed the library entries this harness uses so it opens the same elsewhere.
    Harness harness = m_model.harness();
    Library embedded = usedLibraryEntries(harness, m_model.library());
    for (const auto &part : harness.library.catalogParts) {
        const QString ref = catalogReference(part);
        if (std::none_of(embedded.catalogParts.begin(), embedded.catalogParts.end(),
                         [&](const auto &entry) { return catalogReference(entry) == ref; }))
            embedded.catalogParts.push_back(part);
    }
    embedded.catalogVersions = std::move(harness.library.catalogVersions);
    embedded.libraryExtra = std::move(harness.library.libraryExtra);
    harness.library = std::move(embedded);
    return harness;
}

bool Document::writeCopy(const QString &path, QString *error) const
{
    return io::writeTbhFile(path,snapshot(),error);
}

bool Document::exportInterchange(const QString &path, QString *error) const
{
    return io::interchange::write(path,io::interchange::exportProject(snapshot()),error);
}

void Document::importInterchange(Harness harness)
{
    m_undoStack.clear();
    m_model.reset(std::move(harness));
    setFilePath({});
    setRecovered(true);
}

bool Document::saveAs(const QString &path, QString *error)
{
    if (!writeCopy(path, error))
        return false;
    m_undoStack.setClean();
    setFilePath(path);
    setRecovered(false);
    return true;
}

void Document::setRecovered(bool recovered)
{
    if (m_recovered == recovered)
        return;
    const bool wasModified = isModified();
    m_recovered = recovered;
    if (isModified() != wasModified)
        emit modifiedChanged(isModified());
}

void Document::setFilePath(const QString &path)
{
    if (m_filePath == path)
        return;
    m_filePath = path;
    emit filePathChanged();
}

} // namespace tbh::app
