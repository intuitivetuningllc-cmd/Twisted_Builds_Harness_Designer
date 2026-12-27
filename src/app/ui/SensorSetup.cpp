// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/SensorSetup.h"
#include "ui/AmperageDialog.h"
#include "commands/CatalogPlacement.h"
#include "Document.h"
#include "calc/Amperage.h"
#include "io/Review151.h"
#include "model/ConnectorCatalog.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScopedValueRollback>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>

namespace tbh::app {
using namespace Qt::StringLiterals;
namespace {
QString roleOf(const QString &function, bool passive, bool &bias)
{
    const auto key = function.trimmed().toCaseFolded();
    if (key.contains(u"ground") || key.contains(u"return") || key.contains(u"gnd") || key == u"-" || key == u"negative" || key == u"h−" || key == u"h-"
        || (passive && (key.endsWith(u"−") || key.endsWith(u"-"))))
        return u"return"_s;
    if (key == u"h+" || key.contains(u"heater")) return u"heater"_s;
    if (key == u"positive" || key.contains(u"supply") || key.contains(u"power") ||
        key.contains(u"v+") || key.contains(u"vcc"))
        return u"supply"_s;
    if (passive && !bias) {
        bias = true;
        return u"supply"_s;
    }
    return u"signal"_s;
}

QString keyOf(const PinRef &ref) { return ref.connectorId + u'/' + ref.pinId; }

QString formatMa(std::optional<double> ma)
{
    return ma ? QString::number(*ma,'g',8) + u" mA"_s : QObject::tr("Unknown");
}

void setChoice(QComboBox *box, const QString &key)
{
    box->setCurrentIndex(std::max(0,box->findData(key)));
}
}

SensorSetup::SensorSetup(Document *document, QWidget *parent, const QString &partId,
                         const QString &railKey, const QString &instance, bool duplicate)
    : QDialog(parent), m_document(document)
{
    setObjectName(u"sensorSetup"_s);
    setWindowTitle(instance.isEmpty() || duplicate ? tr("Add Sensor") : tr("Edit Sensor"));
    resize(1040,730);
    auto *layout = new QVBoxLayout(this);
    m_step = new QLabel(this);
    layout->addWidget(m_step);
    m_pages = new QStackedWidget(this);
    layout->addWidget(m_pages,1);
    auto *model = document->model();
    const auto &h = model->harness();
    const auto &lib = model->library();
    m_plan.device.id = newId();
    m_plan.device.label = sensorDesignator(h,u"S"_s);
    auto *selection = new QWidget;
    auto *selectLayout = new QVBoxLayout(selection);
    m_browser = new SensorBrowser(lib,selection);
    m_link = new QComboBox(selection);
    m_link->addItem(tr("New physical instance"));
    for (const auto &sensor : h.sensors)
        m_link->addItem(sensor.label + u" · "_s + sensor.name,sensor.id);
    for (const auto &c : h.connectors)
        if (c.extra.contains(u"sensor151")) m_link->addItem(tr("Migrate connector sensor · %1").arg(c.label),c.id);
    m_link->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_link->setMinimumContentsLength(16);
    m_link->setAccessibleName(tr("Link existing instance"));
    m_manual = new QCheckBox(tr("Manual load without a schematic"),selection);
    selectLayout->addWidget(m_link);
    selectLayout->addWidget(m_manual);
    selectLayout->addWidget(m_browser,1);
    m_pages->addWidget(selection);
    auto *page = new QWidget;
    auto *columns = new QHBoxLayout(page);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    auto *panel = new QWidget;
    auto *form = new QFormLayout(panel);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    const auto fields = [&](const QString &label, const QString &id, QWidget *field) {
        field->setObjectName(id);
        field->setAccessibleName(label);
        form->addRow(label,field);
    };
    const auto spin = [&](const QString &label, const QString &id) {
        auto *box = new QDoubleSpinBox(panel);
        box->setRange(0,1000000);
        box->setDecimals(4);
        box->setKeyboardTracking(false);
        fields(label,id,box);
        return box;
    };
    m_name = new QLineEdit(panel);
    fields(tr("Device name"),u"deviceName"_s,m_name);
    m_source = new QComboBox(panel);
    m_source->addItem(tr("Unassigned"));
    for (const auto &rail : calc::traceRails(h,&lib)) {
        for (const auto &pin : rail.terminals) {
            const auto *c = model->find<Connector>(pin.connectorId);
            if (!c) continue;
            const auto terminal = std::find_if(c->pins.begin(),c->pins.end(),[&](const Pin &p){return p.id==pin.pinId;});
            if (terminal == c->pins.end()) continue;
            m_source->addItem(rail.name + u" · "_s + c->label + u'/' + terminal->label,keyOf(pin));
            m_source->setItemData(m_source->count()-1,rail.voltage.value_or(0),Qt::UserRole+1);
            if (rail.key == railKey && !m_source->currentIndex()) m_source->setCurrentIndex(m_source->count()-1);
        }
    }
    fields(tr("Supply rail and pin"),u"sensorSupply"_s,m_source);
    m_biasSource = new QComboBox(panel);
    m_heaterSource = new QComboBox(panel);
    for (int i=0;i<m_source->count();++i) {
        for (auto *box : {m_biasSource,m_heaterSource}) {
            box->addItem(m_source->itemText(i),m_source->itemData(i));
            box->setItemData(i,m_source->itemData(i,Qt::UserRole+1),Qt::UserRole+1);
        }
    }
    // Long controller and pin labels must not force the whole scroll panel wider.
    for (auto *box : {m_source,m_biasSource,m_heaterSource}) {
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(16);
        box->setToolTip(box->currentText());
        connect(box,&QComboBox::currentTextChanged,box,&QWidget::setToolTip);
    }
    fields(tr("External pull-up supply"),u"biasSource"_s,m_biasSource);
    fields(tr("Heater supply"),u"heaterSource"_s,m_heaterSource);
    m_style = new QComboBox(panel);
    m_style->addItem(tr("Mating plug"),u"mate"_s);
    m_style->addItem(tr("Flying leads"),u"leads"_s);
    m_style->addItem(tr("Direct termination"),u"direct"_s);
    fields(tr("Connection"),u"connectionStyle"_s,m_style);
    m_plug = new QComboBox(panel);
    m_plug->addItem(tr("Choose a plug"));
    for (const auto &c : h.connectors)
        if (!c.deviceMember)
            m_plug->addItem(c.label + u" · "_s + c.partNumber,c.id);
    for (const auto &part : lib.catalogParts) {
        if (part.value(u"category") != u"connectors"_s || part.value(u"type") != u"connector"_s) continue;
        const auto number = part.value(u"partNumber").toString();
        if (documentedConnector(lib,part.value(u"manufacturer").toString(),number) != &part) continue;
        m_plug->addItem(tr("New · %1 %2").arg(part.value(u"manufacturer").toString(),number),part);
    }
    for (const auto &native : lib.connectorParts) {
        if (native.extra.contains(u"catalogRef") || native.cavityLabels.empty()) continue;
        m_plug->addItem(tr("Owner · %1").arg(native.partNumber),native.partNumber);
        m_plug->setItemData(m_plug->count()-1,true,Qt::UserRole+1);
    }
    m_plug->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_plug->setMinimumContentsLength(16);
    fields(tr("Harness plug"),u"sensorPlug"_s,m_plug);
    m_evidence = new QLabel;
    m_evidence->setWordWrap(true);
    form->addRow(m_evidence);
    m_map = new QCheckBox(tr("Confirm terminal map, mating face and keying"),panel);
    form->addRow(m_map);
    m_reference = new QLineEdit(panel);
    fields(tr("Source and limits"),u"manualSource"_s,m_reference);
    m_running = spin(tr("Running (mA)"),u"runningMa"_s);
    m_voltage = spin(tr("Nominal (V)"),u"nominalVoltage"_s);
    m_maximum = spin(tr("Maximum (V)"),u"maximumVoltage"_s);
    m_resistor = spin(tr("Series (Ω)"),u"seriesOhm"_s);
    m_minimum = spin(tr("Minimum (Ω)"),u"minimumOhm"_s);
    m_units = new QComboBox;
    m_units->addItems({tr("°C"),tr("°F")});
    fields(tr("Temperature"),u"temperatureUnits"_s,m_units);
    m_samples = new QLineEdit;
    m_samples->setPlaceholderText(tr("20 / 1, 40 / 2"));
    fields(tr("Samples / seconds"),u"temperatureSamples"_s,m_samples);
    m_equal = new QCheckBox(tr("Equal weight at every tabulated point"));
    m_isolated = new QCheckBox(tr("Isolated pull-up and known return"));
    m_cherry = new QCheckBox(tr("Exact Cherry GS100502 hardware"));
    m_external = new QCheckBox(tr("External Hall pull-up"));
    m_separate = new QCheckBox(tr("Separate bias supply"));
    for (auto *check : {m_equal,m_isolated,m_cherry,m_external,m_separate}) form->addRow(check);
    m_bias = spin(tr("Separate bias (V)"),u"biasVoltage"_s);
    m_biasMax = spin(tr("Bias maximum (V)"),u"biasMaximum"_s);
    m_heater = spin(tr("Heater maximum (mA)"),u"heaterMa"_s);
    m_average = spin(tr("Average (mA)"),u"averageMa"_s);
    m_startup = spin(tr("Startup (mA)"),u"startupMa"_s);
    m_duration = spin(tr("Startup (s)"),u"durationS"_s);
    auto *trackButton = new QPushButton(tr("TPS tracks and supply estimate"),panel);
    trackButton->setObjectName(u"trackEstimate"_s);
    form->addRow(trackButton);
    connect(trackButton,&QPushButton::clicked,this,[this] {
        QDialog estimate(this);
        estimate.setWindowTitle(tr("TPS · Standalone estimate"));
        auto *layout = new QVBoxLayout(&estimate);
        auto *worksheet = AmperageDialog::tpsWorksheet(m_document,&estimate);
        layout->addWidget(worksheet);
        auto *close = new QPushButton(tr("Return to circuit"),&estimate);
        layout->addWidget(close);
        connect(close,&QPushButton::clicked,&estimate,&QDialog::accept);
        estimate.exec();
    });
    m_confirm = new QCheckBox(tr("Confirm actual wiring and limits"));
    m_confirm->setObjectName(u"confirmCircuit"_s);
    form->addRow(m_confirm);
    scroll->setWidget(panel);
    connect(qApp,&QApplication::focusChanged,scroll,[scroll,panel](QWidget *,QWidget *focused) {
        if (focused && panel->isAncestorOf(focused)) scroll->ensureWidgetVisible(focused,8,8);
    });
    columns->addWidget(scroll,2);
    auto *right = new QVBoxLayout;
    m_paths = new QTableWidget(0,3);
    m_paths->setObjectName(u"sensorPaths"_s);
    m_paths->setHorizontalHeaderLabels({tr("Terminal / role"),tr("Cavity"),tr("Destination")});
    m_paths->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_paths->verticalHeader()->hide();
    m_paths->setTabKeyNavigation(false);
    m_paths->setFocusPolicy(Qt::NoFocus);
    right->addWidget(m_paths,1);
    m_result = new QLabel;
    m_result->setTextFormat(Qt::PlainText);
    m_result->setWordWrap(true);
    m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_result->setObjectName(u"sensorEstimate"_s);
    right->addWidget(m_result);
    columns->addLayout(right,3);
    m_pages->addWidget(page);
    m_review = new QTextBrowser;
    m_review->setAccessibleName(tr("Review and add"));
    m_pages->addWidget(m_review);
    auto *buttons = new QHBoxLayout;
    m_back = new QPushButton(tr("Back"));
    m_save = new QPushButton(tr("Save comparison"));
    m_next = new QPushButton(tr("Next"));
    auto *cancel = new QPushButton(tr("Cancel"));
    for (auto *button : {m_back,m_save,m_next,cancel}) buttons->addWidget(button);
    layout->addLayout(buttons);
    connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
    connect(m_back,&QPushButton::clicked,this,[this]{changePage(m_pages->currentIndex()-1);});
    connect(m_next,&QPushButton::clicked,this,[this]{
        if (m_pages->currentIndex()<2) changePage(m_pages->currentIndex()+1);
        else accept();
    });
    connect(m_save,&QPushButton::clicked,this,[this]{
        auto saved = m_document->property("sensorComparisons").toStringList();
        saved << m_result->text();
        m_document->setProperty("sensorComparisons",saved);
        m_save->setText(tr("Saved (%1)").arg(saved.size()));
    });
    connect(m_browser,&SensorBrowser::selected,this,[this]{selectPart();});
    connect(m_manual,&QCheckBox::toggled,this,[this]{selectPart();});
    connect(m_link,&QComboBox::currentIndexChanged,this,[this]{
        if (const auto *existing=m_document->model()->find<SensorDevice>(m_link->currentData().toString()))
            restore(*existing,false);
        else if (const auto *connector=m_document->model()->find<Connector>(m_link->currentData().toString())) {
            const auto saved=connector->extra.value(u"sensor151").toObject();
            SensorDevice device;
            device.id=newId();
            device.label=sensorDesignator(m_document->model()->harness(),u"S"_s);
            device.connectorId=connector->id;
            device.record=calc::sensorProfile(*connector);
            device.name=device.record.value(u"kind").toString();
            device.circuit[u"legacyConnector"]=connector->id;
            device.circuit[u"bias"]=saved.value(u"bias");
            device.circuit[u"style"]=u"mate"_s;
            QJsonArray paths;
            for (const auto &entry : device.record.value(u"SensorTerminals").toArray()) {
                const auto terminal=entry.toObject().value(u"terminal_or_wire").toString();
                const auto cavity=saved.value(u"mapping").toObject().value(terminal).toString();
                QJsonObject path{{u"terminal"_s,terminal},{u"cavity"_s,cavity}};
                for (const auto &wire:m_document->model()->harness().wires) {
                    for (const auto *end : {&wire.endA,&wire.endB}) {
                        const auto *pin=std::get_if<PinRef>(end);
                        if (!pin || pin->connectorId!=connector->id) continue;
                        const auto *other=std::get_if<PinRef>(end==&wire.endA ? &wire.endB : &wire.endA);
                        if (!other) continue;
                        for (const auto &p:connector->pins)
                            if (p.id==pin->pinId && p.label==cavity) {
                                path[u"wire"]=wire.id;
                                path[u"controller"]=other->connectorId;
                                path[u"pin"]=other->pinId;
                            }
                    }
                }
                paths.append(path);
            }
            device.circuit[u"paths"]=paths;
            restore(device,false);
            m_confirm->setChecked(false);
            m_map->setChecked(false);
        } else {
            m_plan = {};
            m_plan.device.id = newId();
            m_plan.device.label = sensorDesignator(m_document->model()->harness(),u"S"_s);
            selectPart();
        }
    });
    connect(m_source,&QComboBox::currentIndexChanged,this,[this]{
        if (m_loading) return;
        const auto volts = m_source->currentData(Qt::UserRole+1).toDouble();
        m_voltage->setValue(volts);
        m_maximum->setValue(volts);
        m_confirm->setChecked(false);
        for (int i=0;i<m_paths->rowCount();++i)
            if (m_paths->item(i,0)->data(Qt::UserRole).toString() == u"supply")
                setChoice(static_cast<QComboBox *>(m_paths->cellWidget(i,2)),m_source->currentData().toString());
        updatePreview();
    });
    const auto changed = [this] {
        if (m_loading) return;
        m_confirm->setChecked(false);
        updatePreview();
    };
    connect(m_heaterSource,&QComboBox::currentIndexChanged,this,[this]{
        if (m_loading) return;
        for (int row=0;row<m_paths->rowCount();++row)
            if (m_paths->item(row,0)->data(Qt::UserRole) == u"heater"_s)
                setChoice(static_cast<QComboBox *>(m_paths->cellWidget(row,2)),m_heaterSource->currentData().toString());
    });
    for (auto *box : {m_voltage,m_maximum,m_resistor,m_minimum,m_bias,m_biasMax,m_running,m_average,m_startup,m_duration,m_heater})
        connect(box,&QDoubleSpinBox::valueChanged,this,changed);
    for (auto *check : {m_equal,m_isolated,m_cherry,m_external,m_separate})
        connect(check,&QCheckBox::toggled,this,changed);
    connect(m_units,&QComboBox::currentIndexChanged,this,changed);
    connect(m_biasSource,&QComboBox::currentIndexChanged,this,[this,changed]{
        if (m_loading) return;
        const auto voltage = m_biasSource->currentData(Qt::UserRole+1).toDouble();
        m_bias->setValue(voltage);
        m_biasMax->setValue(0);
        changed();
    });
    connect(m_heaterSource,&QComboBox::currentIndexChanged,this,changed);
    connect(m_samples,&QLineEdit::textChanged,this,changed);
    connect(m_reference,&QLineEdit::textChanged,this,changed);
    connect(m_name,&QLineEdit::textChanged,this,[this]{updatePreview();});
    connect(m_confirm,&QCheckBox::toggled,this,[this]{updatePreview();});
    connect(m_map,&QCheckBox::toggled,this,changed);
    connect(m_style,&QComboBox::currentIndexChanged,this,[this]{choosePlug();});
    connect(m_plug,&QComboBox::currentIndexChanged,this,[this]{choosePlug();});
    connect(model,&HarnessModel::libraryChanged,this,[this]{
        m_browser->setLibrary(m_document->model()->library());
        m_confirm->setChecked(false);
        m_map->setChecked(false);
    });
    if (!partId.isEmpty()) m_browser->showSensor(partId);
    if (const auto *existing = model->find<SensorDevice>(instance)) restore(*existing,duplicate);
    else selectPart();
    if (m_source->currentIndex() && instance.isEmpty()) {
        m_voltage->setValue(m_source->currentData(Qt::UserRole+1).toDouble());
        m_maximum->setValue(m_voltage->value());
    }
    changePage(0);
}

void SensorSetup::selectPart()
{
    if (m_loading) return;
    QScopedValueRollback loading(m_loading,true);
    const auto record = m_browser->record();
    m_confirm->setChecked(false);
    m_map->setChecked(false);
    m_cherry->setChecked(false);
    m_external->setChecked(false);
    m_separate->setChecked(false);
    if (!m_plan.device.record.isEmpty() && m_plan.device.record != record) {
        if (m_plan.device.record.value(u"id") != record.value(u"id"))
            m_plan.device.circuit.remove(u"paths");
        m_plan.device.circuit.remove(u"legacyConnector");
    }
    const auto previous = m_plan.device.record;
    m_plan.device.record = record;
    m_name->setText(record.value(u"kind").toString());
    m_paths->setRowCount(0);
    const bool passive = record.value(u"budgetMode").toString() == u"divider" ||
                         record.value(u"supply").toString() == u"Passive divider";
    const auto part = record.value(u"part").toString();
    const bool hall = part == u"HT-010610" || part == u"1GT101DC";
    const bool manual = m_manual->isChecked();
    if (!manual && record.value(u"termination").toString().contains(u"lead",Qt::CaseInsensitive)) {
        m_style->setCurrentIndex(1);
    }
    auto *form = qobject_cast<QFormLayout *>(m_name->parentWidget()->layout());
    for (auto *field : {m_resistor,m_minimum}) form->setRowVisible(field,!manual && (passive || hall));
    for (QWidget *field : std::initializer_list<QWidget *>{m_samples,m_units,m_equal})
        form->setRowVisible(field,!manual && passive);
    for (QWidget *field : std::initializer_list<QWidget *>{m_bias,m_biasMax,m_separate,m_external})
        form->setRowVisible(field,!manual && hall);
    form->setRowVisible(m_cherry,!manual && part == u"HT-010610");
    form->setRowVisible(m_heater,!manual && record.contains(u"heater_W"));
    form->setRowVisible(m_heaterSource,!manual && record.contains(u"heater_W"));
    form->setRowVisible(m_biasSource,!manual && hall);
    m_biasSource->setCurrentIndex(0);
    m_heaterSource->setCurrentIndex(0);
    m_bias->setValue(0);
    m_biasMax->setValue(0);
    const bool previousPassive = previous.value(u"budgetMode").toString() == u"divider" ||
                                 previous.value(u"supply").toString() == u"Passive divider";
    if (manual || passive != previousPassive || (!passive && !hall)) {
        m_resistor->setValue(0);
        m_minimum->setValue(0);
        m_isolated->setChecked(false);
    }
    form->setRowVisible(m_isolated,!manual && (hall || passive));
    form->setRowVisible(m_running,manual);
    form->setRowVisible(m_reference,manual);
    form->setRowVisible(m_style,!manual);
    form->setRowVisible(m_map,!manual);
    m_paths->setVisible(!manual);
    m_reference->clear();
    m_average->setValue(0);
    m_startup->setValue(0);
    m_duration->setValue(0);
    m_heater->setValue(0);
    if (manual || !passive || !previousPassive) {
        m_samples->clear();
        m_equal->setChecked(false);
    }
    if (manual) m_name->setText(tr("Manual load"));
    bool bias = false;
    const auto &h = m_document->model()->harness();
    for (const auto &terminal : record.value(u"SensorTerminals").toArray()) {
        const auto entry = terminal.toObject();
        const auto name = entry.value(u"terminal_or_wire").toString();
        const auto function = entry.value(u"function").toString();
        const auto role = roleOf(function,passive,bias);
        const auto row = m_paths->rowCount();
        m_paths->insertRow(row);
        auto *item = new QTableWidgetItem(name + u" · "_s + function);
        item->setData(Qt::UserRole,role);
        item->setData(Qt::UserRole+1,name);
        item->setFlags(Qt::ItemIsEnabled);
        m_paths->setItem(row,0,item);
        auto *cavity = new QComboBox;
        auto *destination = new QComboBox;
        destination->addItem(tr("Unassigned"));
        for (const auto &c : h.connectors) {
            for (const auto &pin : c.pins) {
                if (!pin.isCavityPlug)
                    destination->addItem(c.label + u'/' + pin.label + u' ' + pin.baseFunction,keyOf({c.id,pin.id}));
            }
        }
        for (const auto &splice : h.splices)
            destination->addItem(tr("Splice · %1").arg(splice.label),u"splice:"_s+splice.id);
        if (role == u"supply") setChoice(destination,m_source->currentData().toString());
        destination->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        destination->setMinimumContentsLength(10);
        destination->setToolTip(destination->currentText());
        connect(destination,&QComboBox::currentTextChanged,destination,&QWidget::setToolTip);
        destination->setAccessibleName(tr("%1 destination").arg(name));
        cavity->setAccessibleName(tr("%1 cavity").arg(name));
        m_paths->setCellWidget(row,1,cavity);
        m_paths->setCellWidget(row,2,destination);
        m_paths->setRowHeight(row,36);
        for (auto *choice : {cavity,destination}) connect(choice,&QComboBox::currentIndexChanged,this,[this]{
            if (m_loading) return;
            m_map->setChecked(false);
            m_confirm->setChecked(false);
            updatePreview();
        });
    }
    m_plug->setCurrentIndex(0);
    m_style->setCurrentIndex(record.value(u"termination").toString().contains(u"lead",Qt::CaseInsensitive) ? 1 : 0);
    m_loading = false;
    choosePlug();
}

void SensorSetup::choosePlug()
{
    if (m_loading) return;
    m_loading = true;
    m_plan.plug.reset();
    m_plan.device.connectorId.clear();
    m_map->setChecked(false);
    m_confirm->setChecked(false);
    const bool usePlug = !m_manual->isChecked() && m_style->currentIndex()!=2;
    auto *form = qobject_cast<QFormLayout *>(m_name->parentWidget()->layout());
    form->setRowVisible(m_plug,usePlug);
    const auto &h = m_document->model()->harness();
    const auto &lib = m_document->model()->library();
    const auto choice = m_plug->currentData();
    const Connector *plug = nullptr;
    QString description;
    if (usePlug && choice.isValid()) {
        if (m_plug->currentData(Qt::UserRole+1).toBool()) {
            const auto *native = lib.connectorPart(choice.toString());
            if (native) {
                Connector c;
                c.id = newId();
                c.label = sensorDesignator(h,u"J"_s);
                c.partNumber = native->partNumber;
                c.manufacturer = native->manufacturer;
                for (const auto &name : native->cavityLabels) {
                    Pin pin;
                    pin.id = newId();
                    pin.label = name;
                    c.pins.push_back(pin);
                }
                m_plan.plug = c;
                description = tr("Owner-defined housing. Confirm the exact face and key against the source.");
            }
        } else if (choice.canConvert<QJsonObject>()) {
            CatalogPlacementRequest request;
            request.part = choice.toJsonObject();
            auto plan = prepareCatalogPlacement(h,lib,request,h.schematic.sheets.front().id,{},&description);
            if (plan && !plan->members.empty()) {
                m_plan.plug = plan->members.front().connector;
                m_plan.plug->label = sensorDesignator(h,u"J"_s);
            }
        } else {
            plug = m_document->model()->find<Connector>(choice.toString());
            if (plug) m_plan.device.connectorId = plug->id;
        }
        if (m_plan.plug) plug = &*m_plan.plug;
        if (plug) {
            description += tr("%1 %2 · %3 cavities").arg(plug->manufacturer,plug->partNumber).arg(plug->pins.size());
            if (const auto *record = documentedConnector(lib,*plug))
                description += tr(" · Key %1 · %2").arg(record->value(u"keyCode").toString(),
                                                         record->value(u"description").toString());
        }
    }
    m_evidence->setText(description);
    m_paths->setColumnHidden(1,!plug);
    for (int i=0;i<m_paths->rowCount();++i) {
        auto *box=static_cast<QComboBox *>(m_paths->cellWidget(i,1));
        box->clear();
        box->addItem(tr("Unmapped"));
        if (plug) {
            for (const auto &pin : plug->pins) if (!pin.isCavityPlug) box->addItem(pin.label,pin.label);
            setChoice(box,m_paths->item(i,0)->data(Qt::UserRole+1).toString());
        }
    }
    m_loading = false;
    updatePreview();
}

void SensorSetup::restore(const SensorDevice &device, bool duplicate)
{
    m_plan.device = device;
    const auto circuit = device.circuit;
    m_manual->setChecked(circuit.value(u"manual").toBool());
    m_browser->showSensor(device.record.value(u"id").toString());
    selectPart();
    m_loading = true;
    m_name->setText(device.name);
    setChoice(m_source,circuit.value(u"source").toString());
    setChoice(m_biasSource,circuit.value(u"biasSource").toString());
    setChoice(m_heaterSource,circuit.value(u"heaterSource").toString());
    setChoice(m_style,circuit.value(u"style").toString());
    setChoice(m_plug,device.connectorId);
    m_loading = false;
    choosePlug();
    m_loading = true;
    const auto bias = circuit.value(u"bias").toObject();
    m_voltage->setValue(bias.value(u"voltage").toDouble());
    m_maximum->setValue(bias.value(u"maximumVoltage").toDouble());
    m_resistor->setValue(bias.value(u"pullup").toDouble());
    m_minimum->setValue(bias.value(u"minimumPullup").toDouble());
    m_bias->setValue(bias.value(u"externalVoltage").toDouble());
    m_biasMax->setValue(bias.value(u"externalMaximumVoltage").toDouble());
    m_external->setChecked(bias.value(u"externalPullup").toBool());
    m_separate->setChecked(bias.value(u"separateBias").toBool());
    m_isolated->setChecked(bias.value(u"isolated").toBool());
    m_cherry->setChecked(bias.value(u"cherry").toBool());
    m_samples->setText(circuit.value(u"sampleText").toString());
    m_units->setCurrentIndex(circuit.value(u"units").toInt());
    m_equal->setChecked(circuit.value(u"equalWeight").toBool());
    m_average->setValue(circuit.value(u"averageMa").toDouble());
    m_startup->setValue(circuit.value(u"startupMa").toDouble());
    m_duration->setValue(circuit.value(u"durationS").toDouble());
    m_heater->setValue(circuit.value(u"heaterMa").toDouble());
    m_reference->setText(device.record.value(u"source").toString());
    m_running->setValue(device.record.value(u"budget_upper_mA").toDouble());
    const auto paths = circuit.value(u"paths").toArray();
    for (int row=0;row<m_paths->rowCount();++row) {
        const auto *item = m_paths->item(row,0);
        const auto found = std::find_if(paths.begin(),paths.end(),[&](const auto &v) {
            const auto path = v.toObject();
            return path.value(u"terminal").toString()==item->data(Qt::UserRole+1).toString()
                && (!path.contains(u"role") || path.value(u"role").toString()==item->data(Qt::UserRole).toString());
        });
        if (found==paths.end()) continue;
        const auto entry = (*found).toObject();
        setChoice(static_cast<QComboBox *>(m_paths->cellWidget(row,1)),entry.value(u"cavity").toString());
        if (!duplicate) setChoice(static_cast<QComboBox *>(m_paths->cellWidget(row,2)),
            entry.contains(u"splice") ? u"splice:"_s+entry.value(u"splice").toString() :
            entry.value(u"controller").toString()+u'/'+entry.value(u"pin").toString());
    }
    if (duplicate) {
        m_plan.device.id = newId();
        m_plan.device.label = sensorDesignator(m_document->model()->harness(),u"S"_s);
        m_plan.device.connectorId.clear();
        m_plan.device.circuit.remove(u"paths");
        m_plug->setCurrentIndex(0);
        m_source->setCurrentIndex(0);
        m_biasSource->setCurrentIndex(0);
        m_heaterSource->setCurrentIndex(0);
        m_plan.plug.reset();
        m_paths->setColumnHidden(1,true);
        m_evidence->clear();
    }
    const bool same = !duplicate && m_browser->record()==device.record;
    m_map->setChecked(same && circuit.value(u"mapped").toBool());
    m_confirm->setChecked(same && bias.value(u"confirmed").toBool());
    m_loading = false;
    updatePreview();
}

SensorPlan SensorSetup::plan() const
{
    auto result = m_plan;
    auto &device = result.device;
    device.name = m_name->text().trimmed();
    auto &circuit = device.circuit;
    const bool manual = m_manual->isChecked();
    const auto source = m_source->currentData().toString();
    circuit[u"source"] = source;
    circuit[u"biasSource"] = m_separate->isChecked() ? m_biasSource->currentData().toString() : QString();
    circuit[u"heaterSource"] = device.record.contains(u"heater_W") ? m_heaterSource->currentData().toString() : QString();
    circuit[u"manual"] = manual;
    circuit[u"style"] = m_style->currentData().toString();
    circuit[u"mapped"] = !manual && m_map->isChecked();
    circuit[u"bias"] = QJsonObject{{u"voltage"_s,m_voltage->value()},{u"maximumVoltage"_s,m_maximum->value()},
        {u"pullup"_s,m_resistor->value()},{u"minimumPullup"_s,m_minimum->value()},
        {u"confirmed"_s,m_confirm->isChecked()},{u"isolated"_s,m_isolated->isChecked()},
        {u"cherry"_s,m_cherry->isChecked()},{u"externalPullup"_s,m_external->isChecked()},
        {u"separateBias"_s,m_separate->isChecked()},{u"externalVoltage"_s,m_bias->value()},
        {u"externalMaximumVoltage"_s,m_biasMax->value()}};
    circuit[u"equalWeight"] = m_equal->isChecked();
    circuit[u"units"] = m_units->currentIndex();
    circuit[u"sampleText"] = m_samples->text();
    QJsonArray samples;
    for (const auto &entry : m_samples->text().split(u',',Qt::SkipEmptyParts)) {
        const auto pair = entry.split(u'/');
        bool valid = false, weight = false;
        double temperature = pair.first().toDouble(&valid);
        const auto seconds = pair.last().toDouble(&weight);
        if (m_units->currentIndex()==1) temperature = (temperature-32)*5/9;
        samples.append(QJsonObject{{u"c"_s,temperature},{u"seconds"_s,valid && weight && pair.size()==2 ? seconds : 0}});
    }
    circuit[u"samples"] = samples;
    circuit[u"averageMa"] = m_average->value();
    circuit[u"startupMa"] = m_startup->value();
    circuit[u"durationS"] = m_duration->value();
    circuit[u"heaterMa"] = m_heater->value();
    if (manual) {
        device.record = {{u"id"_s,device.id},{u"part"_s,device.name},{u"origin"_s,u"user"_s},
            {u"budgetMode"_s,u"owner"_s},{u"source"_s,m_reference->text()},
            {u"supplyMin"_s,m_voltage->value()},{u"supplyMax"_s,m_maximum->value()},
            {u"budget_upper_mA"_s,m_running->value()}};
        device.connectorId.clear();
        result.plug.reset();
        circuit.remove(u"paths");
        return result;
    }
    const auto previous = circuit.value(u"paths").toArray();
    const auto legacy = circuit.value(u"legacyConnector").toString();
    const bool migrating = !legacy.isEmpty() && legacy == device.connectorId;
    QJsonArray paths;
    for (int row=0;row<m_paths->rowCount();++row) {
        auto *item = m_paths->item(row,0);
        const auto terminal = item->data(Qt::UserRole+1).toString();
        const auto role = item->data(Qt::UserRole).toString();
        auto destination = static_cast<QComboBox *>(m_paths->cellWidget(row,2))->currentData().toString();
        const auto cavity = static_cast<QComboBox *>(m_paths->cellWidget(row,1))->currentData().toString();
        auto path = QJsonObject{{u"terminal"_s,terminal},{u"role"_s,role},{u"cavity"_s,cavity}};
        const auto slash = destination.indexOf(u'/');
        if (destination.startsWith(u"splice:")) path[u"splice"] = destination.mid(7);
        else if (slash>=0) {
            path[u"controller"] = destination.left(slash);
            path[u"pin"] = destination.mid(slash+1);
        }
        for (const auto &entry : previous) {
            const auto saved = entry.toObject();
            // A connector association predates explicit roles. Its paths are recovered
            // from the plug cavities and existing wires when the owner selects it.
            const bool matchingRole = saved.value(u"role").toString() == role ||
                (migrating && !saved.contains(u"role"));
            if (saved.value(u"terminal").toString() == terminal && matchingRole) {
                path[u"wire"] = saved.value(u"wire");
                break;
            }
        }
        if (m_style->currentIndex()==1) {
            const auto length = device.record.value(u"wire_mm").toVariant().toDouble();
            path[u"lengthMm"] = length;
            path[u"lead"] = tr("%1 mm").arg(length);
            const auto color = terminal.split(u'/');
            path[u"color"] = color.first().toLower();
            if (color.size()>1) path[u"stripe"] = color.last().toLower();
        }
        paths.append(path);
    }
    circuit[u"paths"] = paths;
    return result;
}

void SensorSetup::updatePreview()
{
    if (m_loading) return;
    const auto draft = plan();
    const auto &device = draft.device;
    auto *model = m_document->model();
    const auto estimate = calc::deviceCurrent(device,&model->library());
    m_biasSource->setEnabled(m_external->isChecked() && m_separate->isChecked());
    m_bias->setEnabled(m_external->isChecked() && m_separate->isChecked());
    m_biasMax->setEnabled(m_external->isChecked() && m_separate->isChecked());
    const auto part = device.record.value(u"part").toString();
    auto details = device.label + u" · "_s + part + u'\n'
        + tr("Running ceiling %1\nHighest sample %2\nAverage %3\nStartup %4\nTolerance bound %5")
            .arg(formatMa(estimate.operatingMa),formatMa(estimate.highestSampleMa),formatMa(estimate.averageMa),
                 formatMa(estimate.startupMa),formatMa(estimate.toleranceMa));
    if (estimate.pullupMa) details += tr("\nPull-up %1").arg(formatMa(estimate.pullupMa));
    if (m_separate->isChecked() && !m_biasSource->currentIndex())
        details += tr("\nSeparate pull-up supply unassigned.");
    if (device.record.contains(u"heater_W"))
        details += tr("\nHeater · %1 · %2").arg(m_heaterSource->currentText(),
            m_heater->value()>0 ? formatMa(m_heater->value()) : tr("Unknown"));
    if (!estimate.notes.isEmpty()) details += u'\n' + estimate.notes.join(u'\n');
    if (estimate.blocked && !device.record.value(u"points").toArray().isEmpty()) {
        QStringList temperatures;
        for (const auto &p : device.record.value(u"points").toArray())
            temperatures << QString::number(p.toObject().value(u"c").toDouble());
        details += tr("\nAvailable °C values · %1").arg(temperatures.join(u", "_s));
    }
    if (device.record.value(u"status").toString()==u"hold") details += tr("\nReview required.");
    if (const auto *current=model->find<SensorDevice>(device.id);current && current->record!=device.record)
        details += tr("\nSource revised. Confirm the new evidence before committing.");
    m_result->setText(details);
    if (m_pages->currentIndex()!=2) return;
    const auto before = calc::traceRails(model->harness(),&model->library());
    HarnessModel clone;
    clone.setUserLibrary(model->userLibrary());
    clone.reset(model->harness());
    QString error;
    auto cmd = sensorCommand(&clone,draft,error);
    if (cmd) cmd->redo();
    QString review = details + u'\n' + m_evidence->text() + u'\n';
    for (const auto &path : device.circuit.value(u"paths").toArray()) {
        const auto p = path.toObject();
        const auto destination = p.contains(u"splice") ? tr("Splice %1").arg(p.value(u"splice").toString()) :
            p.value(u"controller").toString()+u'/' + p.value(u"pin").toString();
        review += tr("\n%1 · %2 · cavity %3 → %4").arg(p.value(u"terminal").toString(),
            p.value(u"role").toString(),p.value(u"cavity").toString(),destination);
    }
    if (cmd) {
        review += tr("\n\nProject rails · before → after");
        for (const auto &rail : calc::traceRails(clone.harness(),&clone.library())) {
            const auto old = std::find_if(before.begin(),before.end(),[&](const auto &r){return r.key==rail.key;});
            const auto prior = old==before.end() ? 0 : old->sustainedMa;
            const auto unknown = old==before.end() ? 0 : old->unknownSustained;
            review += tr("\n%1 · %2 → %3 mA · %4 → %5 unknown\n%6").arg(rail.name).arg(prior)
                .arg(rail.sustainedMa).arg(unknown).arg(rail.unknownSustained).arg(calc::railSummary(rail));
        }
        review += tr("\n\nPurchasing · %1").arg(m_manual->isChecked() ? tr("No parts") :
            model->find<SensorDevice>(device.id) ? tr("Update existing sensor") :
            draft.plug ? tr("One sensor and one plug") : tr("One sensor"));
        if (!device.circuit.value(u"mapped").toBool() && !m_manual->isChecked())
            review += tr("\nMapping pending. Review before installation.");
    } else review += u'\n'+error;
    m_review->setPlainText(review);
    const auto *original=model->find<SensorDevice>(device.id);
    const bool changed=original && original->record!=device.record;
    m_next->setEnabled(cmd && (!m_manual->isChecked() || estimate.operatingMa) && (!changed || m_confirm->isChecked()));
}

void SensorSetup::changePage(int page)
{
    m_pages->setCurrentIndex(page);
    const QStringList steps{tr("1  Sensor"),tr("2  Circuit"),tr("3  Review and add")};
    m_step->setText(steps.at(page));
    m_back->setEnabled(page>0);
    m_next->setEnabled(true);
    m_save->setVisible(page>0);
    m_next->setText(page<2 ? tr("Next") : m_manual->isChecked() ? tr("Add load") :
                    m_document->model()->find<SensorDevice>(m_plan.device.id) ? tr("Apply changes") : tr("Place sensor"));
    if (page==0) m_browser->findChild<QLineEdit *>()->setFocus();
    if (page==1) m_name->setFocus();
    updatePreview();
}
}
