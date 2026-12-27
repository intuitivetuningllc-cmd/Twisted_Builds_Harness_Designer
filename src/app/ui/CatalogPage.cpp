// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CatalogPage.h"
#include "ui/AmperageDialog.h"
#include "ui/PinoutReference.h"
#include "ui/CatalogPhoto.h"
#include "ui/ConnectorPreview.h"

#include "LibraryStore.h"
#include "calc/Protection.h"
#include "io/PartsCsv.h"
#include "io/HarnessJson.h"
#include "io/CatalogManifest.h"
#include "model/DiagnosticCode.h"
#include "model/Library.h"

#include <QCheckBox>
#include <QTextDocument>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include "io/PrivateResources.h"
#include "io/Review151.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSplitter>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTimer>
#include <QToolTip>
#include <QUndoCommand>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

namespace tbh::app {
using namespace Qt::StringLiterals;
namespace cat = io::catalog;
namespace {
class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::CatalogPage)
};

} // namespace

QString catalogCategoryLabel(const QString &key)
{
    if (key == u"sensors") return Tr::tr("Sensors");
    if (key == u"devices-sets") return Tr::tr("Devices & Sets");
    if (key == u"wires-cables") return Tr::tr("Wires & Cables");
    if (key == u"connectors") return Tr::tr("Connectors");
    if (key == u"contacts-seals-plugs") return Tr::tr("Contacts, Seals & Plugs");
    if (key == u"sleeving") return Tr::tr("Sleeving");
    if (key == u"boots-backshells") return Tr::tr("Boots & Backshells");
    if (key == u"heat-shrink") return Tr::tr("Heat Shrink");
    if (key == u"labels-markers") return Tr::tr("Labels & Markers");
    if (key == u"tape-wrap") return Tr::tr("Tape & Wrap");
    if (key == u"lacing-ties") return Tr::tr("Lacing & Ties");
    if (key == u"crimp-terminations") return Tr::tr("Crimp Terminations");
    if (key == u"splices-shield-terminations") return Tr::tr("Splices & Shield Terminations");
    if (key == u"adhesives") return Tr::tr("Adhesives");
    if (key == u"mounting-hardware") return Tr::tr("Mounting Hardware");
    return Tr::tr("All categories");
}
namespace {
enum ResultsColumn {
    CategoryColumn, ManufacturerColumn, PartNumberColumn, FamilyColumn, TypeColumn,
    VerificationColumn, ServiceColumn, PositionsColumn, BootableColumn, CustomNameColumn, UsedOnColumn, PortColumn, ResultsColumnCount
};

class CatalogResultsTable final : public QTableWidget
{
public:
    using QTableWidget::QTableWidget;

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        // Qt's default edit key varies by platform. F2 is part of the catalog workflow everywhere.
        if (event->key() == Qt::Key_F2 && event->modifiers() == Qt::NoModifier && currentColumn() == CustomNameColumn) {
            edit(currentIndex());
            event->accept();
            return;
        }
        QTableWidget::keyPressEvent(event);
    }
};

class CustomNameDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress) {
            auto *editor = qobject_cast<QLineEdit *>(object);
            const auto key = static_cast<QKeyEvent *>(event)->key();
            if (editor && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
                emit commitData(editor);
                emit closeEditor(editor, QAbstractItemDelegate::NoHint);
                return true;
            }
        }
        return QStyledItemDelegate::eventFilter(object, event);
    }
};

QString link(const QString &url, const QString &name)
{
    return isCatalogPublicLink(url) ? u"<a href=\"%1\">%2</a>"_s.arg(url.toHtmlEscaped(), name.toHtmlEscaped()) : QString();
}

QString displayValue(const QJsonValue &value)
{
    if (value.isDouble()) {
        char result[64];
        const auto [end, error] = std::to_chars(result, result + sizeof result, value.toDouble());
        if (error == std::errc{})
            return QString::fromLatin1(result, end - result);
    }
    return cat::fieldText(value);
}

QString specifications(const QJsonObject &part, ConnectorBootStatus bootability)
{
    const auto category = part.value(u"category").toString();
    const auto details = part.value(u"details").toObject();
    const auto spec = [&](QStringView key) {
        const auto value = part.value(key);
        return value.isUndefined() ? details.value(key) : value;
    };
    QString rows;
    const auto add = [&](const QString &label, const QString &value) {
        if (!value.trimmed().isEmpty())
            rows += u"<tr><td width=\"39%\"><b>%1</b></td><td>%2</td></tr>"_s.arg(label.toHtmlEscaped(), value.toHtmlEscaped());
    };
    const auto field = [&](const QString &label, const QJsonValue &value, QStringView unit = {}) {
        if (value.isUndefined() || value.isNull() || (value.isArray() && value.toArray().isEmpty())
            || (value.isObject() && value.toObject().isEmpty()))
            return;
        QString text;
        if (value.isBool()) {
            text = value.toBool() ? Tr::tr("Yes") : Tr::tr("No");
        } else if (value.isArray()) {
            QStringList items;
            for (const auto &item : value.toArray())
                items << displayValue(item);
            text = items.join(u", "_s);
        } else {
            text = displayValue(value);
        }
        if (!text.isEmpty())
            add(label, unit.isEmpty() ? text : text + u' ' + unit.toString());
    };
    const auto range = [&](const QString &label, QStringView minimum, QStringView maximum, QStringView unit) {
        const auto low = spec(minimum);
        const auto high = spec(maximum);
        if (low.isDouble() && high.isDouble())
            add(label, u"%1–%2 %3"_s.arg(displayValue(low), displayValue(high), unit.toString()));
        else if (low.isDouble())
            add(label, Tr::tr("%1 %2 minimum").arg(displayValue(low), unit.toString()));
        else if (high.isDouble())
            add(label, Tr::tr("%1 %2 maximum").arg(displayValue(high), unit.toString()));
    };
    const auto fallback = [&](QStringView first, QStringView second) {
        const auto value = spec(first);
        return value.isUndefined() ? spec(second) : value;
    };
    if (category == u"wires-cables") {
        const auto number = part.value(u"partNumber").toString();
        const auto designation = wireOrderingDesignation(part);
        add(Tr::tr("Part number"), designation.isEmpty() ? number : designation);
        const auto makeNumber = details.value(u"manufacturerPartNumber").toString(number);
        if (!designation.isEmpty() && makeNumber != designation)
            add(Tr::tr("Manufacturer part number"), makeNumber);
        add(Tr::tr("Wire family"), designation.isEmpty() ? part.value(u"family").toString() : designation.section(u'-', 0, 0));
        field(Tr::tr("Gauge"), spec(u"gauge"));
        field(Tr::tr("Base color"), fallback(u"primaryColor", u"color"));
        field(Tr::tr("Stripe"), spec(u"stripeColor"));
        field(Tr::tr("Nominal insulated OD"), spec(u"insulatedOdMm"), u"mm");
        field(Tr::tr("Minimum insulated OD"), spec(u"insulatedOdMinMm"), u"mm");
        field(Tr::tr("Maximum insulated OD"), spec(u"insulatedOdMaxMm"), u"mm");
        field(Tr::tr("Cable jacket OD"), spec(u"jacketMm"), u"mm");
        range(Tr::tr("Service temperature"), u"serviceMinC", u"serviceMaxC", u"°C");
        field(Tr::tr("Temperature conditions"), spec(u"temperatureQualifier"));
        field(Tr::tr("Voltage rating"), spec(u"voltageV"), u"V");
        field(Tr::tr("Voltage conditions"), spec(u"voltageConditions"));
        field(Tr::tr("Conductor material"), spec(u"conductorMaterial"));
        field(Tr::tr("Strand count"), fallback(u"strandCount", u"conductorStrands"));
        if (spec(u"strandAwg").isDouble())
            field(Tr::tr("Strand gauge"), spec(u"strandAwg"), u"AWG");
        else
            field(Tr::tr("Strand gauge"), spec(u"strandGauge"));
        field(Tr::tr("Insulation material"), fallback(u"insulationMaterial", u"material"));
        field(Tr::tr("Conductor count"), spec(u"conductorCount"));
        field(Tr::tr("Shielding"), spec(u"shieldType"));
        const auto hold = spec(u"selectionHold").toString();
        if (!hold.isEmpty())
            add(Tr::tr("Verification status"), Tr::tr("Selection held · %1").arg(hold));
        else if (spec(u"familyOdEstimate").toBool())
            add(Tr::tr("Verification status"), Tr::tr("Documented planning reference"));
        else
            field(Tr::tr("Verification status"), spec(u"verification"));
        field(Tr::tr("Dimensional evidence and limitations"), fallback(u"odBasis", u"dimensionBasis"));
        field(Tr::tr("Dimensional notes"), spec(u"odResolution"));
    } else if (spec(u"type") == u"connector-boot"_s || spec(u"type") == u"breakout-boot"_s || spec(u"type") == u"terminal-cover"_s) {
        const auto dimension = [&](QJsonValue value) {
            const auto mm = value.toDouble();
            return value.isDouble() ? Tr::tr("%1 mm (%2 in)").arg(displayValue(value), QString::number(mm / 25.4, 'g', 9))
                                    : QString();
        };
        field(Tr::tr("Manufacturer"), spec(u"manufacturer"));
        field(Tr::tr("Manufacturer part number"), spec(u"partNumber"));
        field(Tr::tr("Raychem ordering designation"), spec(u"orderingDesignation"));
        field(Tr::tr("Boot family"), spec(u"family"));
        field(Tr::tr("Application type"), spec(u"type"));
        field(Tr::tr("Material"), spec(u"material"));
        range(Tr::tr("Service temperature"), u"serviceMinC", u"serviceMaxC", u"°C");
        field(Tr::tr("Orientation"), fallback(u"exitDirection", u"bootKind"));
        field(Tr::tr("Retention lip"), spec(u"lipped"));
        field(Tr::tr("Adhesive"), spec(u"adhesive"));
        field(Tr::tr("Coating"), spec(u"coating"));
        add(Tr::tr("Maximum coating allowance"), dimension(spec(u"coatingReductionMaxMm")));
        for (const auto &entry : spec(u"openings").toArray()) {
            const auto opening = entry.toObject();
            const auto label = opening.value(u"label").toString();
            add(Tr::tr("%1 supplied minimum, uncoated").arg(label), dimension(opening.value(u"expandedIdMm")));
            add(Tr::tr("%1 freely recovered maximum").arg(label), dimension(opening.value(u"recoveredIdMm")));
            auto nominal = dimension(opening.value(u"recoveredNominalMm"));
            if (!nominal.isEmpty() && opening.value(u"recoveryTolerancePercent").isDouble())
                nominal += Tr::tr(" ±%1%").arg(opening.value(u"recoveryTolerancePercent").toDouble());
            add(Tr::tr("%1 freely recovered nominal").arg(label), nominal);
            add(Tr::tr("%1 nominal molded opening").arg(label), dimension(opening.value(u"nominalIdMm")));
        }
        for (const auto &entry : spec(u"comparisonOpenings").toArray()) {
            const auto opening = entry.toObject();
            const auto label = opening.value(u"label").toString();
            add(Tr::tr("%1 supplied comparison, unverified").arg(label), dimension(opening.value(u"expandedIdMm")));
            add(Tr::tr("%1 recovered comparison, unverified").arg(label), dimension(opening.value(u"recoveredIdMm")));
        }
        for (const auto &entry : spec(u"drawingDimensions").toArray()) {
            const auto item = entry.toObject();
            const auto label = item.value(u"label").toString();
            auto value = dimension(item.value(u"mm"));
            if (item.value(u"tolerance").isString())
                value += u" · "_s + item.value(u"tolerance").toString();
            add(label, value);
        }
        add(Tr::tr("Body length"), dimension(spec(u"lengthMm")));
        add(Tr::tr("Wall thickness"), dimension(spec(u"wallMm")));
        field(Tr::tr("Compatible connector options"), spec(u"compatibleConnectors"));
        field(Tr::tr("Documented family application"), spec(u"familyApplication"));
        field(Tr::tr("Required hardware"), spec(u"requiredHardware"));
        field(Tr::tr("Modification requirements"), spec(u"modificationRequirements"));
        field(Tr::tr("Installed fit"), fallback(u"applicationHold", u"fitStatus"));
        field(Tr::tr("Dimensional limitations"), spec(u"dimensionBasis"));
    } else if (category == u"connectors") {
        field(Tr::tr("Manufacturer"), spec(u"manufacturer"));
        field(Tr::tr("Part number"), spec(u"partNumber"));
        field(Tr::tr("Family"), spec(u"family"));
        field(Tr::tr("Positions"), spec(u"cavityCount"));
        const auto sizes = fallback(u"contactSizeCounts", u"publishedCountsByContactSize").toObject();
        QStringList contacts;
        for (auto it = sizes.constBegin(); it != sizes.constEnd(); ++it)
            contacts << Tr::tr("%1 × size %2").arg(displayValue(it.value()), it.key());
        add(Tr::tr("Contact sizes and quantities"), contacts.join(u", "_s));
        field(Tr::tr("Keying"), spec(u"keyCode"));
        const auto sex = spec(u"contacts").toString();
        if (sex == u"male" || sex == u"female")
            add(Tr::tr("Contact gender"), sex == u"male" ? Tr::tr("Pins") : Tr::tr("Sockets"));
        field(Tr::tr("Housing dimensions (mm)"), fallback(u"referenceEnvelopeMm", u"referenceDimensionsMm"));
        field(Tr::tr("Rear boot seating diameter"), spec(u"bootSeatDiameterMm"), u"mm");
        field(Tr::tr("Boot seating length"), spec(u"bootSeatLengthMm"), u"mm");
        add(Tr::tr("Bootability"), catalogBootStatusLabel(bootability));
        range(Tr::tr("Service temperature"), u"serviceMinC", u"serviceMaxC", u"°C");
        field(Tr::tr("Rated current at 40 °C"), spec(u"ratedCurrentAt40C_A"), u"A");
        field(Tr::tr("Drawing current rating"), spec(u"drawingCurrentA"), u"A");
        field(Tr::tr("Sealing rating"), fallback(u"manufacturerIPRating", u"ipClassMated"));
        field(Tr::tr("Compatible contacts"), spec(u"terminals"));
        field(Tr::tr("Compatible seals"), spec(u"seals"));
        field(Tr::tr("Compatible cavity plugs"), spec(u"plugs"));
    } else {
        const bool sleeve = category == u"heat-shrink" || category == u"sleeving";
        if (sleeve) {
            field(Tr::tr("Nominal size"), spec(u"nominalSize"));
            if (!spec(u"nominalSize").isString())
                field(Tr::tr("Nominal diameter"), spec(u"nominalDiameterMm"), u"mm");
            field(Tr::tr("Expanded minimum ID"), spec(u"expandedMm"), u"mm");
            field(Tr::tr("Recovered maximum ID"), spec(u"recoveredMm"), u"mm");
            range(Tr::tr("Recommended application range"), u"applicationMinMm", u"applicationMaxMm", u"mm");
            field(Tr::tr("Shrink ratio"), spec(u"shrinkRatio"));
            field(Tr::tr("Recovered wall thickness"), spec(u"wallMm"), u"mm");
            field(Tr::tr("Adhesive lining"), spec(u"adhesive"));
            field(Tr::tr("Material"), spec(u"material"));
            range(Tr::tr("Service temperature"), u"serviceMinC", u"serviceMaxC", u"°C");
        }
        static const QSet<QString> internal{u"schemaVersion"_s, u"category"_s, u"description"_s, u"userLabel"_s,
            u"applicationAliases"_s, u"manufacturerAliases"_s, u"packVersion"_s, u"locked"_s, u"sources"_s,
            u"thermalTests"_s, u"details"_s, u"native"_s, u"notes"_s, u"drawingNumber"_s, u"revision"_s, u"sourceLocator"_s};
        static const QSet<QString> sleeveFields{u"nominalDiameterMm"_s, u"expandedMm"_s, u"recoveredMm"_s,
            u"applicationMinMm"_s, u"applicationMaxMm"_s, u"wallMm"_s, u"adhesive"_s, u"material"_s,
            u"serviceMinC"_s, u"serviceMaxC"_s};
        for (const auto &entry : cat::fields()) {
            const auto key = QString::fromLatin1(entry.key);
            if (entry.type != cat::ValueType::Url && !internal.contains(key) && !(sleeve && sleeveFields.contains(key)))
                field(QString::fromLatin1(entry.header), part.value(key));
        }
    }
    for (const auto &entry : details.value(u"currentRatingReferences").toArray()) {
        const auto reference = entry.toObject();
        add(Tr::tr("Current reference · %1").arg(reference.value(u"station").toString()),
            Tr::tr("%1 A · %2 · %3 · %4 · %5 · %6")
                .arg(displayValue(reference.value(u"amperes")), reference.value(u"scope").toString(),
                    reference.value(u"disposition").toString(), reference.value(u"conditions").toString(),
                    reference.value(u"locator").toString(), reference.value(u"source").toString()));
    }
    for (const auto &entry : details.value(u"review150").toArray()) {
        const auto review = entry.toObject();
        add(Tr::tr("%1 · %2").arg(review.value(u"id").toString(), review.value(u"field").toString()),
            Tr::tr("%1 · %2 · %3 · %4").arg(review.value(u"disposition").toString(),
                displayValue(review.value(u"facts")), review.value(u"limitations").toString(), review.value(u"source").toString()));
    }
    if (details.value(u"hardwareReviewOnly").toBool())
        add(Tr::tr("Application status"), Tr::tr("Documented order reference. Verify installation conditions before selection."));
    return u"<h4>%1</h4><table width=\"100%\" cellspacing=\"5\">%2</table>"_s.arg(Tr::tr("Specifications"), rows);
}

bool save(QWidget *parent, const QString &title, const QString &name, const QString &filter,
          const QByteArray &data)
{
    const QString path = QFileDialog::getSaveFileName(parent, title, name, filter);
    if (path.isEmpty())
        return false;
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit())
        return true;
    QMessageBox::warning(parent, title, file.errorString());
    return false;
}

class ChangeLibrary : public QUndoCommand
{
public:
    ChangeLibrary(Library before, Library after, CatalogPage::Write apply, const QString &label)
        : QUndoCommand(label), m_before(std::move(before)), m_after(std::move(after)), m_apply(std::move(apply))
    {}
    void undo() override { m_apply(m_before); }
    void redo() override { m_apply(m_after); }
private:
    Library m_before;
    Library m_after;
    CatalogPage::Write m_apply;
};

QString changeLabel(cat::Change change)
{
    switch (change) {
    case cat::Change::Add: return Tr::tr("Add");
    case cat::Change::Duplicate: return Tr::tr("Duplicate");
    case cat::Change::Conflict: return Tr::tr("Conflict");
    case cat::Change::Locked: return Tr::tr("Locked");
    case cat::Change::Invalid: return Tr::tr("Rejected");
    }
    return {};
}

QString partLabel(const QJsonObject &part)
{
    const auto identity = u"%1 %2"_s.arg(part.value(u"manufacturer").toString(), part.value(u"partNumber").toString()).trimmed();
    const auto name = part.value(u"userLabel").toString();
    return name.isEmpty() ? identity : Tr::tr("%1 — %2").arg(identity, name);
}

QString revisionFingerprint(const QJsonObject &part)
{
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(part).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

bool newerPinoutAvailable(const QJsonObject &part)
{
    if (part.value(u"category").toString() != u"connectors" || !part.value(u"physicalFaces").toArray().isEmpty())
        return false;
    const auto revised = libraryStore::currentFactoryRecord(part);
    return !revised.value(u"physicalFaces").toArray().isEmpty();
}

// Read the nominal size from the existing documented designation, never
// from expanded/recovered dimensions (e.g. 9.52 mm displays as 0.37 in).
// This also works with already-installed catalog records without migration.
QString catalogFamilyLabel(const QJsonObject &part)
{
    const QString family = part.value(u"family").toString();
    if (part.value(u"category").toString() != u"heat-shrink" ||
        part.value(u"manufacturer").toString() != u"TE Connectivity" ||
        family != u"RAYCHEM DR-25")
        return family;
    static const QRegularExpression designation(
        QStringLiteral("^DR-25-(1/8|3/16|1/4|3/8|1/2|3/4|1-1/2|[1234])-0-SP$"));
    const auto match = designation.match(part.value(u"description").toString());
    if (!match.hasMatch())
        return family;
    return Tr::tr("%1 in - DR-25").arg(match.captured(1));
}

QString inputText(QWidget *widget)
{
    if (const auto *line = qobject_cast<QLineEdit *>(widget))
        return line->text();
    if (const auto *multi = qobject_cast<QPlainTextEdit *>(widget))
        return multi->toPlainText();
    return qobject_cast<QComboBox *>(widget)->currentText();
}
} // namespace

CatalogPage::CatalogPage(Read read, Write write, QWidget *parent)
    : QWidget(parent), m_read(std::move(read)), m_write(std::move(write)), m_history(new QUndoStack(this)),
      m_categories(new QComboBox(this)), m_verification(new QComboBox(this)), m_bootability(new QComboBox(this)), m_pinoutFilter(new QComboBox(this)),
      m_supplierReferences(new QCheckBox(tr("Supplier references"), this)),
      m_search(new QLineEdit(this)), m_manufacturer(new QLineEdit(this)), m_family(new QLineEdit(this)),
      m_temperature(new QLineEdit(this)), m_contactSize(new QLineEdit(this)), m_contactQuantity(new QSpinBox(this)), m_matchCount(new QLabel(this)),
      m_relevance(new QPushButton(tr("Restore relevance order"), this)), m_table(new CatalogResultsTable(0, ResultsColumnCount, this)),
      m_details(new QTextBrowser(this))
{
    auto *layout = new QVBoxLayout(this);
    auto *filters = new QHBoxLayout;
    auto *advanced = new QHBoxLayout;
    layout->addLayout(filters);
    layout->addLayout(advanced);
    auto *deviceFilters=new QHBoxLayout;layout->addLayout(deviceFilters);
    auto deviceFilter=[&](const QString &name,const QString &all){
        auto *box=new QComboBox(this);
        box->setAccessibleName(name);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(10);
        box->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        box->addItem(all,QString());
        deviceFilters->addWidget(box,1);
        return box;
    };
    m_deviceBrand=deviceFilter(tr("Device manufacturer filter"),tr("All device manufacturers"));
    m_deviceModel=deviceFilter(tr("Device model filter"),tr("All device models"));
    m_devicePort=deviceFilter(tr("Device port filter"),tr("All device ports"));
    m_historyFilter=deviceFilter(tr("Part navigation filter"),tr("All parts"));
    m_historyFilter->addItem(tr("Favorites"),1);m_historyFilter->addItem(tr("Recently Used"),2);
    QStringList brands,models,ports;
    for(const auto &device:io::deviceDefinitions())if(!device.legacyOnly){
        if(!brands.contains(device.manufacturer))brands<<device.manufacturer;
        const auto model=io::deviceApplicationName(device);if(!models.contains(model))models<<model;
        for(const auto &port:device.connectors)if(!ports.contains(port.role))ports<<port.role;
    }
    for(auto pair:{std::pair{m_deviceBrand,brands},std::pair{m_deviceModel,models},std::pair{m_devicePort,ports}}){
        pair.second.sort(Qt::CaseInsensitive);for(const auto &name:pair.second)pair.first->addItem(name,name);
    }
    auto *resetDevice=new QPushButton(tr("Clear device filters"),this);resetDevice->setAutoDefault(false);
    deviceFilters->addWidget(resetDevice);
    resetDevice->setText(tr("Clear filters"));
    connect(resetDevice,&QPushButton::clicked,this,&CatalogPage::clearFilters);
    for(auto *box:{m_deviceBrand,m_deviceModel,m_devicePort,m_historyFilter})
        connect(box,&QComboBox::currentIndexChanged,this,&CatalogPage::updateTable);

    m_categories->setAccessibleName(tr("Catalog category"));
    m_categories->addItem(catalogCategoryLabel({}), QString());
    QStringList groups{u"sensors"_s,u"devices-sets"_s};
    for (const auto &type : cat::types()) {
        const QString token = QString::fromLatin1(type.category);
        if (!groups.contains(token)) groups.append(token);
    }
    std::stable_sort(groups.begin(),groups.end(),[](const auto &a,const auto &b) {
        const auto left = catalogCategoryLabel(a).remove(u'&').toCaseFolded();
        const auto right = catalogCategoryLabel(b).remove(u'&').toCaseFolded();
        return left == right ? a < b : left < right;
    });
    for (const auto &token : groups) m_categories->addItem(catalogCategoryLabel(token),token);
    m_search->setClearButtonEnabled(true);
    m_verification->setAccessibleName(tr("Verification filter"));
    m_verification->addItem(tr("Any verification"), QString());
    m_verification->addItem(tr("Unreviewed"), u"unreviewed"_s);
    m_verification->addItem(tr("Source-backed"), u"source-backed"_s);
    m_verification->addItem(tr("Reviewed"), u"reviewed"_s);
    m_verification->addItem(tr("Conflicting evidence"), u"conflict"_s);
    m_verification->addItem(tr("Supplier references only"), u"supplier-reference"_s);
    filters->addWidget(m_categories);
    filters->addWidget(m_search, 1);
    m_pinoutFilter->setAccessibleName(tr("Pinout filter"));
    m_pinoutFilter->setToolTip(tr("Filter by evidence for the exact connector. An insert alone cannot establish shell alignment."));
    m_pinoutFilter->addItem(tr("Any pinout"), -1);
    for (const auto kind : {PinoutKind::Physical, PinoutKind::Insert, PinoutKind::Pole,
                            PinoutKind::Labels, PinoutKind::Unverified})
        m_pinoutFilter->addItem(pinoutFilterLabel(kind), int(kind));
    filters->addWidget(m_pinoutFilter);
    connect(m_pinoutFilter, &QComboBox::currentIndexChanged, this, &CatalogPage::updateTable);
    filters->addWidget(m_verification);
    filters->addWidget(m_matchCount);
    m_deviceMatches = new QLabel(this);
    m_deviceMatches->setAccessibleName(tr("Matching devices and sets"));
    m_deviceMatches->setWordWrap(true);
    m_deviceMatches->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    m_deviceMatches->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    m_deviceMatches->hide();
    layout->addWidget(m_deviceMatches);
    connect(m_deviceMatches, &QLabel::linkActivated, this, [this](const QString &id){emit deviceReferenceRequested(id,{},false);});
    advanced->addWidget(m_relevance);
    m_supplierReferences->setToolTip(tr("Include supplier listings that are still awaiting engineering verification."));
    m_contactSize->setPlaceholderText(tr("Required contact size"));
    m_contactSize->setAccessibleName(tr("Required contact size"));
    m_contactQuantity->setRange(0,999);
    m_contactQuantity->setSpecialValueText(tr("Any quantity"));
    m_contactQuantity->setAccessibleName(tr("Minimum contact quantity"));
    advanced->addWidget(m_contactSize);
    advanced->addWidget(m_contactQuantity);
    connect(m_contactSize,&QLineEdit::textChanged,this,&CatalogPage::updateTable);
    connect(m_contactQuantity,&QSpinBox::valueChanged,this,&CatalogPage::updateTable);
    connect(m_supplierReferences, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!enabled && m_verification->currentData().toString() == u"supplier-reference") {
            const QSignalBlocker preserveFilter(m_verification);
            m_verification->setCurrentIndex(0);
        }
        refreshRecords();
    });
    advanced->addWidget(m_supplierReferences);
    using BootStatus = ConnectorBootStatus;
    m_bootability->setAccessibleName(tr("Bootability filter"));
    m_bootability->addItem(tr("Any bootability"), -1);
    for (auto status : {BootStatus::Exact, BootStatus::ViaAdapter, BootStatus::Unverified,
                        BootStatus::Excluded, BootStatus::Inapplicable})
        m_bootability->addItem(catalogBootStatusLabel(status), int(status));
    const int savedBootFilter = m_bootability->findData(QSettings().value(u"catalog/bootabilityFilter30"_s, -1));
    m_bootability->setCurrentIndex(std::max(0, savedBootFilter));
    advanced->addWidget(m_bootability);
    connect(m_bootability, &QComboBox::currentIndexChanged, this, [this] {
        QSettings().setValue(u"catalog/bootabilityFilter30"_s, m_bootability->currentData());
        updateTable();
    });
    m_relevance->setAutoDefault(false);
    m_relevance->hide();
    connect(m_relevance, &QPushButton::clicked, this, [this] {
        m_sortColumn = -1;
        updateTable();
    });
    for (const auto &[edit, label] : {std::pair{m_search, tr("Search parts and sources")},
            std::pair{m_manufacturer, tr("Manufacturer")}, std::pair{m_family, tr("Product family")},
            std::pair{m_temperature, tr("Service temperature includes (°C)")}}) {
        edit->setAccessibleName(label);
        edit->setPlaceholderText(label);
        if (edit != m_search)
            advanced->addWidget(edit);
        connect(edit, &QLineEdit::textChanged, this, &CatalogPage::updateTable);
    }
    connect(m_categories, &QComboBox::currentIndexChanged, this, &CatalogPage::updateTable);
    connect(m_verification, &QComboBox::currentIndexChanged, this, [this] {
        if (m_verification->currentData().toString() == u"supplier-reference" && !m_supplierReferences->isChecked())
            m_supplierReferences->setChecked(true);
        else
            updateTable();
    });

    m_table->setAccessibleName(tr("Catalog results"));
    m_table->setHorizontalHeaderLabels({tr("Category"), tr("Manufacturer"), tr("Part number"), tr("Family / nominal size"),
                                        tr("Type"), tr("Verification"), tr("Service °C"), tr("Positions / key"), tr("Bootable"),
                                        tr("Custom name"),tr("Used on"),tr("Port")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    // The results are a single tab stop. Arrow keys and F2 still navigate and edit cells.
    m_table->setTabKeyNavigation(false);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_table->setItemDelegateForColumn(CustomNameColumn, new CustomNameDelegate(m_table));
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    const int widths[] = {120, 140, 106, 160, 115, 100, 105, 132, 83, 104, 230, 140};
    for (int col = 0; col < m_table->columnCount(); ++col)
        m_table->setColumnWidth(col, widths[col]);
    const auto header = QSettings().value(u"catalog/resultsHeader44"_s).toByteArray();
    if (!header.isEmpty()) {
        m_table->horizontalHeader()->restoreState(header);
    } else {
        auto *current = m_table->horizontalHeader();
        QSettings settings;
        const auto latest = settings.value(u"catalog/resultsHeader32"_s).toByteArray();
        const auto previous = settings.value(u"catalog/resultsHeader30"_s).toByteArray();
        QTableWidget oldTable(0,!latest.isEmpty()?CustomNameColumn+1:previous.isEmpty()?PositionsColumn+1:BootableColumn+1);
        const auto state = !latest.isEmpty()?latest:previous.isEmpty()?settings.value(u"catalog/resultsHeader16"_s).toByteArray():previous;
        if (oldTable.horizontalHeader()->restoreState(state)) {
            for (int col = 0; col < oldTable.columnCount(); ++col) {
                oldTable.setColumnHidden(col, false);
                m_table->setColumnWidth(col, oldTable.columnWidth(col));
            }
            auto *old = oldTable.horizontalHeader();
            for (int visual = 0; visual < oldTable.columnCount(); ++visual)
                current->moveSection(current->visualIndex(old->logicalIndex(visual)), visual);
            if (latest.isEmpty()&&previous.isEmpty()) current->moveSection(current->visualIndex(BootableColumn), current->visualIndex(PositionsColumn) + 1);
        } else {
            // Keep identity and connector-specific columns visible beside the detail pane.
            const int visibleFirst[] = {PartNumberColumn, PositionsColumn, BootableColumn, ManufacturerColumn};
            for (int visual = 0; visual < int(std::size(visibleFirst)); ++visual)
                current->moveSection(current->visualIndex(visibleFirst[visual]), visual);
        }
        current->moveSection(current->visualIndex(CustomNameColumn), current->visualIndex(PartNumberColumn) + 1);
        current->moveSection(current->visualIndex(UsedOnColumn), current->visualIndex(BootableColumn)+1);
        current->moveSection(current->visualIndex(PortColumn), current->visualIndex(UsedOnColumn)+1);
    }
    // Do not stretch the last visible section on category switch: retain each user width.
    m_table->horizontalHeader()->setStretchLastSection(false);
    const auto saveHeader = [this] {
        QSettings().setValue(u"catalog/resultsHeader44"_s, m_table->horizontalHeader()->saveState());
    };
    connect(m_table->horizontalHeader(), &QHeaderView::sectionResized, this, saveHeader);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionMoved, this, saveHeader);
    m_table->horizontalHeader()->setSectionsMovable(true);
    m_table->horizontalHeader()->setSectionsClickable(true);
    m_table->horizontalHeader()->setSortIndicatorShown(false);
    connect(m_table->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int column) {
        m_sortOrder = column == m_sortColumn && m_sortOrder == Qt::AscendingOrder
            ? Qt::DescendingOrder : Qt::AscendingOrder;
        m_sortColumn = column;
        updateTable();
    });
    m_details->setAccessibleName(tr("Catalog part details"));
    m_details->setOpenLinks(false);
    m_details->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_details->setTextInteractionFlags(Qt::TextBrowserInteraction);
    connect(m_details, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (openCatalogMateLink(url, m_library, selected(), this)) return;
        if (url == QUrl(u"tbh:catalog-pinout"_s)) {
            const auto part = selected();
            showCatalogConnectorFace(part, this);
        } else openCatalogPublicLink(url, this);
    });
    auto *detailPane = new QWidget(this);
    auto *detailLayout = new QVBoxLayout(detailPane);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    m_identityLabel = new QLabel(detailPane);
    m_identityLabel->setTextFormat(Qt::PlainText);
    m_identityLabel->setWordWrap(true);
    detailLayout->addWidget(m_identityLabel);
    auto *placementActions=new QHBoxLayout;detailLayout->addLayout(placementActions);
    auto action=[&](const QString &text){auto *b=new QPushButton(text,detailPane);b->setAutoDefault(false);placementActions->addWidget(b);return b;};
    m_placeSchematic=action(tr("Add to Schematic"));m_placeLayout=action(tr("Add to Layout"));
    m_placeComplete=action(tr("Add Complete Device"));
    m_placeSensor=action(tr("Add Sensor"));
    m_placeSensor->hide();
    connect(m_placeSensor,&QPushButton::clicked,this,[this]{
        CatalogPlacementRequest request;
        request.part=selected();
        if (request.part.contains(u"sensorId")) emit placementRequested(request);
    });
    auto *historyActions=new QGridLayout;detailLayout->addLayout(historyActions);
    m_favorite=new QPushButton(tr("Add to Favorites"),detailPane);m_favorite->setAutoDefault(false);historyActions->addWidget(m_favorite,0,0);
    m_removeRecent=new QPushButton(tr("Remove Recent"),detailPane);m_removeRecent->setAutoDefault(false);historyActions->addWidget(m_removeRecent,0,1);
    m_applicationPreview=new QPushButton(tr("Application Pinout"),detailPane);m_applicationPreview->setAutoDefault(false);historyActions->addWidget(m_applicationPreview,1,0);
    m_clearHistory=new QPushButton(tr("Clear shown history"),detailPane);m_clearHistory->setAutoDefault(false);historyActions->addWidget(m_clearHistory,1,1);
    connect(m_placeSchematic,&QPushButton::clicked,this,[this]{requestPlacement(false,false);});
    connect(m_placeLayout,&QPushButton::clicked,this,[this]{requestPlacement(true,false);});
    connect(m_placeComplete,&QPushButton::clicked,this,[this]{requestPlacement(false,true);});
    connect(m_favorite,&QPushButton::clicked,this,[this]{const auto part=selected();if(!part.isEmpty()){toggleCatalogFavorite(partHistoryKey(part));updateTable();}});
    connect(m_removeRecent,&QPushButton::clicked,this,[this]{removeCatalogHistory(false,partHistoryKey(selected()));updateTable();});
    connect(m_applicationPreview,&QPushButton::clicked,this,[this]{
        const auto part=selected();
        if (part.contains(u"sensorId")) {
            emit sensorReferenceRequested(part.value(u"sensorId").toString());
            return;
        }
        if (part.contains(u"deviceId")) {
            emit deviceReferenceRequested(part.value(u"deviceId").toString(),{},false);
            return;
        }
        const auto apps=io::connectorApplications(part,m_library);
        if(apps.empty())return;
        QStringList choices;for(const auto &a:apps)choices<<io::deviceApplicationText(a);
        bool ok=true;const auto chosen=choices.size()==1?choices.front():QInputDialog::getItem(this,tr("Application pinout"),tr("Choose the documented device and port"),choices,0,false,&ok);
        if(!ok)return;const int index=choices.indexOf(chosen);if(index<0)return;
        const auto &a=apps[size_t(index)];QDialog dialog(this);dialog.setWindowTitle(tr("Application pinout"));
        auto *layout=new QVBoxLayout(&dialog);auto *preview=new QTextBrowser(&dialog);preview->setOpenLinks(false);
        preview->setHtml(devicePinoutHtml(*a.device,*a.port,m_library,a.mate));layout->addWidget(preview,1);
        connect(preview,&QTextBrowser::anchorClicked,&dialog,[&](const QUrl &url){openCatalogPublicLink(url,&dialog);});
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close,&dialog);layout->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);dialog.resize(750,650);dialog.exec();
    });
    connect(m_clearHistory,&QPushButton::clicked,this,[this]{if(m_historyFilter->currentIndex()>0){clearCatalogHistory(m_historyFilter->currentIndex()==1,u"part:"_s);updateTable();}});

    m_pinout = new QWidget(detailPane);
    m_pinout->setAccessibleName(tr("Pinout pane"));
    auto *pinoutLayout = new QVBoxLayout(m_pinout);
    pinoutLayout->setContentsMargins(0,0,0,0);
    pinoutLayout->addWidget(new QLabel(tr("Pinout"), m_pinout));
    m_pinoutPicture = new PictureButton(m_pinout);
    m_pinoutPicture->setAccessibleName(tr("Enlarge verified pinout"));
    connect(m_pinoutPicture, &QPushButton::clicked, this, [this] {
        showCatalogConnectorFace(selected(), this);
    });
    pinoutLayout->addWidget(m_pinoutPicture, 1);
    m_pinoutCaption = new QLabel(m_pinout);
    m_pinoutCaption->setAccessibleName(tr("Pinout status"));
    m_pinoutCaption->setWordWrap(true);
    m_pinoutCaption->setTextFormat(Qt::PlainText);
    pinoutLayout->addWidget(m_pinoutCaption);
    detailLayout->addWidget(m_pinout, 1);
    detailLayout->addWidget(m_details, 1);
    auto *split = new QSplitter(Qt::Horizontal, this);
    split->addWidget(m_table);
    split->addWidget(detailPane);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    if(!split->restoreState(QSettings().value(u"catalog/detailsSplitter"_s).toByteArray()))
        split->setSizes({620,380});
    connect(split, &QSplitter::splitterMoved, this, [split] {
        QSettings().setValue(u"catalog/detailsSplitter"_s, split->saveState());
    });
    layout->addWidget(split, 1);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &CatalogPage::showDetails);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int, int column) {
        if (column != CustomNameColumn) edit(false, false);
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item->column() != CustomNameColumn) return;
        const auto *key = m_table->item(item->row(), CategoryColumn);
        const auto part = m_rows.at(size_t(key->data(Qt::UserRole).toULongLong()));
        const auto name = item->text().trimmed();
        if (name == part.value(u"userLabel").toString()) return;
        // The delegate is still committing to the item model during this signal.
        QTimer::singleShot(0, this, [this, part, name] {
            if (const auto current = m_read()) {
                auto next = *current;
                cat::setUserLabel(next, part, name);
                change(*current, std::move(next), tr("Edit custom name"));
            }
        });
    });

    auto *actions = new QHBoxLayout;
    auto *exchange = new QHBoxLayout;
    layout->addLayout(actions);
    layout->addLayout(exchange);
    auto button = [this](QHBoxLayout *row, const QString &text, const auto &activate) {
        auto *widget = new QPushButton(text, this);
        widget->setAutoDefault(false);
        connect(widget, &QPushButton::clicked, this, activate);
        row->addWidget(widget);
        return widget;
    };
    button(actions, tr("Add"), [this] { edit(false, true); });
    button(actions, tr("Edit"), [this] { edit(false, false); });
    button(actions, tr("Duplicate"), [this] { edit(true, false); });
    button(actions, tr("Delete"), &CatalogPage::remove);
    auto *undo = button(actions, tr("Undo"), [this] { m_history->undo(); });
    auto *redo = button(actions, tr("Redo"), [this] { m_history->redo(); });
    undo->setEnabled(false);
    redo->setEnabled(false);
    connect(m_history, &QUndoStack::canUndoChanged, undo, &QPushButton::setEnabled);
    connect(m_history, &QUndoStack::canRedoChanged, redo, &QPushButton::setEnabled);
    actions->addStretch();
    button(exchange, tr("Import CSV / Pack…"), &CatalogPage::importFile);
    button(exchange, tr("Export CSV…"), &CatalogPage::exportCsv);
    button(exchange, tr("Download Templates / AI Instructions…"), &CatalogPage::downloadTemplates);
    auto *bundled = new QPushButton(tr("Update Library"), this);
    bundled->setAutoDefault(false);
    bundled->setToolTip(tr("Review new and revised factory records or import an offline catalog pack."));
    auto *packs = new QMenu(bundled);
    const auto reviewAll = [this] { reviewMissingPacks(libraryStore::bundledReviewPaths(), true); };
    packs->addAction(tr("Review All Missing Library Updates"), this, reviewAll);
    packs->addAction(tr("Import an offline pack or CSV…"), this, &CatalogPage::importFile);
    packs->addAction(tr("Library storage and backup location…"), this, [this] {
        QMessageBox::information(this, tr("Offline library storage"),
            tr("Active library:\n%1\n\nPrevious saved snapshot:\n%2\n\nClose the application and back up both files before restoring a snapshot. "
               "Store .tbh projects separately from extracted application folders. Export CSV for portable catalog exchange.")
                .arg(QDir::toNativeSeparators(libraryStore::userLibraryPath()), QDir::toNativeSeparators(libraryStore::userLibraryBackupPath())));
    });
    bundled->setMenu(packs);
    exchange->addWidget(bundled);
    exchange->addStretch();
    m_missingWires = new QPushButton(this);
    m_missingWires->setAutoDefault(false);
    connect(m_missingWires, &QPushButton::clicked, this, reviewAll);
    layout->insertWidget(2, m_missingWires, 0, Qt::AlignLeft);
    m_missingWires->hide();
    m_scope = u"catalog"_s;
    restoreView();
}

QString CatalogPage::category() const { return m_categories->currentData().toString(); }

void CatalogPage::restrictToCategory(const QString &category, const QString &viewId)
{
    auto scope = viewId.isEmpty() ? category : viewId;
    if (category.isEmpty()) scope = u"catalog"_s;
    if (scope != m_scope || category != m_restrictedCategory) {
        saveView();
        m_scope = scope;
        m_restrictedCategory = category;
        restoreView();
        refreshRecords();
    }
    m_categories->setEnabled(category.isEmpty());
}

void CatalogPage::saveView() const
{
    QSettings settings;
    settings.beginGroup(u"catalog/views/"_s + m_scope);
    settings.setValue(u"search"_s,m_search->text());
    settings.setValue(u"manufacturer"_s,m_manufacturer->text());
    settings.setValue(u"family"_s,m_family->text());
    settings.setValue(u"temperature"_s,m_temperature->text());
    settings.setValue(u"contactSize"_s,m_contactSize->text());
    settings.setValue(u"quantity"_s,m_contactQuantity->value());
    settings.setValue(u"category"_s,category());
    settings.setValue(u"verification"_s,m_verification->currentData());
    settings.setValue(u"pinout"_s,m_pinoutFilter->currentData());
    settings.setValue(u"brand"_s,m_deviceBrand->currentData());
    settings.setValue(u"model"_s,m_deviceModel->currentData());
    settings.setValue(u"port"_s,m_devicePort->currentData());
    settings.setValue(u"history"_s,m_historyFilter->currentIndex());
    settings.setValue(u"supplier"_s,m_supplierReferences->isChecked());
    const auto *item = m_table->item(m_table->currentRow(),0);
    settings.setValue(u"selection"_s,item && item->isSelected() ? item->data(Qt::UserRole+1) : QVariant{});
    settings.setValue(u"resultsOffset"_s,m_table->verticalScrollBar()->value());
    settings.setValue(u"detailsOffset"_s,m_details->verticalScrollBar()->value());
}

void CatalogPage::restoreView()
{
    const QScopedValueRollback restoring(m_restoring,true);
    QSettings settings;
    settings.beginGroup(u"catalog/views/"_s + m_scope);
    const auto select = [&](QComboBox *box,const QString &key) {
        box->setCurrentIndex(std::max(0,box->findData(settings.value(key))));
    };
    m_table->clearSelection();
    m_search->setText(settings.value(u"search"_s).toString());
    m_manufacturer->setText(settings.value(u"manufacturer"_s).toString());
    m_family->setText(settings.value(u"family"_s).toString());
    m_temperature->setText(settings.value(u"temperature"_s).toString());
    m_contactSize->setText(settings.value(u"contactSize"_s).toString());
    m_contactQuantity->setValue(settings.value(u"quantity"_s).toInt());
    if (m_scope == u"catalog") select(m_categories,u"category"_s);
    else m_categories->setCurrentIndex(std::max(0,m_categories->findData(m_restrictedCategory)));
    select(m_verification,u"verification"_s);
    select(m_pinoutFilter,u"pinout"_s);
    select(m_deviceBrand,u"brand"_s);
    select(m_deviceModel,u"model"_s);
    select(m_devicePort,u"port"_s);
    m_historyFilter->setCurrentIndex(std::clamp(settings.value(u"history"_s).toInt(),0,2));
    m_supplierReferences->setChecked(settings.value(u"supplier"_s).toBool());
    m_restoreSelection = settings.value(u"selection"_s).toString();
    const int results = settings.value(u"resultsOffset"_s).toInt();
    const int details = settings.value(u"detailsOffset"_s).toInt();
    const auto scope = m_scope;
    QTimer::singleShot(0,this,[this,scope,results,details] {
        if (scope != m_scope) return;
        m_table->verticalScrollBar()->setValue(results);
        m_details->verticalScrollBar()->setValue(details);
    });
}

void CatalogPage::clearFilters()
{
    {
        const QScopedValueRollback restoring(m_restoring,true);
        for (auto *box : {m_deviceBrand,m_deviceModel,m_devicePort,m_historyFilter,
                         m_verification,m_bootability,m_pinoutFilter}) box->setCurrentIndex(0);
        if (m_scope == u"catalog") m_categories->setCurrentIndex(0);
        for (auto *field : {m_search,m_manufacturer,m_family,m_temperature,m_contactSize}) field->clear();
        m_contactQuantity->setValue(0);
        m_supplierReferences->setChecked(false);
        m_sortColumn = -1;
        m_table->clearSelection();
    }
    refreshRecords();
    m_search->setFocus();
}

void CatalogPage::reload()
{
    if (auto current = m_read()) {
        if (*current != m_library)
            m_history->clear();
        m_library = std::move(*current);
        refreshRecords();
    }
}

void CatalogPage::refreshRecords()
{
    if (m_restoring) return;
    m_bootIndex.emplace(m_library);
    auto presentation = cat::presentation(m_library);
    m_rows = std::move(presentation.rows);
    m_nativeAlternatives = std::move(presentation.nativeAlternatives);
    m_supplierMatches.clear();
    QSet<QString> targets, installedWires;
    for (const auto &part : m_library.catalogParts) {
        targets.insert(catalogReference(part));
        if (part.value(u"category").toString() == u"wires-cables")
            installedWires.insert(cat::identity(part));
    }
    const auto stock = libraryStore::defaultLibrary();
    m_missingWireCount = int(std::count_if(stock.catalogParts.cbegin(), stock.catalogParts.cend(),
        [&](const auto &part) {
            return part.value(u"category").toString() == u"wires-cables" && !installedWires.contains(cat::identity(part));
        }));
    m_missingWires->setText(tr("Review updates · Missing wire and cable records (%1)").arg(m_missingWireCount));
    for (const auto &value : libraryStore::bundledSupplierReferences()) {
        auto record = value.toObject();
        const auto target = record.value(u"matchedCatalogRef").toString();
        if (!target.isEmpty() && targets.contains(target))
            m_supplierMatches[target].append(record);
        else if (m_supplierReferences->isChecked())
            m_rows.push_back(std::move(record));
    }
    // These are scoped browse entries. They never enter catalogParts, the
    // inventory export, the native editor or a connector placement request.
    m_devices.clear();
    for (const auto &id : io::review::sensorSearch(m_library,{})) {
        const auto sensor = io::review::sensor(m_library,id);
        if (sensor.isEmpty()) continue;
        m_rows.push_back({{u"category"_s,u"sensors"_s},{u"type"_s,tr("Sensor")},
            {u"sensorId"_s,id},{u"manufacturer"_s,sensor.value(u"brand")},
            {u"partNumber"_s,sensor.value(u"part")},{u"family"_s,sensor.value(u"kind")},
            {u"verification"_s,sensor.value(u"status").toString()==u"hold" ? tr("Hold") : tr("Review only")}});
    }
    for (const auto &device : io::deviceDefinitions()) {
        if (device.legacyOnly) continue;
        const auto key = io::deviceConfigurationKey(device);
        if (m_devices.contains(key)) continue;
        m_devices.insert(key,&device);
        m_rows.push_back({{u"category"_s,u"devices-sets"_s},{u"type"_s,tr("Device")},
            {u"deviceId"_s,device.id},{u"deviceKey"_s,key},{u"manufacturer"_s,device.manufacturer},
            {u"partNumber"_s,device.name},{u"family"_s,device.source.revision},
            {u"verification"_s,device.reviewOnly ? tr("Hold") : tr("Review only")}});
    }
    m_applications.clear();m_applications.reserve(m_rows.size());
    m_bootStatuses.clear();
    m_bootStatuses.reserve(m_rows.size());
    m_pinoutKinds.clear();
    m_pinoutKinds.reserve(m_rows.size());
    for (const auto &row : m_rows) {
        if (row.contains(u"sensorId") || row.contains(u"deviceId")) {
            m_applications.emplace_back();
            m_bootStatuses.push_back(ConnectorBootStatus::Inapplicable);
            m_pinoutKinds.push_back(-1);
            continue;
        }
        m_applications.push_back(io::connectorApplications(row,m_library));
        m_bootStatuses.push_back(m_bootIndex->status(row));
        m_pinoutKinds.push_back(int(pinoutReference(row).kind));
    }
    updateTable();
}

void CatalogPage::updateTable()
{
    if (m_restoring) return;
    QToolTip::hideText();
    m_missingWires->setVisible(m_missingWireCount > 0 && (category().isEmpty() || category() == u"wires-cables"));
    const auto selectedItems = m_table->selectedItems();
    const QString selection = selectedItems.isEmpty() ? std::exchange(m_restoreSelection,QString())
        : m_table->item(selectedItems.front()->row(), 0)->data(Qt::UserRole + 1).toString();
    const int scroll = m_table->verticalScrollBar()->value();
    const int detailScroll = m_details->verticalScrollBar()->value();
    const QSignalBlocker filling(m_table);
    m_table->setSortingEnabled(false);
    {
        const QSignalBlocker preserveWidths(m_table->horizontalHeader());
        const bool showPositions = category().isEmpty() || category() == u"connectors";
        m_table->setColumnHidden(PositionsColumn, !showPositions);
        m_table->setColumnHidden(BootableColumn, !showPositions);
        m_table->setColumnHidden(UsedOnColumn,!showPositions);
        m_table->setColumnHidden(PortColumn,!showPositions);
        for(auto *box:{m_deviceBrand,m_deviceModel,m_devicePort})box->setVisible(showPositions);
        m_bootability->setVisible(showPositions);
        m_pinoutFilter->setVisible(showPositions);
        m_contactSize->setVisible(showPositions);
        m_contactQuantity->setVisible(showPositions);
        if (!showPositions && (m_sortColumn == PositionsColumn || m_sortColumn == BootableColumn || m_sortColumn==UsedOnColumn || m_sortColumn==PortColumn)) m_sortColumn = -1;
    }
    m_table->setRowCount(0);
    m_relevance->setVisible(m_sortColumn >= 0);
    m_table->horizontalHeader()->setSortIndicatorShown(m_sortColumn >= 0);
    m_matchCount->setText(tr("%n match(es)", nullptr, 0));
    bool validTemperature = false;
    const double temperature = m_temperature->text().toDouble(&validTemperature);
    if (!m_temperature->text().trimmed().isEmpty() && (!validTemperature || !std::isfinite(temperature))) {
        showDetails();
        m_details->setPlainText(tr("Enter one numeric service temperature in °C."));
        return;
    }
    const int bootFilter = m_bootability->currentData().toInt();
    const int pinoutFilter = m_pinoutFilter->currentData().toInt();
    const auto verification = m_verification->currentData().toString();
    std::vector<std::pair<int, size_t>> matches;
    const auto history=m_historyFilter->currentIndex()==1?catalogFavorites():catalogRecents();
    const bool explicitPort=io::isDevicePortSearch(m_search->text());
    QStringList deviceLinks,keypadLinks;
    if ((category().isEmpty() || category()==u"connectors") && m_historyFilter->currentIndex()==0 && !m_search->text().trimmed().isEmpty()) {
        struct Match { int rank; const io::DeviceDefinition *device; };
        std::vector<Match> devices;
        for (const auto &d:io::deviceDefinitions()) {
            if(d.legacyOnly)continue;
            if(!m_deviceBrand->currentData().toString().isEmpty() && m_deviceBrand->currentData().toString()!=d.manufacturer)continue;
            if(!m_deviceModel->currentData().toString().isEmpty() && m_deviceModel->currentData().toString()!=io::deviceApplicationName(d))continue;
            const auto score=io::deviceSearchRelevance(d,nullptr,m_search->text());
            if(score)devices.push_back({io::isRotaryKeypad(d) && *score!=1 ? 0 : *score,&d});
        }
        std::stable_sort(devices.begin(),devices.end(),[](const auto &a,const auto &b){
            if(a.rank!=b.rank)return a.rank<b.rank;
            return io::deviceApplicationName(*a.device)+io::deviceVariantName(*a.device)<io::deviceApplicationName(*b.device)+io::deviceVariantName(*b.device);
        });
        for(const auto &match:devices) {
            const auto &d=*match.device;
            if(io::isRotaryKeypad(d)) {
                keypadLinks<<u"<a href=\"%1\">%2</a>"_s.arg(d.id.toHtmlEscaped(),io::deviceVariantName(d).toHtmlEscaped());
            } else if(deviceLinks.size()<8) {
                const auto title=io::deviceApplicationName(d)+(io::deviceVariantName(d).isEmpty()?QString():u" — "_s+io::deviceVariantName(d));
                deviceLinks<<u"<a href=\"%1\">%2</a>"_s.arg(d.id.toHtmlEscaped(),title.toHtmlEscaped());
            }
        }
    }
    QStringList linkRows;
    if(!keypadLinks.isEmpty())linkRows<<tr("ECUMaster 15-position rotary keypad complete packages (C + I) · %1").arg(keypadLinks.join(u" | "_s));
    if(!deviceLinks.isEmpty())linkRows<<tr("Devices &amp; Sets · %1").arg(deviceLinks.join(u" | "_s));
    m_deviceMatches->setVisible(!linkRows.isEmpty());
    m_deviceMatches->setText(linkRows.join(u"<br>"_s));
    const bool deviceFilters=(category().isEmpty()||category()==u"connectors") &&
       (!m_deviceBrand->currentData().toString().isEmpty()||!m_deviceModel->currentData().toString().isEmpty()||!m_devicePort->currentData().toString().isEmpty());
    const auto filteredApplications=[&](const auto &application){
        return (m_deviceBrand->currentData().toString().isEmpty()||m_deviceBrand->currentData().toString()==application.device->manufacturer) &&
          (m_deviceModel->currentData().toString().isEmpty()||m_deviceModel->currentData().toString()==io::deviceApplicationName(*application.device)) &&
          (m_devicePort->currentData().toString().isEmpty()||m_devicePort->currentData().toString()==application.port->role);
    };
    const auto sensors = io::review::sensorSearch(m_library,m_search->text());
    // An ordering-number query is about the housing. Devices that use the
    // housing remain available through the application links and device tab.
    static const QRegularExpression housingPrefix(u"^(?:[0-9]{1,2}[ ,]+)?(?:dtm|dtp|dt)(?:$|[0-9]|[ ,])"_s,
                                                   QRegularExpression::CaseInsensitiveOption);
    const bool physicalSearch=housingPrefix.match(m_search->text().trimmed()).hasMatch();
    for (size_t i = 0; i < m_rows.size(); ++i) {
        const QJsonObject &part = m_rows[i];
        if (part.contains(u"sensorId") || part.contains(u"deviceId")) {
            if ((!category().isEmpty() && category()!=part.value(u"category").toString())
                || !verification.isEmpty() || validTemperature || m_historyFilter->currentIndex()>0
                || !part.value(u"manufacturer").toString().contains(m_manufacturer->text(),Qt::CaseInsensitive)
                || !part.value(u"family").toString().contains(m_family->text(),Qt::CaseInsensitive)
                || (category().isEmpty() && (bootFilter>=0 || pinoutFilter>=0 ||
                    !m_contactSize->text().isEmpty() || m_contactQuantity->value()>0))) continue;
            if (part.contains(u"sensorId")) {
                if (!deviceFilters && sensors.contains(part.value(u"sensorId").toString()))
                    matches.emplace_back(part.value(u"partNumber").toString().compare(m_search->text(),Qt::CaseInsensitive)==0 ? 0 : 9,i);
            } else if (const auto *device = m_devices.value(part.value(u"deviceKey").toString())) {
                if (category().isEmpty() && (physicalSearch || explicitPort)) continue;
                if (!m_deviceBrand->currentData().toString().isEmpty() && m_deviceBrand->currentData().toString()!=device->manufacturer) continue;
                if (!m_deviceModel->currentData().toString().isEmpty() && m_deviceModel->currentData().toString()!=io::deviceApplicationName(*device)) continue;
                const auto role = m_devicePort->currentData().toString();
                if (!role.isEmpty() && std::none_of(device->connectors.begin(),device->connectors.end(),
                                                    [&](const auto &port){ return port.role==role; })) continue;
                if (const auto rank=io::deviceSearchRelevance(*device,nullptr,m_search->text()))
                    matches.emplace_back(m_search->text().isEmpty() ? 0 : *rank+10,i);
            }
            continue;
        }
        if(m_historyFilter->currentIndex()>0&&!history.contains(partHistoryKey(part)))continue;
        if(deviceFilters&&std::none_of(m_applications[i].begin(),m_applications[i].end(),filteredApplications))continue;
        const QString group = part.value(u"category").toString();
        const QString status = part.value(u"verification").toString(u"unreviewed"_s);
        const QString make = part.value(u"manufacturer").toString();
        const QString family = part.value(u"family").toString();
        const auto minimum = part.value(u"serviceMinC");
        const auto maximum = part.value(u"serviceMaxC");
        const auto native = m_nativeAlternatives.value(catalogReference(part));
        const auto manufacturerQuery = m_manufacturer->text();
        const bool matchesManufacturer = make.contains(manufacturerQuery, Qt::CaseInsensitive)
            || std::any_of(native.begin(), native.end(), [&](const QJsonValue &entry) {
                return entry.toObject().value(u"manufacturer").toString().contains(manufacturerQuery, Qt::CaseInsensitive);
            });
        const auto linked = !m_supplierReferences->isChecked() || m_supplierMatches.isEmpty()
            ? QJsonArray{} : m_supplierMatches.value(catalogReference(part));
        if ((!category().isEmpty() && category() != group) ||
            (!verification.isEmpty() && verification != status && !(verification == u"supplier-reference" && !linked.isEmpty())) ||
            !matchesManufacturer ||
            !family.contains(m_family->text(), Qt::CaseInsensitive) ||
            (validTemperature && (!minimum.isDouble() || !maximum.isDouble()
                                  || temperature < minimum.toDouble() || temperature > maximum.toDouble())))
            continue;
        if (!m_contactSize->isHidden() && (!m_contactSize->text().trimmed().isEmpty() || m_contactQuantity->value()>0)) {
            if (group!=u"connectors") continue;
            const auto size=m_contactSize->text().trimmed();
            const int required=std::max(1,m_contactQuantity->value());
            const int count=size.isEmpty()?part.value(u"cavityCount").toInt():documentedContactCount(m_library,part,size);
            if(count<required)continue;
        }
        if (!m_bootability->isHidden() && bootFilter >= 0 && int(m_bootStatuses[i]) != bootFilter) continue;
        if (!m_pinoutFilter->isHidden() && pinoutFilter >= 0
            && (group != u"connectors" || m_pinoutKinds[i] != pinoutFilter)) continue;
        if (part.contains(u"referenceKey")) {
            if(explicitPort)continue;
            const auto query = m_search->text().toCaseFolded().replace(u',', u' ').simplified();
            auto labels = part.value(u"applicationAliases").toArray();
            labels.append(part.value(u"description"));
            labels.append(part.value(u"family"));
            const auto terms = query.split(u' ', Qt::SkipEmptyParts);
            if (std::all_of(terms.cbegin(), terms.cend(), [&](const QString &term) {
                return std::any_of(labels.begin(), labels.end(), [&](const auto &label) {
                    return label.toString().contains(term, Qt::CaseInsensitive);
                });
            })) matches.emplace_back(1000, i);
        } else {
            auto searchable = part;
            if (!native.isEmpty()) {
                auto aliases = part.value(u"applicationAliases").toArray();
                for (const auto &entry : native) {
                    const auto record = entry.toObject();
                    for (const auto key : {QStringView(u"manufacturer"), QStringView(u"userLabel"), QStringView(u"family"), QStringView(u"description")})
                        if (!record.value(key).toString().isEmpty()) aliases.append(record.value(key));
                }
                searchable[u"applicationAliases"] = aliases;
            }
            if (!linked.isEmpty()) {
                auto aliases = searchable.value(u"applicationAliases").toArray();
                for (const auto &link : linked)
                    for (const auto &alias : link.toObject().value(u"applicationAliases").toArray()) aliases.append(alias);
                searchable[u"applicationAliases"] = aliases;
            }
            auto applications=m_applications[i];
            if(deviceFilters)std::erase_if(applications,[&](const auto &a){return !filteredApplications(a);});
            if (const auto score = io::connectorSearchRelevance(searchable, applications,m_search->text(),explicitPort)) matches.emplace_back(*score, i);
        }
    }
    if(m_historyFilter->currentIndex()==2)std::stable_sort(matches.begin(),matches.end(),[&](const auto &a,const auto &b){
        return history.indexOf(partHistoryKey(m_rows[a.second]))<history.indexOf(partHistoryKey(m_rows[b.second]));
    });else std::sort(matches.begin(), matches.end());
    for (const auto &[score, i] : matches) {
        Q_UNUSED(score);
        const QJsonObject &part = m_rows[i];
        const auto minimum = part.value(u"serviceMinC");
        const auto maximum = part.value(u"serviceMaxC");
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        QString variant;
        const int count = part.value(u"cavityCount").toInt(int(part.value(u"cavities").toArray().size()));
        if (count > 0) {
            const QString contacts = part.value(u"contacts").toString();
            const QString key = part.value(u"keyCode").toString();
            variant = tr("%1 pos.").arg(count);
            if (contacts == u"male") variant += tr(" / pins");
            if (contacts == u"female") variant += tr(" / sockets");
            if (key == u"unlettered") variant += tr(" / no lettered key");
            else if (!key.isEmpty()) variant += tr(" / Key %1").arg(key);
        }
        const bool reference = part.contains(u"referenceKey");
        const QString number = reference ? part.value(u"supplierCode").toString(part.value(u"referenceKey").toString())
                                         : (part.value(u"category").toString() == u"boots-backshells" ? catalogOrderingDisplay(part) : part.value(u"partNumber").toString());
        QStringList cells{catalogCategoryLabel(part.value(u"category").toString()),
                                part.value(u"manufacturer").toString(), number,
                                catalogFamilyLabel(part), reference ? tr("Supplier reference") : part.value(u"type").toString(),
                                reference ? tr("Awaiting verification") : part.contains(u"native") ? tr("Native record")
                                    : part.value(u"verification").toString(u"unreviewed"_s),
                                minimum.isDouble() || maximum.isDouble()
                                    ? u"%1 … %2"_s.arg(displayValue(minimum), displayValue(maximum)) : QString(),
                                variant, reference ? QString() : catalogBootStatusLabel(m_bootStatuses[i]), part.value(u"userLabel").toString(),QString(),QString()};
        auto applications=m_applications[i];
        if(deviceFilters)std::erase_if(applications,[&](const auto &a){return !filteredApplications(a);});
        if(const auto *app=io::bestApplication(applications,m_search->text())){
            cells[UsedOnColumn]=io::deviceApplicationName(*app->device)+(io::deviceVariantName(*app->device).isEmpty()?QString():u" / "_s+io::deviceVariantName(*app->device))
                +u" / "_s+app->device->source.revision;
            cells[PortColumn]=io::devicePortName(*app->device,*app->port)+u" / "_s+app->side;
            if(applications.size()>1)cells[UsedOnColumn]+=tr(" +%1").arg(applications.size()-1);
        }
        for (int column = 0; column < cells.size(); ++column) {
            auto *item = new QTableWidgetItem(cells[column]);
            if (reference || part.contains(u"sensorId") || part.contains(u"deviceId") || column != CustomNameColumn)
                item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            item->setToolTip(column == FamilyColumn && cells[column] != part.value(u"family").toString()
                ? cells[column] + u" - "_s + part.value(u"family").toString() : cells[column]);
            m_table->setItem(row, column, item);
        }
        if (newerPinoutAvailable(part))
            m_table->item(row, PositionsColumn)->setToolTip(variant + u'\n' + tr("Verified pinout available in Update Library."));
        QStringList allUses;for(const auto &app:m_applications[i])allUses<<io::deviceApplicationText(app);
        if(!allUses.empty()){m_table->item(row,UsedOnColumn)->setToolTip(allUses.join(u'\n'));m_table->item(row,PortColumn)->setToolTip(allUses.join(u'\n'));}
        m_table->item(row, 0)->setData(Qt::UserRole, qulonglong(i));
        auto identity = reference ? part.value(u"referenceKey").toString() : cat::identity(part);
        if (part.contains(u"sensorId")) identity = u"sensor:"_s + part.value(u"sensorId").toString();
        if (part.contains(u"deviceId")) identity = u"device:"_s + part.value(u"deviceKey").toString();
        m_table->item(row, 0)->setData(Qt::UserRole + 1,identity);
    }
    if (m_sortColumn >= 0)
        m_table->sortItems(m_sortColumn, m_sortOrder);
    if (!selection.isEmpty()) {
        for (int row = 0; row < m_table->rowCount(); ++row) {
            if (m_table->item(row, 0)->data(Qt::UserRole + 1) != selection) continue;
            m_table->setCurrentCell(row, PartNumberColumn);
            m_table->selectRow(row);
            break;
        }
    }
    m_matchCount->setText(tr("%n match(es)", nullptr, m_table->rowCount()));
    QStringList unavailable;
    if(m_historyFilter->currentIndex()>0)for(const auto &key:history)if(key.startsWith(u"part:")&&
        std::none_of(m_rows.begin(),m_rows.end(),[&](const auto &part){return partHistoryKey(part)==key;}))unavailable<<key;
    if(!unavailable.empty())m_matchCount->setText(m_matchCount->text()+tr(" | %1 unavailable").arg(unavailable.size()));
    m_matchCount->setToolTip(unavailable.join(u'\n'));
    showDetails();
    if (!selection.isEmpty() && selected().isEmpty() && m_table->rowCount()>0) {
        m_details->setPlainText(tr("The previous selection is no longer available in these results. Select a part to continue."));
    } else if (!selection.isEmpty()) {
        m_table->verticalScrollBar()->setValue(scroll);
        m_details->verticalScrollBar()->setValue(detailScroll);
    }
}

QJsonObject CatalogPage::selected() const
{
    const auto selected = m_table->selectedItems();
    if (selected.isEmpty())
        return {};
    const auto *first = m_table->item(selected.front()->row(), 0);
    if (!first)
        return {};
    const size_t index = size_t(first->data(Qt::UserRole).toULongLong());
    return index < m_rows.size() ? m_rows[index] : QJsonObject{};
}

void CatalogPage::requestPlacement(bool layout,bool complete)
{
    const auto part=selected();
    if(part.value(u"category").toString()!=u"connectors"||part.contains(u"referenceKey"))return;
    CatalogPlacementRequest request;request.part=part;request.layout=layout;
    auto apps=io::connectorApplications(part,m_library);
    if(complete)std::erase_if(apps,[](const auto &app){return !io::devicePlacementAllowed(*app.device);});
    QStringList choices;
    std::vector<io::DeviceApplication> options;
    QSet<QString> keypadConfigurations;
    if(!complete)choices<<tr("Generic housing (blank pins; no application functions)");
    for(const auto &app:apps) {
        QString label=io::deviceApplicationText(app);
        if(io::isRotaryKeypad(*app.device)) {
            const auto key=app.device->id+(app.mate?u"/mate"_s:u"/device"_s);
            if(keypadConfigurations.contains(key))continue;
            keypadConfigurations.insert(key);
            label=tr("%1 — %2 complete package (C + I), %3").arg(io::deviceApplicationName(*app.device),io::deviceVariantName(*app.device),app.mate?tr("harness mates"):tr("device side"));
        }
        if(!io::devicePlacementAllowed(*app.device))label+=tr(" — review only (held)");
        choices<<label;options.push_back(app);
    }
    int index=-1;
    if(!options.empty()) {
        bool ok=false;const auto picked=QInputDialog::getItem(this,tr("Choose connector application"),
            tr("Select the intended configuration for %1").arg(part.value(u"partNumber").toString()),choices,0,false,&ok);
        if(!ok)return;
        index=choices.indexOf(picked)-(complete?0:1);
    }
    if(index>=0&&size_t(index)<options.size()) {
        const auto &app=options[size_t(index)];
        if(!io::devicePlacementAllowed(*app.device)) {
            emit deviceReferenceRequested(app.device->id,app.port->role,app.mate);
            return;
        }
        request.device=*app.device;
        request.mate=app.mate;
        if(!complete&&!io::isRotaryKeypad(*app.device))request.device->connectors={*app.port};
    }else if(complete)return;
    emit placementRequested(request);
}

void CatalogPage::showDetails()
{
    const auto part = selected();
    const bool connectorSelected=part.value(u"category").toString()==u"connectors"&&!part.contains(u"referenceKey");
    auto cavityRecord=part;
    if(part.contains(u"native"))cavityRecord[u"cavities"]=part.value(u"native").toObject().value(u"cavityLabels");
    const auto cavity=connectorSelected?connectorCavities(cavityRecord):ConnectorCavityDefinition{};
    const bool eligible=connectorSelected&&cavity.valid()&&part.value(u"verification").toString()!=u"conflict";
    const auto apps=connectorSelected?io::connectorApplications(part,m_library):std::vector<io::DeviceApplication>{};
    const bool placeableApp=std::any_of(apps.begin(),apps.end(),[](const auto &app){return io::devicePlacementAllowed(*app.device);});
    const bool sensorRow = part.contains(u"sensorId");
    m_placeSensor->setVisible(sensorRow);
    const auto sensor = sensorRow ? io::review::sensor(m_library,part.value(u"sensorId").toString()) : QJsonObject{};
    const bool held = sensor.value(u"status").toString() == u"hold" &&
                      sensor.value(u"origin").toString() != u"user";
    m_placeSensor->setText(held ? tr("Compare sensor") : tr("Add Sensor"));
    m_placeSensor->setEnabled(sensorRow && !sensor.isEmpty());
    m_placeSensor->setToolTip(held ? tr("Review the held record and calculate an estimate. Placement is unavailable.") : QString());
    m_placeSchematic->setEnabled(eligible);m_placeLayout->setEnabled(eligible);m_placeComplete->setEnabled(placeableApp);
    const auto explanation=eligible?tr("Place the exact selected housing or choose a documented device application."):tr("Select an eligible connector or header with an unambiguous cavity definition.");
    m_placeSchematic->setToolTip(explanation);m_placeLayout->setToolTip(explanation);
    m_placeComplete->setToolTip(placeableApp?tr("Choose the linked device configuration."):tr("No placeable device configuration is linked."));
    const bool special = part.contains(u"sensorId") || part.contains(u"deviceId");
    m_favorite->setEnabled(!special&&!part.isEmpty()&&!part.contains(u"referenceKey"));
    m_favorite->setText(catalogFavorites().contains(partHistoryKey(part))?tr("Remove Favorite"):tr("Add to Favorites"));
    m_clearHistory->setEnabled(m_historyFilter->currentIndex()>0);
    m_removeRecent->setEnabled(!part.isEmpty()&&catalogRecents().contains(partHistoryKey(part)));
    m_applicationPreview->setEnabled(special || !apps.empty());
    m_applicationPreview->setText(part.contains(u"sensorId") ? tr("Open sensor") :
                                  part.contains(u"deviceId") ? tr("Open device") : tr("Application Pinout"));
    m_identityLabel->setVisible(!part.isEmpty());
    m_pinout->hide();
    m_pinoutPicture->setPicture({});
    m_pinoutPicture->hide();
    m_pinoutCaption->clear();
    if (part.isEmpty()) {
        m_details->setPlainText(m_table->rowCount() == 0
            ? tr("No matching parts. Adjust the filters or add a record.")
            : tr("Select a part to view its specifications and sources."));
        return;
    }
    if (special) {
        m_identityLabel->setText(part.value(u"manufacturer").toString()+u" · "_s+part.value(u"partNumber").toString());
        if (part.contains(u"sensorId")) {
            m_details->setHtml(sensorDetailsHtml(io::review::sensor(m_library,part.value(u"sensorId").toString())));
        } else if (const auto *device=m_devices.value(part.value(u"deviceKey").toString())) {
            QStringList ports;
            for (const auto &port : device->connectors)
                ports << io::devicePortName(*device,port)+u" · "_s+io::devicePortIdentity(port);
            m_details->setPlainText(io::deviceApplicationName(*device)+u'\n'+device->source.revision+u'\n'
                                    +part.value(u"verification").toString()+u'\n'+ports.join(u'\n'));
        }
        return;
    }
    if (part.contains(u"referenceKey")) {
        m_identityLabel->setText(part.value(u"description").toString().toHtmlEscaped());
        const auto heading = tr("Supplier reference only. Engineering selection is unavailable.");
        m_details->setHtml(u"<p><b>%1</b></p><p>%2</p><p>%3</p>"_s.arg(heading.toHtmlEscaped(),
            part.value(u"reviewReason").toString().toHtmlEscaped(),
            link(part.value(u"supplierUrl").toString(), tr("Open supplier reference"))));
        return;
    }
    m_identityLabel->setText(partLabel(part));
    const bool connector = part.value(u"category") == u"connectors"_s;
    m_pinout->setVisible(connector);
    const auto kind = connector ? pinoutReference(part).kind : PinoutKind::Unverified;
    const auto action = pinoutActionLabel(kind == PinoutKind::Unverified ? PinoutKind::Logical : kind);
    m_pinoutPicture->setAccessibleName(action.isEmpty() ? tr("Enlarge verified pinout") : action);
    m_pinoutPicture->setToolTip(action);
    const auto pinout = connector ? catalogPinoutIllustration(part) : QImage{};
    m_pinout->setMaximumHeight(pinout.isNull() ? m_pinout->sizeHint().height() : QWIDGETSIZE_MAX);
    m_pinoutPicture->setPicture(pinout);
    m_pinoutPicture->setVisible(!pinout.isNull());
    m_pinoutCaption->setText(connector ? catalogPinoutCaption(part) : QString());
    m_pinoutCaption->setToolTip(m_pinoutCaption->text());
    QString html = specifications(part, m_bootIndex->status(part));
    const auto selectedRef = catalogReference(part);
    const auto review = io::review::mechanical(part);
    const auto section = part.value(u"type").toString()==u"connector-boot" ? u"boots"_s : u"connectors"_s;
    const auto accepted = io::review::acceptedEvidence(m_library,section,selectedRef);
    if (!accepted.isEmpty()) html += tr("<p>Reviewed evidence fields: %1</p>").arg(accepted.keys().join(u", "_s).toHtmlEscaped());
    const auto carryover=io::review::index().value(u"carryover").toObject();
    QStringList references;
    for (auto it=carryover.begin();it!=carryover.end();++it) {
        const auto row=it.value().toObject();
        if (row.value(u"articleRef").toString()!=selectedRef) continue;
        const auto reviewed=io::review::acceptedEvidence(m_library,u"carryover",it.key());
        references << tr("%1 · %2 · %3").arg(it.key(),row.value(u"record_type").toString(),row.value(u"status").toString()).toHtmlEscaped()
            + (reviewed.isEmpty() ? QString() : tr(" · Reviewed: %1").arg(reviewed.keys().join(u", "_s).toHtmlEscaped()));
    }
    if (!references.isEmpty()) html+=u"<h4>"_s+tr("Contact and material evidence")+u"</h4>"_s+references.join(u"<br>"_s);
    if (!review.isEmpty()) {
        const auto identity = review.value(u"index").toObject();
        html += u"<h4>"_s + tr("Rear geometry and installation review") + u"</h4>"_s;
        html += u"<p>"_s + identity.value(u"next_check").toString().toHtmlEscaped() + u"</p>"_s;
        const auto model = identity.value(u"step_model").toString();
        if (!model.isEmpty()) html += tr("STEP %1 · planning evidence only").arg(model).toHtmlEscaped();
        for (const auto &value : review.value(u"Sections").toArray()) {
            const auto section = value.toObject();
            html += u"<br>"_s + tr("Depth %1 mm · outer perimeter %2 mm · spans %3 × %4 mm")
                .arg(section.value(u"depth").toString(), section.value(u"outer_P").toString(),
                     section.value(u"x_span").toString(),section.value(u"y_span").toString()).toHtmlEscaped();
            if (section.contains(u"convex_wrap")) html += tr(" · convex wrap %1 mm").arg(section.value(u"convex_wrap").toString());
            if (section.value(u"mesh_scope").toString() == u"incomplete mesh") html += tr(" · mesh excluded");
        }
        for (const auto &group : {QStringLiteral("Final5"),QStringLiteral("Review8"),QStringLiteral("Review97"),
             QStringLiteral("MolexBoxes"),QStringLiteral("MolexPassage"),QStringLiteral("SicmaDimensions"),
             QStringLiteral("Circular"),QStringLiteral("Open"),QStringLiteral("Accessories"),QStringLiteral("Routes")}) {
            for (const auto &value : review.value(group).toArray()) {
                const auto entry = value.toObject();
                QStringList lines;
                for (auto it = entry.begin(); it != entry.end(); ++it) {
                    if (it.key() == u"part") continue;
                    const auto content = it.value().toString();
                    if (content.startsWith(u"https://")) lines << link(content, tr("Source"));
                    else if (!content.isEmpty()) lines << (it.key() + u" "_s + content).toHtmlEscaped();
                }
                html += u"<p>"_s + lines.join(u" · "_s) + u"</p>"_s;
            }
        }
    }
    QStringList relationships;
    for (const auto &record : m_library.catalogParts) {
        for (const auto &entry : record.value(u"details").toObject().value(u"hardwareRelationships").toArray()) {
            const auto relation = entry.toObject();
            if (relation.value(u"accessoryRef").toString() != selectedRef && relation.value(u"targetRef").toString() != selectedRef)
                continue;
            relationships << tr("%1 → %2 · %3 · %4 · %5").arg(relation.value(u"accessory").toString(),
                relation.value(u"target").toString(), relation.value(u"type").toString(), relation.value(u"gate").toString(),
                relation.value(u"conditions").toString()).toHtmlEscaped() + u" · "_s
                + link(relation.value(u"source").toString(), tr("Source"));
        }
    }
    // Width-only evidence remains a screen even when no installed relationship exists.
    if (part.value(u"partNumber").toString() == u"PLT4H-TL76" || part.value(u"partNumber").toString() == u"151-00554") {
        for (const auto &other : m_library.catalogParts) {
            const auto screen = calc::hardwareScreen(part, other);
            const auto reverse = calc::hardwareScreen(other, part);
            if (!screen.isEmpty() || !reverse.isEmpty())
                relationships << tr("%1 · %2").arg(other.value(u"partNumber").toString(), screen + reverse).toHtmlEscaped();
        }
    }
    if (!relationships.isEmpty())
        html += u"<h4>%1</h4><p>%2</p>"_s.arg(tr("Mounting hardware relationships"), relationships.join(u"<br>"_s));
    if(!apps.empty()){
        html+=u"<h4>"_s+tr("Documented device applications").toHtmlEscaped()+u"</h4>"_s;
        for(const auto &app:apps)html+=u"<p>%1<br><a href='%2'>%3</a></p>"_s.arg(io::deviceApplicationText(app).toHtmlEscaped(),
            app.device->source.url.toString().toHtmlEscaped(),app.device->source.title.toHtmlEscaped());
    }
    const auto aliases = m_nativeAlternatives.value(catalogReference(part));
    if (!aliases.isEmpty()) {
        html += u"<h4>%1</h4><p>%2</p>"_s.arg(tr("Linked native records").toHtmlEscaped(),
            tr("These exact article identities share one search result. Original definitions and personal names remain editable in the native library tabs. Review any differing fields here.").toHtmlEscaped());
        for (const auto &value : aliases) {
            const auto alias = value.toObject();
            html += u"<p><b>%1 %2</b> %3</p><table width='100%'>"_s.arg(alias.value(u"manufacturer").toString().toHtmlEscaped(),
                alias.value(u"partNumber").toString().toHtmlEscaped(), alias.value(u"userLabel").toString().toHtmlEscaped());
            const auto native = alias.value(u"native").toObject();
            for (auto it = native.begin(); it != native.end(); ++it) {
                const QString catalogField = it.key() == u"cavityLabels" ? u"cavities"_s : it.key();
                const auto current = part.value(catalogField);
                const QString comparison = current.isUndefined() || current == it.value() ? QString()
                    : tr(" ? Catalog: %1").arg(displayValue(current));
                html += u"<tr><td>%1</td><td>%2%3</td></tr>"_s.arg(it.key().toHtmlEscaped(),
                    displayValue(it.value()).toHtmlEscaped(), comparison.toHtmlEscaped());
            }
            html += u"</table>"_s;
        }
    }
    html += catalogDescriptionLinks(m_library, part, &*m_bootIndex);
    if (newerPinoutAvailable(part))
        html += u"<p><b>%1</b></p>"_s.arg(tr("A verified pinout is available in Update Library. Review the existing and incoming values.").toHtmlEscaped());
    if (!pinout.isNull())
        html += u"<p><b><a href=\"tbh:catalog-pinout\">%1</a></b></p>"_s.arg((action + u"…"_s).toHtmlEscaped());
    html += u"<h4>%1</h4>"_s.arg(tr("Technical documentation").toHtmlEscaped());
    QSet<QString> urls;
    auto appendLink = [&](const QString &url, const QString &label) {
        const QString anchor = link(url, label);
        if (anchor.isEmpty() || urls.contains(url))
            return;
        urls.insert(url);
        html += u"<p><b>%1</b><br>%2</p>"_s.arg(anchor, url.toHtmlEscaped());
    };
    const bool supplement = kind != PinoutKind::Unverified && part.value(u"physicalFaces").toArray().isEmpty();
    if (supplement) {
        const auto source = pinoutReference(part).source;
        appendLink(source.value(u"url").toString(), tr("Open pinout reference"));
        for (const auto &entry : source.value(u"corroboratingSources").toArray())
            appendLink(entry.toObject().value(u"url").toString(), tr("Open supporting reference"));
    }
    appendLink(part.value(u"productUrl").toString(), tr("Open manufacturer product page"));
    appendLink(part.value(u"datasheetUrl").toString(), tr("Open datasheet"));
    for (const auto &value : m_supplierMatches.value(catalogReference(part))) {
        const auto seller = value.toObject();
        appendLink(seller.value(u"supplierUrl").toString(), tr("Supplier reference %1").arg(seller.value(u"supplierCode").toString()));
    }
    for (const auto &doc : cat::sourceProvenance(part)) {
        const QString title = doc.title.isEmpty() ? tr("Source") : doc.title;
        QStringList info;
        for (const auto &value : {doc.authority,doc.documentNumber,doc.revision,doc.publicationDate,doc.locator,doc.reviewedAt}) {
            if (!value.isEmpty()) info << value.toHtmlEscaped();
        }
        if (doc.accessStatus == u"blocked" && kind == PinoutKind::Physical)
            info << tr("Historical source access blocked. See the separate verified drawing above.").toHtmlEscaped();
        else if (!doc.accessStatus.isEmpty()) info << doc.accessStatus.toHtmlEscaped();
        html += u"<p><b>%1</b><br>%2</p>"_s.arg(title.toHtmlEscaped(), info.join(u" · "_s));
        if (!doc.fields.isEmpty()) html += u"<p>%1</p>"_s.arg(tr("Referenced fields: %1").arg(doc.fields.join(u", "_s)).toHtmlEscaped());
        const QString label = doc.kind == u"drawing" ? tr("Open drawing") : doc.kind == u"datasheet" ? tr("Open datasheet")
            : doc.kind == u"product" ? tr("Open manufacturer product page") : tr("Open source");
        appendLink(doc.currentUrl, label);
        appendLink(doc.url, label);
        for (const auto &url : doc.alternateUrls) appendLink(url, tr("Open alternate source"));
    }
    for (const auto &url : part.value(u"native").toObject().value(u"datasheets").toArray())
        appendLink(url.toString(), tr("Open reference"));
    if (urls.isEmpty())
        html += u"<p>%1</p>"_s.arg(tr("No documentation links recorded.").toHtmlEscaped());
    html += u"<h4>%1</h4>"_s.arg(tr("Additional source information").toHtmlEscaped());
    if (!part.contains(u"native")) {
        Library model = m_library;
        addCatalogSelectorParts(model);
        const auto selection = catalogSelection(model, part);
        using Path = CatalogSelectionPath;
        if(connectorSelected&&selection.path!=Path::Connector){
            m_placeSchematic->setEnabled(false);m_placeLayout->setEnabled(false);
            const auto unavailable=tr("This exact connector is unavailable in the effective housing selector. Review its identity and cavity definition.");
            m_placeSchematic->setToolTip(unavailable);m_placeLayout->setToolTip(unavailable);
        }
        QString availability;
        switch (selection.path) {
        case Path::Wire: availability = tr("Available: select a wire in Schematic > Properties > Wire type."); break;
        case Path::Sleeving: availability = tr("Available: select a branch in Layout > Manage Layers… > Add Additional Protection Layer > Library part."); break;
        case Path::Connector: availability = tr("Available: select a connector in Schematic > Properties > Part number (library dropdown for connectors and headers)."); break;
        case Path::PinPart: availability = tr("Available: select a connector and use the terminal, seal or plug part-number selector in its pin table."); break;
        case Path::Cable: availability = tr("Available: select a bought cable > Choose Cable from Catalog… (matching conductor count)."); break;
        case Path::Ring: availability = tr("Available: select an eyelet/ring terminal > Choose Ring Terminal from Catalog…"); break;
        case Path::Tape: availability = tr("Available: select a branch in Layout > Manage Layers… > Add Additional Protection Layer > Library part (tape), or right-click the branch > Add Tape / Wrap… . Wrap quantity and fit require documented inputs."); break;
        case Path::Clamp: availability = tr("Available: select a Zip tie / strain relief in Layout > Review Clamp Size… . Explicit selection is independent of diameter fit."); break;
        case Path::Backshell: availability = tr("Available: select a connector assigned to %1, then Properties > Backshell > Catalog… (documented compatible choices). Documented compatibility is not universal fit.").arg(selection.contexts.join(u"; "_s)); break;
        case Path::ConnectorBoot: availability = tr("Available for %1 in connector Properties. Select the boot separately from the housing. Check bundle diameter and installation clearance.").arg(selection.contexts.join(u"; "_s)); break;
        case Path::BreakoutBoot: availability = tr("Available at a branch point in Layout Properties. Match every drawing opening to a branch. Installed fit requires separate evidence."); break;
        case Path::Label: availability = tr("Available: select a Label in Layout > Properties > Catalog… beside Part number (Choose Label Stock from Catalog). Stock selection does not set coverage or dimensions."); break;
        case Path::Tie: availability = tr("Available: select a Zip tie / strain relief in Layout > Properties > Catalog… beside Part number (Choose Cable Tie from Catalog). One placed tie is one piece; package quantity is separate."); break;
        case Path::Lacing: availability = tr("Available: select a branch in Layout > Manage Layers… > Add Installed Lacing. Measure the installed peak for bundle sizing."); break;
        case Path::Splice: availability = tr("Available: select a splice in Schematic > Properties > Choose Splice from Catalog. Check assembly compatibility before purchasing."); break;
        case Path::Adhesive: availability = tr("Available: BOM > Other Items > Add Catalog Adhesive. Enter the quantity for your build."); break;
        case Path::None: {
            const auto type = part.value(u"type").toString();
            const auto category = part.value(u"category").toString();
            if (type == u"wire")
                availability = tr("Catalog only. The Wire type selector requires an unambiguous gauge and insulated OD. Missing or disputed dimensions are not used.");
            else if (category == u"connectors")
                availability = tr("Catalog only. The shared connector/header selector requires an unambiguous part number and documented positions. A conflicting identity or existing custom part may prevent assignment.");
            else if (category == u"boots-backshells")
                availability = tr("Catalog only. No documented, unambiguous housing assignment is available for this accessory.");
            else if (category == u"splices-shield-terminations")
                availability = tr("Catalog only. Dedicated shield/drain termination selection is not implemented.");
            else if (category == u"adhesives")
                availability = tr("Catalog only. Dedicated adhesive application/consumption selection is not implemented.");
            else availability = tr("Catalog only. No unambiguous typed selector entry is available for this record.");
            break;
        }}
        if (part.value(u"verification").toString() == u"conflict")
            availability += tr(" Conflicting source evidence; fit remains unknown where the required dimensions are disputed.");
        else if (selection.path != Path::None)
            availability += tr(" Selectable does not certify fit, dimensions or installation.");
        if (selection.path == Path::Clamp && (!part.value(u"applicationMinMm").isDouble() || !part.value(u"applicationMaxMm").isDouble()))
            availability += tr(" Diameter fit is unknown: at least one application diameter limit is unavailable.");
        if (selection.path == Path::Tape && (!part.value(u"tapeWidthMm").isDouble() || !part.value(u"tapeThicknessMm").isDouble()))
            availability += tr(" Tape width or thickness is unavailable; automatic wrap quantity may be unknown.");
        html += u"<p><b>%1</b></p>"_s.arg(availability.toHtmlEscaped());
    }
    if (supplement)
        html += u"<p>%1</p>"_s.arg(tr("Saved catalog notes below may predate the pinout reference. See the diagram above for current drawing coverage.").toHtmlEscaped());
    const auto notes = part.value(u"notes").toString();
    if (!notes.isEmpty())
        html += u"<p>%1</p>"_s.arg(notes.toHtmlEscaped());
    const auto technical = part.value(u"details").toObject();
    const auto dispute = technical.value(u"technicalDispute").toObject();
    if (!dispute.isEmpty()) {
        QStringList values;
        for (const auto &value : dispute.value(u"values").toArray())
            values << value.toString();
        html += u"<p><b>%1</b><br>%2<br>%3</p>"_s.arg(dispute.value(u"field").toString().toHtmlEscaped(),
            values.join(QStringLiteral(" · ")).toHtmlEscaped(), dispute.value(u"restriction").toString().toHtmlEscaped());
    }
    if (const auto procurement = technical.value(u"procurementHold").toString(); !procurement.isEmpty())
        html += u"<p>%1</p>"_s.arg(tr("Manufacturer article procurement hold. %1").arg(procurement).toHtmlEscaped());
    const auto bundleRanges = technical.value(u"bundleDiameterRanges").toObject();
    for (const auto &[key, description] : {std::pair{u"soft"_s, tr("Soft bundle")}, std::pair{u"hard"_s, tr("Hard bundle")}}) {
        const auto range = bundleRanges.value(key).toObject();
        if (!range.isEmpty())
            html += u"<p>%1 · %2–%3 mm</p>"_s.arg(description.toHtmlEscaped(),
                displayValue(range.value(u"minimumMm")), displayValue(range.value(u"maximumMm")));
    }
    const auto tests = part.value(u"thermalTests").toArray();
    if (tests.isEmpty()) {
        if (part.value(u"category").toString() == u"heat-shrink")
            html += u"<p>%1</p>"_s.arg(tr("Measured thermal protection: data unavailable.").toHtmlEscaped());
    } else {
        html += u"<h4>%1</h4>"_s.arg(tr("Measured thermal protection").toHtmlEscaped());
        for (const auto &value : tests) {
            const QJsonObject test = value.toObject();
            const auto delta = test.value(u"deltaC");
            const auto source = test.value(u"sourceC");
            const QString result = delta.isDouble()
                ? tr("Reduction %1 °C").arg(displayValue(delta)) : tr("Reduction unavailable");
            const QString conditions = source.isDouble()
                ? tr("Radiant source %1 °C").arg(displayValue(source)) : QString();
            html += u"<p><b>%1</b> %2<br>%3</p>"_s.arg(result.toHtmlEscaped(), conditions.toHtmlEscaped(),
                cat::fieldText(test).toHtmlEscaped());
        }
    }
    m_details->setHtml(html);
    m_details->moveCursor(QTextCursor::Start);
    m_details->verticalScrollBar()->setValue(0);
}

void CatalogPage::edit(bool copy, bool add)
{
    QJsonObject part = add ? QJsonObject{} : selected();
    if (!add && (part.isEmpty() || part.contains(u"native") || part.contains(u"referenceKey")
                 || part.contains(u"sensorId") || part.contains(u"deviceId"))) {
        QMessageBox::information(this, tr("Catalog"), tr("Select a professional part. Use the existing library tabs to edit native records."));
        return;
    }
    const auto current = m_read();
    if (!current)
        return;
    if (add) {
        QStringList labels;
        std::vector<const cat::Type *> choices;
        for (const auto &type : cat::types()) {
            if (type.nativeArray || (!category().isEmpty() && category() != QLatin1StringView(type.category)))
                continue;
            choices.push_back(&type);
            labels << u"%1 — %2"_s.arg(catalogCategoryLabel(QString::fromLatin1(type.category)), QLatin1StringView(type.name));
        }
        bool ok = false;
        const QString choice = QInputDialog::getItem(this, tr("Add catalog part"), tr("Component type"), labels, 0, false, &ok);
        if (!ok)
            return;
        const auto *type = choices[size_t(labels.indexOf(choice))];
        part = {{u"schemaVersion"_s, cat::schemaVersion}, {u"category"_s, QString::fromLatin1(type->category)},
                {u"type"_s, QString::fromLatin1(type->name)}};
    }
    const QString originalKey = copy || add ? QString() : cat::identity(part);
    if (copy) {
        part.remove(u"partNumber");
        part.remove(u"locked");
        part.remove(u"verification");
    }
    QDialog editor(this);
    editor.setWindowTitle(add || copy ? tr("New Catalog Part") : tr("Edit Catalog Part"));
    editor.resize(700, 650);
    auto *layout = new QVBoxLayout(&editor);
    auto *scroll = new QScrollArea(&editor);
    scroll->setWidgetResizable(true);
    auto *body = new QWidget(scroll);
    auto *form = new QFormLayout(body);
    scroll->setWidget(body);
    layout->addWidget(scroll);
    struct Input { const cat::Field *field; QWidget *widget; QString initialText; };
    std::vector<Input> inputs;
    for (const auto &field : cat::fields()) {
        const QLatin1StringView key(field.key);
        if (field.required || key == u"native" || !cat::applies(field, part.value(u"category").toString()))
            continue;
        const QString name = QString::fromLatin1(field.header);
        const QString value = displayValue(part.value(QLatin1StringView(field.key)));
        QWidget *widget;
        if (field.type == cat::ValueType::Array || field.type == cat::ValueType::Object
            || key == u"description" || key == u"notes") {
            auto *multi = new QPlainTextEdit(value, body);
            multi->setMaximumHeight(multi->fontMetrics().height() * 4);
            widget = multi;
        } else if (*field.tokens || field.type == cat::ValueType::Boolean) {
            auto *options = new QComboBox(body);
            options->addItem(QString());
            options->addItems(QString::fromLatin1(field.type == cat::ValueType::Boolean ? "false true" : field.tokens).split(u' '));
            options->setCurrentText(value);
            widget = options;
        } else {
            widget = new QLineEdit(value, body);
        }
        widget->setAccessibleName(name);
        widget->setToolTip(QString::fromLatin1(field.description));
        if (!add && !copy && (key == u"manufacturer" || key == u"partNumber")) {
            auto *identity = qobject_cast<QLineEdit *>(widget);
            identity->setReadOnly(true);
            identity->setToolTip(tr("Duplicate the record to enter a different manufacturer or part number."));
        }
        form->addRow(name, widget);
        inputs.push_back({&field, widget, inputText(widget)});
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &editor);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &editor, [&] {
        QJsonObject updated = part;
        for (const auto &[field, widget, initialText] : inputs) {
            const QString value = inputText(widget);
            if (value == initialText)
                continue;
            const QLatin1StringView key(field->key);
            if (value.isEmpty())
                updated.remove(key);
            else
                updated[key] = cat::fieldValue(*field, value);
        }
        if (part.value(u"verification").toString() == u"reviewed"
            && updated.value(u"verification").toString() == u"reviewed" && updated != part)
            updated[u"verification"] = u"source-backed"_s;
        const QString error = cat::recordError(updated);
        if (!error.isEmpty()) {
            QMessageBox::warning(&editor, tr("Catalog part"), error);
            return;
        }
        auto after = *current;
        const QString newKey = cat::identity(updated);
        const auto same = std::find_if(after.catalogParts.begin(), after.catalogParts.end(), [&](const auto &entry) {
            return cat::identity(entry) == newKey;
        });
        if (newKey != originalKey && same != after.catalogParts.end()) {
            QMessageBox::warning(&editor, tr("Catalog part"), tr("This manufacturer, part number and type already exist."));
            return;
        }
        const auto previous = std::find_if(after.catalogParts.begin(), after.catalogParts.end(), [&](const auto &entry) {
            return cat::identity(entry) == originalKey;
        });
        if (previous == after.catalogParts.end())
            after.catalogParts.push_back(updated);
        else
            *previous = updated;
        change(*current, std::move(after), tr("Edit catalog part"));
        editor.accept();
    });
    editor.exec();
}

void CatalogPage::remove()
{
    const auto part = selected();
    if (part.isEmpty() || part.contains(u"native") || part.contains(u"referenceKey") || part.value(u"locked").toBool()
        || part.contains(u"sensorId") || part.contains(u"deviceId"))
        return;
    if (const auto current = m_read()) {
        auto after = *current;
        const QString key = cat::identity(part);
        std::erase_if(after.catalogParts, [&](const auto &entry) { return cat::identity(entry) == key; });
        auto deleted = after.libraryExtra.value(u"deletedCatalogIdentities").toArray();
        if (!deleted.contains(key))
            deleted.append(key);
        after.libraryExtra[u"deletedCatalogIdentities"] = deleted;
        change(*current, std::move(after), tr("Delete catalog part"));
    }
}

void CatalogPage::change(Library before, Library after, const QString &label)
{
    if (before != after)
        m_history->push(new ChangeLibrary(std::move(before), std::move(after), [this](const Library &next) {
            replace(next);
        }, label));
}

void CatalogPage::replace(const Library &library)
{
    m_write(library);
    m_library = library;
    refreshRecords();
}

void CatalogPage::exportCsv()
{
    if (const auto library = m_read())
        save(this, tr("Export Catalog CSV"), u"parts-catalog.csv"_s, tr("CSV files (*.csv)"),
             cat::exportCsv(*library, category()));
}

void CatalogPage::downloadTemplates()
{
    QString error;
    if (auto zip = cat::templateArchive(&error))
        save(this, tr("Download Catalog Templates"), u"parts-catalog-templates-v1.zip"_s,
             tr("ZIP archives (*.zip)"), *zip);
    else
        QMessageBox::warning(this, tr("Catalog templates"), error);
}

void CatalogPage::importFile()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Catalog"),
        {}, tr("Catalog CSV and packs (*.csv *.json)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (file.open(QIODevice::ReadOnly))
        reviewImport(file.readAll(), path.endsWith(u".json"_s, Qt::CaseInsensitive));
    else
        QMessageBox::warning(this, tr("Import Catalog"), file.errorString());
}

void CatalogPage::reviewMissingPacks(const QStringList &paths, bool includeChanges)
{
    const auto current = m_read();
    if (!current) return;
    // Compose the approved current catalog before filtering/previewing. The
    // cumulative Pro8 records explicitly supersede three starter housings;
    // never feed two competing definitions for one missing identity to import.
    QString error;
    const auto authoritative = libraryStore::defaultLibrary(&error);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("Library update failed"), error);
        return;
    }
    QSet<QString> identities;
    for (const auto &path : paths) {
        const auto data = io::readResource(path);
        if (!data) {
            QMessageBox::warning(this, tr("Library update failed"), tr("Cannot read %1").arg(path));
            return;
        }
        const auto pack = cat::previewPack(*data, {});
        if (!pack.error.isEmpty()) {
            QMessageBox::warning(this, tr("Library update failed"), tr("%1: %2").arg(path, pack.error));
            return;
        }
        for (const auto &row : pack.rows) {
            if (row.change != cat::Change::Add) {
                QMessageBox::warning(this, tr("Library update failed"), tr("Invalid bundled catalog entry. No changes were applied."));
                return;
            }
            identities.insert(cat::identity(row.incoming));
        }
    }
    Library candidates;
    for (const auto &part : authoritative.catalogParts)
        if (identities.remove(cat::identity(part))) candidates.catalogParts.push_back(part);
    if (!identities.isEmpty()) {
        QMessageBox::warning(this, tr("Library update failed"), tr("A bundled identity is missing from the approved current catalog. No changes were applied."));
        return;
    }
    auto combined = cat::previewCsv(cat::exportCsv(candidates), *current, false);
    reviewPreview(*current, std::move(combined), {}, true, false, includeChanges);
}

void CatalogPage::reviewImport(const QByteArray &data, bool pack, bool legacy, bool missingOnly)
{
    const auto current = m_read();
    if (!current)
        return;
    if (*current != m_library)
        m_history->clear();
    if (!pack && !legacy) {
        QString syntaxError;
        const auto rows = io::readCsvRecords(data, &syntaxError);
        if (!rows.empty()) {
            const auto &header = rows.front().cells;
            legacy = header.contains(u"Type"_s, Qt::CaseInsensitive)
                     && !header.contains(u"Schema version"_s, Qt::CaseInsensitive)
                     && !header.contains(u"Category"_s, Qt::CaseInsensitive);
        }
    }
    QStringList legacyProblems;
    cat::Preview preview;
    if (legacy) {
        const auto parts = io::readPartsCsv(data);
        legacyProblems = parts.problems;
        Library incoming;
        incoming.connectorParts = parts.connectorParts;
        incoming.pinParts = parts.pinParts;
        incoming.bootParts = parts.bootParts;
        preview = cat::previewCsv(cat::exportCsv(incoming), *current);
    } else {
        preview = pack ? cat::previewPack(data, *current) : cat::previewCsv(data, *current);
    }
    reviewPreview(*current, std::move(preview), legacyProblems, missingOnly, legacy);
}

void CatalogPage::reviewHistoricalLibrary(const QString &path)
{
    QFile source(path);
    QString error;
    const auto data = source.open(QIODevice::ReadOnly) ? source.readAll() : QByteArray{};
    if (!cat::hasUniqueJsonFields(data)) error = tr("Invalid JSON or duplicate JSON fields.");
    const auto historical = error.isEmpty() ? io::deserializeLibrary(data, &error) : std::nullopt;
    if (!historical) {
        QMessageBox::warning(this, tr("Recover Library"), tr("Could not read %1: %2").arg(path, error.isEmpty() ? source.errorString() : error));
        return;
    }
    const auto current = m_read();
    if (!current) return;
    auto preview = cat::previewCsv(cat::exportCsv(*historical), *current);
    for (auto &row : preview.rows) {
        if (row.change == cat::Change::Conflict && row.existing.value(u"native").toObject().value(u"locked").toBool())
            row.change = cat::Change::Locked;
    }
    reviewPreview(*current, std::move(preview), {}, false, false, false, path);
}

void CatalogPage::reviewPreview(const Library &current, cat::Preview preview, const QStringList &legacyProblems,
                                bool bundled, bool legacy, bool includeChanges, const QString &historicalPath)
{
    if (current != m_library) m_history->clear();
    if (!preview.error.isEmpty()) {
        QMessageBox::warning(this, tr("Import Catalog"), preview.error);
        return;
    }
    if (bundled) {
        std::erase_if(preview.rows, [&](const cat::Row &row) {
            if (row.change == cat::Change::Add) return false;
            if (includeChanges && (row.change == cat::Change::Conflict || row.change == cat::Change::Locked))
                return false;
            if (row.change == cat::Change::Invalid) ++preview.rejected;
            else ++preview.skipped;
            return true;
        });
        if (preview.rows.empty()) {
            const QString message = includeChanges ? tr("No missing records or changed values.") : tr("No missing records.");
            QMessageBox::information(this, tr("Bundled Catalog"),
                message + u' ' + tr("0 records added, 0 changed, %1 skipped, %2 rejected.").arg(preview.skipped).arg(preview.rejected));
            return;
        }
        const auto rank = [](const cat::Row &row) {
            if (row.change == cat::Change::Add) return 0;
            if (row.change == cat::Change::Conflict) return 1;
            return 2;
        };
        std::stable_sort(preview.rows.begin(), preview.rows.end(),
            [&](const auto &left, const auto &right) { return rank(left) < rank(right); });
    }
    QDialog dialog(this);
    dialog.setWindowTitle(!historicalPath.isEmpty() ? tr("Review Historical Library Recovery") : includeChanges ? tr("Review Bundled Library Updates")
        : bundled ? tr("Review Missing Bundled Records") : tr("Review Catalog Import"));
    dialog.resize(880, 540);
    auto *layout = new QVBoxLayout(&dialog);
    auto *summary = new QLabel(bundled
        ? tr("Missing records appear first. Changes to existing values and previously installed or removed records start unchecked.")
        : tr("New rows are selected. Existing values are kept unless you select a conflict."), &dialog);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    if (!historicalPath.isEmpty()) {
        auto *paths = new QLabel(tr("Source: %1\nDestination: %2\nThe source is read-only. Existing values, locked records and names are preserved unless an eligible conflict is explicitly selected.")
            .arg(QDir::toNativeSeparators(historicalPath), QDir::toNativeSeparators(libraryStore::userLibraryPath())), &dialog);
        paths->setWordWrap(true);
        paths->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(paths);
        const auto count = [&](cat::Change kind) { return std::count_if(preview.rows.begin(), preview.rows.end(), [&](const auto &row) { return row.change == kind; }); };
        layout->addWidget(new QLabel(tr("Additions: %1  Duplicates: %2  Conflicts: %3  Locked: %4  Invalid: %5")
            .arg(count(cat::Change::Add)).arg(count(cat::Change::Duplicate)).arg(count(cat::Change::Conflict))
            .arg(count(cat::Change::Locked)).arg(count(cat::Change::Invalid)), &dialog));
    }
    auto *selectedCount = new QLabel(&dialog);
    selectedCount->setAccessibleName(tr("Selected import count"));
    layout->addWidget(selectedCount);
    if (bundled) {
        const auto count = [&](cat::Change change) {
            return std::count_if(preview.rows.begin(), preview.rows.end(), [&](const auto &row) { return row.change == change; });
        };
        auto *totals = new QLabel(tr("Missing: %1   Changed: %2   Locked: %3")
            .arg(count(cat::Change::Add)).arg(count(cat::Change::Conflict)).arg(count(cat::Change::Locked)), &dialog);
        totals->setAccessibleName(tr("Library update totals"));
        layout->addWidget(totals);
    }
    if (!preview.packVersion.isEmpty())
        layout->addWidget(new QLabel(tr("Pack %1").arg(preview.packVersion), &dialog));
    auto *table = new QTableWidget(0, 5, &dialog);
    table->setAccessibleName(tr("Import decisions"));
    table->setHorizontalHeaderLabels({tr("Apply"), bundled ? tr("Pack") : tr("Line"), tr("Result"), tr("Part"), tr("Details")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(table, 1);
    auto *diff = new QTableWidget(0, 3, &dialog);
    diff->setAccessibleName(tr("Existing and incoming values"));
    diff->setHorizontalHeaderLabels({tr("Field"), tr("Existing"), tr("Incoming")});
    diff->setEditTriggers(QAbstractItemView::NoEditTriggers);
    diff->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    layout->addWidget(diff, 1);
    auto *showAll = new QCheckBox(tr("Show unchanged fields"), &dialog);
    layout->addWidget(showAll);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    const auto deleted = current.libraryExtra.value(u"deletedCatalogIdentities").toArray();
    const auto imported = current.libraryExtra.value(u"importedCatalogIdentities").toArray();
    auto declined = current.libraryExtra.value(u"declinedFactoryRevisions").toObject();
    for (const auto &row : preview.rows) {
        const int index = table->rowCount();
        table->insertRow(index);
        auto *choice = new QTableWidgetItem;
        const QString version = row.incoming.value(u"packVersion").toString();
        const auto identity = cat::identity(row.incoming);
        const bool deliberatelyDeleted = deleted.contains(identity);
        const auto history = bundled ? libraryStore::factoryRecordHistory(row.incoming) : QList<QJsonObject>{};
        const auto installed = [&](const QString &packVersion) {
            return !packVersion.isEmpty() && (current.catalogVersions.contains(packVersion)
                || std::any_of(current.catalogParts.begin(), current.catalogParts.end(), [&](const auto &p) {
                    return p.value(u"packVersion").toString() == packVersion;
                }));
        };
        bool previouslyInstalled = installed(version)
            || std::any_of(history.begin(), history.end(), [&](const auto &old) {
                return installed(old.value(u"packVersion").toString());
            });
        // A deliberate deletion of a superseded housing is still a deletion,
        // even if the newer pack has never been installed. Review, don't
        // preselect it merely because its approved definition changed.
        const auto pn = row.incoming.value(u"partNumber").toString();
        if (version == u"te-pro8-abc-termination-2026-12.1" ||
            (version == u"catalog-review-1-24-2026-12.1" && (pn == u"4-1437290-1" || pn == u"4-1437290-0"))) {
            const bool originalHousing=pn==u"4-1437290-1"||pn==u"1473416-1"||pn==u"4-1437290-0";
            const bool priorBcIdentity=pn==u"1473416-1"||pn==u"4-1437290-0"||pn==u"6473423-1"||pn==u"6473418-2"
                ||pn==u"6437288-1"||pn==u"2-6437285-5"||pn==u"2-6447232-3";
            previouslyInstalled |= (originalHousing&&installed(u"te-connectors-2026-12.2"_s))
                ||(priorBcIdentity&&installed(u"te-pro8-bc-mates-2026-12.1"_s))
                ||(originalHousing&&installed(u"te-pro8-abc-termination-2026-12.1"_s));
        }
        if ((version == u"te-dtm-12-key-d-2026-12.1" &&
             (pn == u"DTM04-12PD" || pn == u"DTM06-12SD" || pn == u"0413-204-2005")) ||
            (version == u"catalog-review-1-24-2026-12.1" && (pn == u"DTM04-12PD" || pn == u"DTM06-4S"))) {
            previouslyInstalled |= std::any_of(current.catalogVersions.begin(), current.catalogVersions.end(),
                [](const QString &v) { return v.startsWith(u"te-connectors-2026-12.") || v.startsWith(u"hardware-2026-12."); });
        }
        if (row.change == cat::Change::Add || row.change == cat::Change::Conflict)
            choice->setCheckState(row.change == cat::Change::Add &&
                (!bundled || (!previouslyInstalled && !deliberatelyDeleted)) ? Qt::Checked : Qt::Unchecked);
        choice->setData(Qt::UserRole, row.change == cat::Change::Add && !previouslyInstalled && !deliberatelyDeleted);
        const bool previouslyDeclined = declined.value(identity).toString() == revisionFingerprint(row.incoming);
        const bool factoryChange = bundled && row.change == cat::Change::Conflict && history.contains(row.existing)
            && !row.existing.contains(u"native") && !imported.contains(identity);
        choice->setData(Qt::UserRole + 1, factoryChange && !previouslyDeclined);
        table->setItem(index, 0, choice);
        table->setItem(index, 1, new QTableWidgetItem(bundled ? version : legacy ? QString() : QString::number(row.line)));
        table->setItem(index, 2, new QTableWidgetItem(bundled && row.change == cat::Change::Add ? tr("Missing")
            : bundled && row.change == cat::Change::Conflict ? tr("Changed") : changeLabel(row.change)));
        table->setItem(index, 3, new QTableWidgetItem(partLabel(row.incoming)));
        QString message = row.message;
        if (bundled && deliberatelyDeleted && row.change == cat::Change::Add)
            message = tr("Previously deleted. Select this row to restore it.");
        if (row.change == cat::Change::Conflict) {
            auto before = row.existing;
            auto after = row.incoming;
            before.remove(u"packVersion");
            after.remove(u"packVersion");
            if (before == after) message = tr("Only pack version differs; existing record may be kept.");
            message = withDiagnostic(DiagnosticCode::ImportConflict, message.isEmpty() ? tr("Existing values differ.") : message);
            if (bundled)
                message += u' ' + (previouslyDeclined ? tr("Previously declined. Review and select individually to apply.")
                    : factoryChange ? tr("Matches an earlier factory record. Eligible for safe selection.")
                                    : tr("Customized, imported or unrecognized existing record. Review before selecting."));
        }
        if (row.change == cat::Change::Locked)
            message = withDiagnostic(DiagnosticCode::ImportLocked, tr("The existing record is locked."));
        table->setItem(index, 4, new QTableWidgetItem(message));
    }
    for (const auto &problem : legacyProblems) {
        const int index = table->rowCount();
        table->insertRow(index);
        table->setItem(index, 2, new QTableWidgetItem(tr("Rejected")));
        table->setItem(index, 4, new QTableWidgetItem(problem));
    }
    const auto countSelection = [&] {
        int count = 0;
        for (int i = 0; i < int(preview.rows.size()); ++i)
            if (table->item(i, 0)->checkState() == Qt::Checked && (preview.rows[size_t(i)].change == cat::Change::Add || preview.rows[size_t(i)].change == cat::Change::Conflict)) ++count;
        selectedCount->setText(tr("%1 record(s) selected of %2 reviewed").arg(count).arg(preview.rows.size()));
        return count;
    };
    connect(table, &QTableWidget::itemChanged, &dialog, [countSelection] { countSelection(); });
    if (includeChanges) {
        connect(table, &QTableWidget::itemChanged, &dialog, [&](QTableWidgetItem *item) {
            if (item->column() != 0 || size_t(item->row()) >= preview.rows.size()) return;
            const auto &row = preview.rows[size_t(item->row())];
            if (row.change != cat::Change::Conflict) return;
            const auto identity = cat::identity(row.incoming);
            if (item->checkState() == Qt::Unchecked) declined[identity] = revisionFingerprint(row.incoming);
            else declined.remove(identity);
        });
    }
    if (bundled) {
        auto *actions = new QHBoxLayout;
        auto *selectAll = new QPushButton(tr("Select All Missing"), &dialog);
        auto *deselect = new QPushButton(tr("Deselect All"), &dialog);
        actions->addWidget(selectAll);
        if (includeChanges) {
            auto *safe = new QPushButton(tr("Select All Safe Updates"), &dialog);
            actions->addWidget(safe);
            connect(safe, &QPushButton::clicked, &dialog, [&] {
                for (int i = 0; i < int(preview.rows.size()); ++i) {
                    auto *choice = table->item(i, 0);
                    const auto &row = preview.rows[size_t(i)];
                    if (choice->data(Qt::UserRole).toBool()
                        || (choice->data(Qt::UserRole + 1).toBool()
                            && declined.value(cat::identity(row.incoming)).toString() != revisionFingerprint(row.incoming)))
                        choice->setCheckState(Qt::Checked);
                }
            });
        }
        actions->addWidget(deselect);
        actions->addStretch();
        layout->insertLayout(layout->count()-1, actions);
        connect(selectAll, &QPushButton::clicked, &dialog, [&] {
            for (int i=0; i<int(preview.rows.size()); ++i) {
                auto *choice = table->item(i,0);
                if (choice->data(Qt::UserRole).toBool())
                    choice->setCheckState(Qt::Checked);
            }
        });
        connect(deselect, &QPushButton::clicked, &dialog, [&] {
            for (int i=0; i<int(preview.rows.size()); ++i) table->item(i,0)->setCheckState(Qt::Unchecked);
        });
    }
    countSelection();
    const auto updateDiff = [&] {
        const int row = table->currentRow();
        diff->setRowCount(0);
        if (row < 0 || size_t(row) >= preview.rows.size())
            return;
        const auto &entry = preview.rows[size_t(row)];
        for (const auto &field : cat::fields()) {
            const auto key = QLatin1StringView(field.key);
            const auto previous = entry.existing.value(key);
            const auto incoming = entry.incoming.value(key);
            if ((!showAll->isChecked() && previous == incoming) || (previous.isUndefined() && incoming.isUndefined()))
                continue;
            const int next = diff->rowCount();
            diff->insertRow(next);
            diff->setItem(next, 0, new QTableWidgetItem(QString::fromLatin1(field.header)));
            for (const auto &[column, value] : {std::pair{1, previous}, std::pair{2, incoming}}) {
                const QString displayed = value.isUndefined() ? tr("—") : displayValue(value);
                auto *cell = new QTableWidgetItem(displayed);
                cell->setToolTip(displayed);
                diff->setItem(next, column, cell);
            }
        }
        diff->resizeRowsToContents();
    };
    connect(table, &QTableWidget::currentCellChanged, &dialog, updateDiff);
    connect(showAll, &QCheckBox::toggled, &dialog, updateDiff);
    if (!preview.rows.empty())
        table->setCurrentCell(0, 3);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, [&] {
        if (countSelection() == 0) {
            if (includeChanges && declined != current.libraryExtra.value(u"declinedFactoryRevisions").toObject()) {
                auto next = current;
                next.libraryExtra[u"declinedFactoryRevisions"] = declined;
                change(current, std::move(next), tr("Remember declined library revisions"));
                dialog.accept();
                return;
            }
            const int rejected = preview.rejected + int(legacyProblems.size())
                + int(std::count_if(preview.rows.begin(), preview.rows.end(), [](const auto &row) {
                    return row.change == cat::Change::Invalid;
                }));
            const int skipped = preview.skipped + int(preview.rows.size()) - (rejected - preview.rejected - int(legacyProblems.size()));
            QMessageBox::information(&dialog, tr("Nothing selected"),
                tr("0 records added, 0 changed, %1 skipped, %2 rejected. No changes applied. Select records to apply or close this review.")
                    .arg(skipped).arg(rejected));
            return;
        }
        auto decisions = preview;
        QList<int> replaceLines;
        for (int i = 0; i < int(decisions.rows.size()); ++i) {
            auto &row = decisions.rows[size_t(i)];
            const bool checked = table->item(i, 0)->checkState() == Qt::Checked;
            if (checked && row.change == cat::Change::Conflict)
                replaceLines.append(row.line);
            if (!checked && row.change == cat::Change::Add)
                row.change = cat::Change::Invalid;
        }
        auto next = cat::apply(current, decisions, replaceLines);
        // Count actual record differences rather than selected checkboxes. An
        // imported verification claim, for example, may normalize to an existing record.
        QHash<QString, QJsonObject> before, after;
        for (const auto &part : cat::records(current)) before.insert(cat::identity(part), part);
        for (const auto &part : cat::records(next)) after.insert(cat::identity(part), part);
        int added = 0, replaced = 0, skipped = preview.skipped, rejected = preview.rejected + int(legacyProblems.size());
        for (int i = 0; i < int(preview.rows.size()); ++i) {
            const auto &row = preview.rows[size_t(i)];
            const bool checked = table->item(i, 0)->checkState() == Qt::Checked;
            if (row.change == cat::Change::Invalid) { ++rejected; continue; }
            if (checked && (row.change == cat::Change::Add || row.change == cat::Change::Conflict)) {
                const QString id = cat::identity(row.incoming);
                if (after.contains(id) && !before.contains(id)) { ++added; continue; }
                if (after.contains(id) && before.value(id) != after.value(id)) { ++replaced; continue; }
            }
            ++skipped;
        }
        if (added == 0 && replaced == 0) {
            QMessageBox::information(&dialog, tr("No record changes applied"),
                tr("0 records added, 0 changed, %1 skipped, %2 rejected. The library was not changed.")
                    .arg(skipped).arg(rejected));
            return;
        }
        if (includeChanges && declined != current.libraryExtra.value(u"declinedFactoryRevisions").toObject())
            next.libraryExtra[u"declinedFactoryRevisions"] = declined;
        if (!bundled) {
            QStringList newImports;
            for (auto it = after.cbegin(); it != after.cend(); ++it) {
                if (it.value() != before.value(it.key()) && !imported.contains(it.key()))
                    newImports.append(it.key());
            }
            if (!newImports.isEmpty()) {
                newImports.sort();
                auto imports = imported;
                for (const auto &identity : newImports) imports.append(identity);
                next.libraryExtra[u"importedCatalogIdentities"] = imports;
            }
        }
        change(current, next, tr("Import catalog"));
        QMessageBox::information(&dialog, tr("Library update reviewed"),
            tr("%1 record(s) added, %2 changed, %3 skipped, %4 rejected in this pending library. Click OK in Parts Library to save; Cancel discards pending changes.").arg(added).arg(replaced).arg(skipped).arg(rejected));
        dialog.accept();
    });
    dialog.exec();
}

} // namespace tbh::app
