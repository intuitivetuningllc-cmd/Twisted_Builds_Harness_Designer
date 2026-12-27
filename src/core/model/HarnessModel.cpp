// SPDX-License-Identifier: GPL-3.0-or-later
#include "model/HarnessModel.h"

#include "io/CatalogCsv.h"
#include "model/Library.h"

#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <algorithm>

namespace tbh {

namespace {

Library effectiveLibrary(const Library &user, const Harness &harness)
{
    const auto &project = harness.library;
    Library resolved = mergeLibraries(user, project);
    QHash<QString, const QJsonObject *> pinned;
    for (const auto &part : project.catalogParts)
        pinned.insert(catalogReference(part), &part);
    for (auto &part : resolved.catalogParts) {
        if (const auto *snapshot = pinned.value(catalogReference(part)))
            part = *snapshot;
        part = io::catalog::withUserLabel(user, std::move(part));
    }
    addCatalogSelectorParts(resolved);
    // The original native seed (0b0fa30:resources/default-library/library.json).
    // Recover only a referenced, absent generic record; never infer a manufacturer
    // or overwrite an embedded/user record, and never add it to the user library.
    const QString legacy = QStringLiteral("seed-hs2-1-2");
    bool referenced = false;
    for (const auto &s : harness.layoutSegments) {
        referenced |= s.sleevingId == legacy;
        for (const auto &layer : s.protectionLayers)
            referenced |= layer.sleevingId == legacy;
    }
    for (const auto &a : harness.accessories)
        referenced |= a.coverSleevingId == legacy;
    if (referenced && !resolved.sleeving(legacy)) {
        Sleeving seed{legacy, QStringLiteral("Heat shrink 2:1"), SleevingKind::HeatShrink,
                      QStringLiteral("1/2 in"), 12.7, 6.35, true, {}};
        seed.extra.insert(QStringLiteral("legacySeedSource"),
                          QStringLiteral("0b0fa30:resources/default-library/library.json"));
        resolved.sleevings.push_back(seed);
    }
    return resolved;
}

} // namespace

template<>
std::vector<SensorDevice> &HarnessModel::items<SensorDevice>() { return m_harness.sensors; }
template<>
const std::vector<SensorDevice> &HarnessModel::items<SensorDevice>() const { return m_harness.sensors; }
template<>
std::vector<Connector> &HarnessModel::items<Connector>() { return m_harness.connectors; }
template<>
std::vector<Wire> &HarnessModel::items<Wire>() { return m_harness.wires; }
template<>
std::vector<Splice> &HarnessModel::items<Splice>() { return m_harness.splices; }
template<>
std::vector<FreeEnd> &HarnessModel::items<FreeEnd>() { return m_harness.freeEnds; }
template<>
const std::vector<FreeEnd> &HarnessModel::items<FreeEnd>() const { return m_harness.freeEnds; }
template<>
std::vector<LayoutNode> &HarnessModel::items<LayoutNode>() { return m_harness.layoutNodes; }
template<>
std::vector<LayoutSegment> &HarnessModel::items<LayoutSegment>() { return m_harness.layoutSegments; }
template<>
std::vector<Note> &HarnessModel::items<Note>() { return m_harness.notes; }
template<>
const std::vector<Note> &HarnessModel::items<Note>() const { return m_harness.notes; }
template<>
std::vector<BomExtra> &HarnessModel::items<BomExtra>() { return m_harness.bomExtras; }
template<>
std::vector<LayoutAccessory> &HarnessModel::items<LayoutAccessory>() { return m_harness.accessories; }
template<>
const std::vector<LayoutAccessory> &HarnessModel::items<LayoutAccessory>() const { return m_harness.accessories; }
template<>
std::vector<Cable> &HarnessModel::items<Cable>() { return m_harness.cables; }
template<>
const std::vector<Cable> &HarnessModel::items<Cable>() const { return m_harness.cables; }
template<>
const std::vector<BomExtra> &HarnessModel::items<BomExtra>() const { return m_harness.bomExtras; }
template<>
const std::vector<LayoutNode> &HarnessModel::items<LayoutNode>() const { return m_harness.layoutNodes; }
template<>
const std::vector<LayoutSegment> &HarnessModel::items<LayoutSegment>() const { return m_harness.layoutSegments; }
template<>
const std::vector<Connector> &HarnessModel::items<Connector>() const { return m_harness.connectors; }
template<>
const std::vector<Wire> &HarnessModel::items<Wire>() const { return m_harness.wires; }
template<>
const std::vector<Splice> &HarnessModel::items<Splice>() const { return m_harness.splices; }

HarnessModel::HarnessModel(QObject *parent)
    : QObject(parent)
{
}

void HarnessModel::reset(Harness harness)
{
    m_harness = std::move(harness);
    m_library = effectiveLibrary(m_userLibrary, m_harness);
    emit harnessReset();
}

void HarnessModel::setUserLibrary(Library library)
{
    // Keep source data for selected parts if a subsequent catalog edit removes them.
    Library snapshot = usedLibraryEntries(m_harness, m_library);
    QSet<QString> incoming;
    for (const auto &record : library.catalogParts)
        incoming.insert(catalogReference(record));
    std::erase_if(snapshot.catalogParts, [&](const auto &record) { return incoming.contains(catalogReference(record)); });
    const auto stillAvailable = [&](const auto &part) {
        const QString ref = part.extra.value(u"catalogRef").toString();
        return ref.isEmpty() || incoming.contains(ref);
    };
    std::erase_if(snapshot.wireTypes, stillAvailable);
    std::erase_if(snapshot.sleevings, stillAvailable);
    std::erase_if(snapshot.connectorParts, stillAvailable);
    std::erase_if(snapshot.pinParts, stillAvailable);
    m_harness.library = mergeLibraries(m_harness.library, snapshot);
    m_userLibrary = std::move(library);
    m_library = effectiveLibrary(m_userLibrary, m_harness);
    emit libraryChanged();
}

void HarnessModel::setInfo(const HarnessInfo &info)
{
    if (m_harness.info == info)
        return;
    m_harness.info = info;
    emit infoChanged();
}

void HarnessModel::setSettings(const Settings &settings)
{
    if (m_harness.settings == settings)
        return;
    m_harness.settings = settings;
    emit settingsChanged();
}

template<typename T>
const T *HarnessModel::find(const QString &id) const
{
    const auto &list = items<T>();
    const auto it = std::find_if(list.begin(), list.end(), [&](const T &item) { return item.id == id; });
    return it == list.end() ? nullptr : &*it;
}

template<typename T>
qsizetype HarnessModel::indexOf(const QString &id) const
{
    const auto &list = items<T>();
    const auto it = std::find_if(list.begin(), list.end(), [&](const T &item) { return item.id == id; });
    return it == list.end() ? -1 : qsizetype(it - list.begin());
}

template<typename T>
void HarnessModel::insert(T item, qsizetype index)
{
    auto &list = items<T>();
    if (index < 0 || index > qsizetype(list.size()))
        index = qsizetype(list.size());
    const QString id = item.id;
    list.insert(list.begin() + index, std::move(item));
    emit entityAdded(entityKindOf<T>(), id);
}

template<typename T>
void HarnessModel::update(T item)
{
    const qsizetype index = indexOf<T>(item.id);
    Q_ASSERT(index >= 0);
    if (index < 0)
        return;
    auto &slot = items<T>()[size_t(index)];
    if (slot == item)
        return;
    slot = std::move(item);
    emit entityChanged(entityKindOf<T>(), slot.id);
}

template<typename T>
void HarnessModel::remove(const QString &id)
{
    const qsizetype index = indexOf<T>(id);
    Q_ASSERT(index >= 0);
    if (index < 0)
        return;
    if constexpr(std::is_same_v<T,Connector>)setLayoutFirstConnector(id,false);
    auto &list = items<T>();
    list.erase(list.begin() + index);
    for (const QString &key : placementKeys(entityKindOf<T>(), id))
        m_harness.schematic.placements.erase(key);
    emit entityRemoved(entityKindOf<T>(), id);
}

std::vector<QString> HarnessModel::placementKeys(EntityKind kind, const QString &id)
{
    switch (kind) {
    case EntityKind::Wire:
        return {id, Schematic::wireSheetKey(id)}; // route, sheet it is drawn on
    case EntityKind::Sensor:
    case EntityKind::Connector:
    case EntityKind::Splice:
    case EntityKind::FreeEnd:
        return {id};
    case EntityKind::LayoutNode:
    case EntityKind::LayoutSegment:
    case EntityKind::Note:
    case EntityKind::BomExtra:
    case EntityKind::LayoutAccessory:
    case EntityKind::Cable:
        return {};
    }
    return {};
}

bool HarnessModel::layoutFirstConnector(const QString &id) const
{
    const auto ids=m_harness.schematic.extra.value(u"layoutFirstConnectorIds").toArray();
    return std::any_of(ids.begin(),ids.end(),[&](const auto &entry){return entry.toString()==id;});
}

void HarnessModel::setLayoutFirstConnector(const QString &id,bool enabled)
{
    if(layoutFirstConnector(id)==enabled)return;
    auto ids=m_harness.schematic.extra.value(u"layoutFirstConnectorIds").toArray();
    if(enabled)ids.append(id);
    else for(qsizetype i=0;i<ids.size();++i)if(ids[i].toString()==id){ids.removeAt(i);break;}
    if(ids.isEmpty())m_harness.schematic.extra.remove(u"layoutFirstConnectorIds");
    else m_harness.schematic.extra[u"layoutFirstConnectorIds"]=ids;
    emit placementChanged(id);
}

const SchematicPlacement *HarnessModel::placement(const QString &key) const
{
    const auto &placements = m_harness.schematic.placements;
    const auto it = placements.find(key);
    return it == placements.end() ? nullptr : &it->second;
}

void HarnessModel::setPlacement(const QString &key, const std::optional<SchematicPlacement> &placement)
{
    auto &placements = m_harness.schematic.placements;
    const auto it = placements.find(key);
    if (!placement) {
        if (it == placements.end())
            return;
        placements.erase(it);
    } else {
        if (it != placements.end() && it->second == *placement)
            return;
        placements[key] = *placement;
    }
    emit placementChanged(key);
}

void HarnessModel::setSheets(std::vector<SchematicSheet> sheets)
{
    Q_ASSERT(!sheets.empty());
    if (sheets.empty() || sheets == m_harness.schematic.sheets)
        return;
    m_harness.schematic.sheets = std::move(sheets);
    emit sheetsChanged();
}

#define TBH_INSTANTIATE(T)                                                  \
    template const T *HarnessModel::find<T>(const QString &) const;         \
    template qsizetype HarnessModel::indexOf<T>(const QString &) const;     \
    template void HarnessModel::insert<T>(T, qsizetype);                    \
    template void HarnessModel::update<T>(T);                               \
    template void HarnessModel::remove<T>(const QString &);
TBH_INSTANTIATE(SensorDevice)
TBH_INSTANTIATE(Connector)
TBH_INSTANTIATE(Wire)
TBH_INSTANTIATE(Splice)
TBH_INSTANTIATE(FreeEnd)
TBH_INSTANTIATE(LayoutNode)
TBH_INSTANTIATE(LayoutSegment)
TBH_INSTANTIATE(Note)
TBH_INSTANTIATE(BomExtra)
TBH_INSTANTIATE(LayoutAccessory)
TBH_INSTANTIATE(Cable)
#undef TBH_INSTANTIATE

} // namespace tbh
