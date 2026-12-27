// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/AmperageDialog.h"
#include "Document.h"
#include "calc/Amperage.h"
#include "commands/EntityCommands.h"
#include "io/Review151.h"
#include "model/ConnectorCatalog.h"
#include "model/Library.h"
#include "ui/Format.h"
#include "ui/SensorSetup.h"
#include "schematic/SchematicView.h"
#include <QToolButton>
#include <QApplication>
#include <QButtonGroup>

#include <QCoreApplication>
#include <QCheckBox>
#include <memory>
#include <algorithm>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>
#include <QHeaderView>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextBlock>
#include <QKeyEvent>
#include <QUndoStack>
#include <QVBoxLayout>

namespace tbh::app {
namespace {
using namespace Qt::StringLiterals;
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::AmperageDialog) };

// QTextBrowser can restart at the first anchor when the final link ends at
// the end of the document. Leave the browser at the boundary, while Qt still
// handles highlighting, scrolling, activation and navigation between links.
class ReviewLinks final : public QTextBrowser
{
public:
    using QTextBrowser::QTextBrowser;

protected:
    bool event(QEvent *event) override
    {
        if (event->type()!=QEvent::KeyPress) return QTextBrowser::event(event);
        const auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key()!=Qt::Key_Tab && key->key()!=Qt::Key_Backtab)
            || (key->modifiers() & (Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier)))
            return QTextBrowser::event(event);
        const bool next = key->key()==Qt::Key_Tab && !key->modifiers().testFlag(Qt::ShiftModifier);
        const auto cursor = textCursor();
        if (cursor.hasSelection() && !cursor.charFormat().anchorHref().isEmpty()) {
            for (auto block = document()->begin(); block.isValid(); block = block.next()) {
                for (auto it = block.begin(); !it.atEnd(); ++it) {
                    const auto fragment = it.fragment();
                    if (fragment.charFormat().anchorHref().isEmpty()) continue;
                    if (next ? fragment.position() >= cursor.selectionEnd()
                             : fragment.position() + fragment.length() <= cursor.selectionStart())
                        return QTextBrowser::event(event);
                }
            }
            // A scroll area has internal focus proxies. Skip those and move
            // to the next eligible control in this dialog's focus chain.
            auto *target = this->nextInFocusChain();
            if (!next) target = previousInFocusChain();
            while (target != this) {
                if (!isAncestorOf(target) && !target->isAncestorOf(this) && target->focusProxy()!=this
                    && target->isVisible() && target->isEnabled()
                    && (target->focusPolicy() & Qt::TabFocus)) {
                    target->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
                    event->accept();
                    return true;
                }
                target = next ? target->nextInFocusChain() : target->previousInFocusChain();
            }
        }
        return QTextBrowser::event(event);
    }
};

void displayLinks(QTextBrowser *browser)
{
    browser->setOpenLinks(false);
    QObject::connect(browser, &QTextBrowser::anchorClicked, browser, [](const QUrl &url) {
        if (url.scheme() == u"https" && !url.host().isEmpty()) QDesktopServices::openUrl(url);
    });
}

QString quantity(std::optional<double> value)
{
    return value ? QString::number(*value,'f',6) : Tr::tr("Unknown");
}

QString sensorDetails(const QJsonObject &sensor)
{
    if (sensor.isEmpty()) return Tr::tr("Select an exact sensor order.");
    QString html = u"<h3>%1 · %2</h3>"_s.arg(sensor.value(u"brand").toString().toHtmlEscaped(),
                                             sensor.value(u"part").toString().toHtmlEscaped());
    html += sensor.value(u"status").toString() == u"hold" ? Tr::tr("Catalog hold") : Tr::tr("Review only");
    html += u"<table cellpadding='4'>"_s;
    const auto field = [&](const QString &label, QStringView key) {
        const QString value = sensor.value(key).toString();
        html += u"<tr><td><b>%1</b></td><td>%2</td></tr>"_s.arg(label.toHtmlEscaped(),
            value.isEmpty() ? Tr::tr("Unknown") : value.toHtmlEscaped());
    };
    field(Tr::tr("Sensor type"),u"kind");
    field(Tr::tr("Range and units"),u"measurement_range");
    field(Tr::tr("Datum and mounting thread"),u"mount_or_thread");
    field(Tr::tr("Operating temperature"),u"temperature_info");
    field(Tr::tr("Seal"),u"seal");
    field(Tr::tr("Factory interface"),u"factory_interface");
    field(Tr::tr("Connector or leads"),u"termination");
    field(Tr::tr("Mate"),u"mate");
    field(Tr::tr("Cable length (mm)"),u"wire_mm");
    field(Tr::tr("Length basis"),u"length_basis");
    field(Tr::tr("Supply"),u"supply");
    field(Tr::tr("Output"),u"output");
    field(Tr::tr("Calibration"),u"curve_kind");
    field(Tr::tr("Operating reference (mA)"),u"specified_mA");
    field(Tr::tr("Planning ceiling (mA)"),u"budget_upper_mA");
    field(Tr::tr("Typical (mA)"),u"typical_mA");
    field(Tr::tr("Maximum excitation (mA)"),u"measurement_ceiling_mA");
    field(Tr::tr("Current basis"),u"current_basis");
    if (sensor.contains(u"oxygen_type")) {
        field(Tr::tr("LSU generation"),u"oxygen_type");
        field(Tr::tr("Heater (W)"),u"heater_W");
        html += u"<tr><td colspan='2'>"_s + Tr::tr("Keep the calibrated connector. Confirm controller and length. Only downstream adapters are permitted.") + u"</td></tr>"_s;
    }
    html += u"</table>"_s;
    for (const auto key : {QStringView(u"notes"),QStringView(u"r9_open"),QStringView(u"finding_R10"),QStringView(u"finding_R11")}) {
        const auto value = sensor.value(key).toString();
        if (!value.isEmpty()) html += u"<p>"_s + value.toHtmlEscaped() + u"</p>"_s;
    }
    const auto pins = sensor.value(u"SensorTerminals").toArray();
    if (!pins.isEmpty()) {
        html += u"<h4>"_s + Tr::tr("Factory terminals and leads") + u"</h4>"_s;
        for (const auto &value : pins) {
            const auto pin = value.toObject();
            html += u"%1 · %2<br>"_s.arg(pin.value(u"terminal_or_wire").toString().toHtmlEscaped(),
                                         pin.value(u"function").toString().toHtmlEscaped());
        }
    }
    const auto points = sensor.value(u"points").toArray();
    if (!points.isEmpty()) {
        html += u"<h4>"_s + Tr::tr("Temperature samples (°C / Ω)") + u"</h4>"_s;
        for (const auto &value : points) {
            const auto point = value.toObject();
            html += u"%1 °C · %2 Ω"_s.arg(point.value(u"c").toDouble()).arg(point.value(u"ohm").toDouble(),0,'g',10);
            if (point.contains(u"toleranceOhm")) html += u" ± %1 Ω"_s.arg(point.value(u"toleranceOhm").toDouble());
            html += u"<br>"_s;
        }
    }
    for (const auto key : {QStringView(u"SensorPressure"),QStringView(u"SensorCheckpointBands"),QStringView(u"SensorEstimates")}) {
        const auto rows = sensor.value(key).toArray();
        if (rows.isEmpty()) continue;
        html += u"<h4>"_s + (key == u"SensorPressure" ? Tr::tr("Pressure signal at 5 V") :
            key == u"SensorEstimates" ? Tr::tr("Planning estimates only") : Tr::tr("Checkpoint bands only")) + u"</h4>"_s;
        for (const auto &value : rows) {
            const auto row = value.toObject();
            if (key == u"SensorPressure")
                html += u"%1 psi · %2 V<br>"_s.arg(row.value(u"psi").toString(),row.value(u"signal_V").toString());
            else if (key == u"SensorEstimates")
                html += u"%1 °C · %2 Ω<br>"_s.arg(row.value(u"degC").toString(),row.value(u"ohm").toString());
            else html += u"%1 °C · %2–%3 Ω<br>"_s.arg(row.value(u"degC").toString(),row.value(u"min_ohm").toString(),row.value(u"max_ohm").toString());
        }
    }
    for (const auto key : {QStringView(u"source"),QStringView(u"additional"),QStringView(u"r9_source")}) {
        for (const auto &url : sensor.value(key).toString().split(u'|',Qt::SkipEmptyParts)) {
            if (url.startsWith(u"https://")) html += u"<p><a href='%1'>%1</a></p>"_s.arg(url.toHtmlEscaped());
        }
    }
    return html;
}

QDoubleSpinBox *input(QWidget *parent, double initial, int decimals = 4)
{
    auto *box = new QDoubleSpinBox(parent);
    box->setRange(0,1000000);
    box->setDecimals(decimals);
    box->setValue(initial);
    box->setKeyboardTracking(false);
    return box;
}

struct BiasFields {
    QDoubleSpinBox *voltage, *maximum, *resistance, *minimum, *separateVoltage, *separateMaximum;
    QCheckBox *confirmed, *isolated, *cherry, *external, *separate;
    explicit BiasFields(QFormLayout *form)
    {
        auto *parent = form->parentWidget();
        voltage = input(parent, 5);
        maximum = input(parent, 5.15);
        resistance = input(parent, 5600);
        minimum = input(parent, 5544);
        form->addRow(Tr::tr("Bias or supply (V)"), voltage);
        form->addRow(Tr::tr("Maximum supply (V)"), maximum);
        form->addRow(Tr::tr("Series resistance (Ω)"), resistance);
        form->addRow(Tr::tr("Minimum resistance (Ω)"), minimum);
        confirmed = new QCheckBox(Tr::tr("Confirm actual supply, wiring and limits"), parent);
        isolated = new QCheckBox(Tr::tr("Isolated path, one resistor, known return"), parent);
        cherry = new QCheckBox(Tr::tr("Confirmed Cherry GS100502 hardware"), parent);
        external = new QCheckBox(Tr::tr("External Hall pull-up"), parent);
        separate = new QCheckBox(Tr::tr("Pull-up on a separate rail"), parent);
        for (auto *check : {confirmed,isolated,cherry,external,separate}) form->addRow(check);
        separateVoltage = input(parent,0);
        separateMaximum = input(parent,0);
        form->addRow(Tr::tr("Separate pull-up voltage (V)"),separateVoltage);
        form->addRow(Tr::tr("Separate pull-up maximum (V)"),separateMaximum);
        for (auto *box : {separateVoltage,separateMaximum}) {
            box->setEnabled(false);
            QObject::connect(separate,&QCheckBox::toggled,box,&QWidget::setEnabled);
        }
        const auto reset = [confirmation = confirmed] { confirmation->setChecked(false); };
        for (auto *box : {voltage,maximum,resistance,minimum,separateVoltage,separateMaximum})
            QObject::connect(box,&QDoubleSpinBox::valueChanged,parent,reset);
        for (auto *box : {isolated,cherry,external,separate})
            QObject::connect(box,&QCheckBox::toggled,parent,reset);
    }
    calc::Bias value() const
    {
        return {voltage->value(),maximum->value(),resistance->value(),minimum->value(),confirmed->isChecked(),
                isolated->isChecked(),false,false,cherry->isChecked(),external->isChecked(),separate->isChecked(),
                separateVoltage->value(),separateMaximum->value()};
    }
    QJsonObject json() const
    {
        const auto b = value();
        return {{u"voltage"_s,b.voltage},{u"maximumVoltage"_s,b.maximumVoltage},{u"pullup"_s,b.pullup},
            {u"minimumPullup"_s,b.minimumPullup},{u"confirmed"_s,b.confirmed},{u"isolated"_s,b.isolated},
            {u"cherry"_s,b.cherry},{u"externalPullup"_s,b.externalPullup},{u"separateBias"_s,b.separateBias},
            {u"externalVoltage"_s,b.externalVoltage},{u"externalMaximumVoltage"_s,b.externalMaximumVoltage}};
    }
    void restore(const QJsonObject &data)
    {
        if (data.isEmpty()) return;
        voltage->setValue(data.value(u"voltage").toDouble());
        maximum->setValue(data.value(u"maximumVoltage").toDouble());
        resistance->setValue(data.value(u"pullup").toDouble());
        minimum->setValue(data.value(u"minimumPullup").toDouble());
        isolated->setChecked(data.value(u"isolated").toBool());
        cherry->setChecked(data.value(u"cherry").toBool());
        external->setChecked(data.value(u"externalPullup").toBool());
        separate->setChecked(data.value(u"separateBias").toBool());
        separateVoltage->setValue(data.value(u"externalVoltage").toDouble());
        separateMaximum->setValue(data.value(u"externalMaximumVoltage").toDouble());
    }
};

QString currentText(const calc::SensorCurrent &result)
{
    if (result.blocked) return Tr::tr("Calculation blocked. %1").arg(result.notes.join(u'\n'));
    const auto bias = result.pullupMa ? Tr::tr("\nPull-up %1 mA").arg(quantity(result.pullupMa)) : QString();
    return Tr::tr("Operating ceiling %1 mA\nAverage %2 mA\nHighest sample %3 mA\nTolerance bound %4 mA\nStartup %5 mA\nPeak sample power %6 mW\n%7")
        .arg(quantity(result.operatingMa),quantity(result.averageMa),quantity(result.highestSampleMa),
             quantity(result.toleranceMa),quantity(result.startupMa),quantity(result.powerMw),result.notes.join(u'\n')) + bias;
}
}

QString sensorDetailsHtml(const QJsonObject &sensor)
{
    return sensorDetails(sensor);
}

SensorBrowser::SensorBrowser(const Library &library, QWidget *parent)
    : QWidget(parent), m_library(library), m_filter(new QLineEdit(this)), m_results(new QListWidget(this)),
      m_details(new ReviewLinks(this))
{
    auto *layout = new QVBoxLayout(this);
    m_filter->setPlaceholderText(tr("Search sensors by manufacturer, order, alias or type"));
    m_filter->setAccessibleName(tr("Sensor search"));
    m_filter->setClearButtonEnabled(true);
    m_results->setAccessibleName(tr("Sensor results"));
    m_details->setAccessibleName(tr("Sensor properties"));
    m_details->setTabChangesFocus(true);
    auto *split = new QSplitter(this);
    split->addWidget(m_results);
    split->addWidget(m_details);
    split->setStretchFactor(1,2);
    layout->addWidget(m_filter);
    layout->addWidget(split,1);
    displayLinks(m_details);
    connect(m_filter,&QLineEdit::textChanged,this,&SensorBrowser::refresh);
    connect(m_results,&QListWidget::currentItemChanged,this,&SensorBrowser::showRecord);
    refresh();
}

void SensorBrowser::setLibrary(const Library &library)
{
    const auto id = selectedId();
    m_library = library;
    rebuild(id,m_results->verticalScrollBar()->value(),m_details->verticalScrollBar()->value());
}

QString SensorBrowser::selectedId() const
{
    return m_results->currentItem() ? m_results->currentItem()->data(Qt::UserRole).toString() : QString();
}

QJsonObject SensorBrowser::record() const
{
    return io::review::sensor(m_library,selectedId());
}

void SensorBrowser::select(const QString &id)
{
    for (int i = 0; i < m_results->count(); ++i) {
        if (m_results->item(i)->data(Qt::UserRole).toString() == id) {
            m_results->setCurrentRow(i);
            return;
        }
    }
}

void SensorBrowser::showSensor(const QString &id)
{
    if (io::review::sensor(m_library,id).isEmpty()) return;
    m_filter->setText(id);
    select(id);
}

void SensorBrowser::saveView() const
{
    QSettings settings;
    settings.beginGroup(u"catalog/sensors"_s);
    settings.setValue(u"search"_s,m_filter->text());
    settings.setValue(u"record"_s,selectedId());
    settings.setValue(u"resultsOffset"_s,m_results->verticalScrollBar()->value());
    settings.setValue(u"detailsOffset"_s,m_details->verticalScrollBar()->value());
}

void SensorBrowser::restoreView()
{
    QSettings settings;
    settings.beginGroup(u"catalog/sensors"_s);
    const QSignalBlocker block(m_filter);
    m_filter->setText(settings.value(u"search"_s).toString());
    rebuild(settings.value(u"record"_s).toString(),settings.value(u"resultsOffset"_s).toInt(),
        settings.value(u"detailsOffset"_s).toInt());
}

void SensorBrowser::refresh()
{
    rebuild({},0,0);
}

void SensorBrowser::rebuild(const QString &previous, int listOffset, int detailsOffset)
{
    const QSignalBlocker block(m_results);
    m_results->clear();
    for (const auto &id : io::review::sensorSearch(m_library,m_filter->text())) {
        const auto record = io::review::sensor(m_library,id);
        const auto name = record.value(u"brand").toString() + u" · "_s + record.value(u"part").toString();
        const auto state = record.value(u"status").toString() == u"hold" ? tr("Hold") : tr("Review");
        auto *item = new QListWidgetItem(name + u" · "_s + state,m_results);
        item->setData(Qt::UserRole,id);
        item->setToolTip(record.value(u"kind").toString());
    }
    select(previous);
    if (previous.isEmpty() && m_results->count()) m_results->setCurrentRow(0);
    showRecord();
    if (selectedId() != previous || previous.isEmpty()) return;
    const auto restore = [this,previous,listOffset,detailsOffset] {
        if (selectedId() != previous) return;
        m_results->verticalScrollBar()->setValue(listOffset);
        m_details->verticalScrollBar()->setValue(detailsOffset);
    };
    restore();
    if (!isVisible()) QTimer::singleShot(0,this,restore);
}

void SensorBrowser::showRecord()
{
    auto details = sensorDetails(record());
    const auto approved = io::review::acceptedEvidence(m_library,u"sensors",selectedId());
    if (!approved.isEmpty()) details.prepend(tr("<p>Reviewed evidence fields: %1</p>").arg(approved.keys().join(u", "_s).toHtmlEscaped()));
    const auto conflicts = io::review::sensorConflicts(m_library);
    if (!conflicts.isEmpty()) details.prepend(u"<p>"_s + conflicts.join(u'\n').toHtmlEscaped() + u"</p>"_s);
    m_details->setHtml(details);
    emit selected(selectedId());
}

AmperageDialog::AmperageDialog(Document *document, QWidget *parent, const QString &connectorId,
                                 SchematicView *view, const QString &railKey)
    : QDialog(parent), m_view(view), m_railKey(railKey), m_document(document), m_report(new ReviewLinks(this)), m_connectorId(connectorId)
{
    setWindowTitle(tr("Amperage"));
    resize(1080,720);
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    layout->addWidget(tabs);
    auto *circuits = new QWidget(tabs);
    auto *circuitLayout = new QVBoxLayout(circuits);
    m_report->setObjectName(u"projectRailReport"_s);
    m_report->setAccessibleName(tr("Circuit current report"));
    m_report->setTabChangesFocus(true);
    displayLinks(m_report);
    auto *cards = new QScrollArea(circuits);
    cards->setWidgetResizable(true);
    cards->setMinimumHeight(150);
    cards->setMaximumHeight(190);
    auto *body = new QWidget;
    m_cards = new QHBoxLayout(body);
    m_cards->setContentsMargins(0,0,0,0);
    cards->setWidget(body);
    circuitLayout->addWidget(cards);
    m_details = new QLabel(circuits);
    m_details->setWordWrap(true);
    m_details->setTextFormat(Qt::PlainText);
    circuitLayout->addWidget(m_details);
    m_filter = new QLineEdit(circuits);
    m_filter->setObjectName(u"railFilter"_s);
    m_filter->setPlaceholderText(tr("Filter loads by name, pin, origin or role"));
    m_filter->setAccessibleName(tr("Filter loads"));
    m_filter->setText(document->property("railFilter").toString());
    connect(m_filter,&QLineEdit::textChanged,this,[this](const QString &s){m_document->setProperty("railFilter",s);});
    circuitLayout->addWidget(m_filter);
    m_loads = new QTableWidget(0,9,circuits);
    m_loads->setObjectName(u"railLoads"_s);
    m_loads->setAccessibleName(tr("Loads on selected rail"));
    m_loads->setHorizontalHeaderLabels({tr("Load"),tr("Pin"),tr("Running mA"),tr("Average mA"),
        tr("Startup mA"),tr("Duration s"),tr("Qty"),tr("Origin"),tr("Action")});
    m_loads->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_loads->verticalHeader()->hide();
    m_loads->setSortingEnabled(true);
    m_loads->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_loads->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_loads->setTabKeyNavigation(false);
    circuitLayout->addWidget(m_loads,2);
    connect(m_filter,&QLineEdit::textChanged,this,&AmperageDialog::showLoads);
    circuitLayout->addWidget(m_report,1);
    auto *save = new QPushButton(tr("Export rail report…"),circuits);
    auto *sourceButton = new QPushButton(tr("Configure supply…"),circuits);
    auto *actions = new QHBoxLayout;
    auto *add = new QPushButton(tr("Add load"),circuits);
    add->setObjectName(u"addLoad"_s);
    actions->addWidget(add);
    connect(add,&QPushButton::clicked,this,[this] {
        SensorSetup setup(m_document,this,{},m_railKey);
        if (setup.exec()!=QDialog::Accepted) return;
        auto plan = setup.plan();
        if (m_view && !plan.device.circuit.value(u"manual").toBool()) {
            accept();
            m_view->placeSensor(plan);
            return;
        }
        if (!plan.device.circuit.value(u"manual").toBool()) {
            QMessageBox::information(this,tr("Add load"),tr("Open a schematic to place a device or select Manual load."));
            return;
        }
        QString error;
        if (auto command = sensorCommand(m_document->model(),plan,error))
            m_document->undoStack()->push(command.release());
        else QMessageBox::warning(this,tr("Add load"),error);
    });
    actions->addWidget(sourceButton);
    actions->addWidget(save);
    circuitLayout->addLayout(actions);
    connect(sourceButton,&QPushButton::clicked,this,[this] {
        auto *model=m_document->model();
        const auto &harness=model->harness();
        std::vector<PinRef> choices;
        QStringList labels;
        for (const auto &connector : harness.connectors) {
            if (connector.deviceMember || (!m_connectorId.isEmpty() && connector.id!=m_connectorId)) continue;
            for (const auto &pin : connector.pins) {
                if (pin.isCavityPlug) continue;
                choices.push_back({connector.id,pin.id});
                labels << tr("%1 · %2 / %3").arg(choices.size()).arg(connector.label,pin.label);
            }
        }
        if (choices.empty()) {
            QMessageBox::information(this,tr("Configure supply"),tr("Select a standalone source connector with an available pin."));
            return;
        }
        bool ok=false;
        const auto label=QInputDialog::getItem(this,tr("Configure supply"),tr("Source pin"),labels,0,false,&ok);
        if (!ok) return;
        const auto selected=choices[size_t(labels.indexOf(label))];
        const auto *connector=model->find<Connector>(selected.connectorId);
        if (!connector) return;
        const auto original=*connector;
        auto edited=original;
        auto pin=std::find_if(edited.pins.begin(),edited.pins.end(),[&](const auto &p){return p.id==selected.pinId;});
        if (pin==edited.pins.end()) return;
        const auto previous=pin->extra.value(u"supply151").toObject();
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Supply · %1").arg(label));
        auto *form=new QFormLayout(&dialog);
        auto *group=new QLineEdit(previous.value(u"group").toString(),&dialog);
        auto *reference=new QLineEdit(previous.value(u"reference").toString(),&dialog);
        form->addRow(tr("Shared rail within this connector"),group);
        form->addRow(tr("Source and conditions"),reference);
        const std::vector<std::pair<QString,QString>> names{{u"voltageV"_s,tr("Voltage (V)")},
            {u"limitA"_s,tr("Continuous limit (A)")},{u"peakA"_s,tr("Peak limit (A)")},
            {u"durationS"_s,tr("Peak duration (s)")},{u"reservePercent"_s,tr("Reserve (%)")}};
        std::vector<QDoubleSpinBox *> values;
        for (const auto &[key,caption] : names) {
            auto *box=input(&dialog,previous.value(key).toDouble());
            if (key==u"reservePercent") box->setMaximum(99.99);
            form->addRow(caption,box);
            values.push_back(box);
        }
        auto *confirmed=new QCheckBox(tr("Confirm the actual source and return"),&dialog);
        form->addRow(confirmed);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::Reset,&dialog);
        form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        connect(buttons->button(QDialogButtonBox::Reset),&QPushButton::clicked,&dialog,[&]{dialog.done(2);});
        const auto action=dialog.exec();
        if (action==QDialog::Rejected) return;
        if (action==2) pin->extra.remove(u"supply151");
        else {
            QJsonObject source{{u"group"_s,group->text().trimmed()},{u"reference"_s,reference->text().trimmed()},
                               {u"confirmed"_s,confirmed->isChecked()}};
            for (size_t i=0;i<names.size();++i)
                if (values[i]->value()>0) source[names[i].first]=values[i]->value();
            pin->extra[u"supply151"]=source;
        }
        const auto *live=model->find<Connector>(selected.connectorId);
        if (live && *live==original && edited!=original)
            m_document->undoStack()->push(new UpdateEntityCommand<Connector>(model,edited,tr("Configure supply")));
    });
    connect(save,&QPushButton::clicked,this,[this] {
        const auto path = QFileDialog::getSaveFileName(this,tr("Export rail report"),u"amperage.csv"_s,tr("CSV files (*.csv)"));
        if (path.isEmpty()) return;
        const auto bytes = calc::railReport(m_document->model()->harness(),&m_document->model()->library());
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(this,tr("Export rail report"),file.errorString());
    });
    tabs->addTab(circuits,tr("Project rails"));
    auto *worksheet = new QWidget(tabs);
    auto *columns = new QHBoxLayout(worksheet);
    auto *sensors = new SensorBrowser(document->model()->library(),worksheet);
    columns->addWidget(sensors,2);
    auto *panel = new QWidget;
    auto *fields = new QFormLayout(panel);
    fields->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto *scroll = new QScrollArea(worksheet);
    scroll->setWidgetResizable(true);
    scroll->setWidget(panel);
    connect(qApp,&QApplication::focusChanged,scroll,[scroll,panel](QWidget *,QWidget *focused) {
        if (focused && panel->isAncestorOf(focused)) scroll->ensureWidgetVisible(focused,8,8);
    });
    columns->addWidget(scroll,1);
    connect(document->model(),&HarnessModel::libraryChanged,sensors,[document,sensors] {
        sensors->setLibrary(document->model()->library());
    });
    auto *description = new QLabel(tr("Example inputs. Enter actual limits before confirming the circuit."),panel);
    description->setWordWrap(true);
    fields->addRow(description);
    auto *guided = new QPushButton(tr("Guided sensor setup"),panel);
    fields->addRow(guided);
    connect(guided,&QPushButton::clicked,this,[this,sensors]{
        SensorSetup setup(m_document,this,sensors->selectedId(),m_railKey);
        if (setup.exec()!=QDialog::Accepted) return;
        auto draft = setup.plan();
        if (m_view) {
            accept();
            m_view->placeSensor(draft);
        } else if (draft.device.circuit.value(u"manual").toBool()) {
            QString error;
            if (auto cmd = sensorCommand(m_document->model(),draft,error)) m_document->undoStack()->push(cmd.release());
            else QMessageBox::warning(this,tr("Add load"),error);
        }
    });
    auto bias = std::make_shared<BiasFields>(fields);
    auto *units = new QComboBox(panel);
    units->addItems({tr("°C"),tr("°F")});
    fields->addRow(tr("Temperature units"),units);
    auto *dwell = new QLineEdit(panel);
    dwell->setPlaceholderText(tr("Temperature / seconds, separated by commas"));
    dwell->setAccessibleName(tr("Temperature and dwell"));
    fields->addRow(tr("Logged samples"),dwell);
    auto *equal = new QCheckBox(tr("Equal weight at each tabulated point"),panel);
    fields->addRow(equal);
    auto *calculate = new QPushButton(tr("Calculate"),panel);
    fields->addRow(calculate);
    auto *result = new QLabel(panel);
    result->setWordWrap(true);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    result->setAccessibleName(tr("Calculated current"));
    fields->addRow(result);
    auto *feed = new QComboBox(panel);
    feed->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    feed->setMinimumContentsLength(16);
    connect(feed,&QComboBox::currentTextChanged,feed,&QWidget::setToolTip);
    feed->setObjectName(u"comparisonRail"_s);
    feed->setAccessibleName(tr("Comparison supply"));
    fields->addRow(tr("Comparison supply"),feed);
    auto *compare = new QPushButton(tr("Compare with saved channels"),panel);
    auto *saveChannel = new QPushButton(tr("Save channel for comparison"),panel);
    fields->addRow(saveChannel);
    fields->addRow(compare);
    auto *combined = new QLabel(panel);
    combined->setWordWrap(true);
    fields->addRow(combined);
    auto channel = std::make_shared<calc::SensorCurrent>();
    struct Comparison {
        QString key, name, part;
        calc::SensorCurrent current;
    };
    auto previous = std::make_shared<std::vector<Comparison>>();
    const auto clear = [result,channel,combined] { result->clear(); combined->clear(); *channel = {}; };
    for (auto *box : {bias->voltage,bias->maximum,bias->resistance,bias->minimum,bias->separateVoltage,bias->separateMaximum})
        connect(box,&QDoubleSpinBox::valueChanged,panel,clear);
    for (auto *box : {bias->confirmed,bias->isolated,bias->cherry,bias->external,bias->separate,equal})
        connect(box,&QCheckBox::toggled,panel,clear);
    const auto refreshSources = [this,feed,previous,clear] {
        const auto current = feed->currentData().toString();
        feed->clear();
        feed->addItem(tr("Standalone estimate"),QString());
        for (const auto &rail : calc::traceRails(m_document->model()->harness(),&m_document->model()->library()))
            if (!rail.source.isEmpty()) feed->addItem(rail.name,rail.key);
        feed->setCurrentIndex(std::max(0,feed->findData(current.isEmpty() ? m_railKey : current)));
        previous->clear();
        clear();
    };
    refreshSources();
    connect(document->model(),&HarnessModel::libraryChanged,panel,refreshSources);
    connect(document->model(),&HarnessModel::harnessReset,panel,refreshSources);
    connect(document->model(),&HarnessModel::entityAdded,panel,refreshSources);
    connect(document->model(),&HarnessModel::entityRemoved,panel,refreshSources);
    connect(document->model(),&HarnessModel::entityChanged,panel,refreshSources);
    connect(feed,&QComboBox::currentIndexChanged,panel,clear);
    connect(dwell,&QLineEdit::textChanged,panel,clear);
    connect(units,&QComboBox::currentIndexChanged,panel,clear);
    connect(sensors,&SensorBrowser::selected,panel,[bias,clear](const QString &) {
        bias->confirmed->setChecked(false);
        bias->cherry->setChecked(false);
        clear();
    });
    connect(calculate,&QPushButton::clicked,panel,[=] {
        std::vector<calc::TemperatureSample> samples;
        for (const auto &entry : dwell->text().split(u',',Qt::SkipEmptyParts)) {
            const auto pair = entry.split(u'/');
            bool validTemperature = false, validWeight = false;
            double temperature = pair.first().trimmed().toDouble(&validTemperature);
            double seconds = pair.last().trimmed().toDouble(&validWeight);
            if (pair.size() != 2 || !validTemperature || !validWeight) {
                clear();
                result->setText(tr("Use one temperature and dwell time per sample."));
                return;
            }
            if (units->currentIndex() == 1) temperature = (temperature - 32) * 5 / 9;
            samples.push_back({temperature,seconds});
        }
        *channel = calc::sensorCurrent(sensors->record(),bias->value(),samples,equal->isChecked());
        result->setText(currentText(*channel));
    });
    connect(saveChannel,&QPushButton::clicked,panel,[=] {
        if (channel->samples.empty()) {combined->setText(tr("Calculate a temperature profile first.")); return;}
        previous->push_back({feed->currentData().toString(),feed->currentText(),
                             sensors->record().value(u"part").toString(),*channel});
        combined->setText(tr("Saved channels in this worksheet: %1 · %2").arg(previous->size()).arg(feed->currentText()));
    });
    connect(compare,&QPushButton::clicked,panel,[=] {
        auto channels = *previous;
        if (!channel->samples.empty()) channels.push_back({feed->currentData().toString(),feed->currentText(),
            sensors->record().value(u"part").toString(),*channel});
        if (channels.size()<2) {combined->setText(tr("Choose at least two physical channels.")); return;}
        QMap<QString,std::vector<calc::SensorCurrent>> groups;
        QMap<QString,QString> names;
        QStringList lines;
        for (const auto &entry : channels) {
            groups[entry.key].push_back(entry.current);
            names[entry.key] = entry.name;
            lines << tr("%1 · %2 · Average %3 mA · Startup %4 mA")
                .arg(entry.name,entry.part,quantity(entry.current.averageMa),quantity(entry.current.startupMa));
        }
        for (auto it=groups.cbegin();it!=groups.cend();++it) {
            const auto &pair = it.value();
            lines << tr("%1 · Aligned samples %2 mA · Independent maxima %3 mA")
                .arg(names.value(it.key()),quantity(calc::coincidentMaximum(pair)),quantity(calc::independentMaximum(pair)));
        }
        lines << tr("Confirm the sample timing before relying on alignment.");
        combined->setText(lines.join(u'\n'));
    });
    auto *resetChannels = new QPushButton(tr("Clear saved channels"),panel);
    fields->addRow(resetChannels);
    connect(resetChannels,&QPushButton::clicked,panel,[previous,combined] { previous->clear(); combined->clear(); });
    tabs->addTab(worksheet,tr("Sensor calculator"));
    tabs->addTab(tpsWorksheet(document,tabs),tr("TPS"));
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close,this);
    connect(close,&QDialogButtonBox::rejected,this,&QDialog::reject);
    layout->addWidget(close);
    const auto *model = document->model();
    connect(model,&HarnessModel::entityChanged,this,&AmperageDialog::refresh);
    connect(model,&HarnessModel::entityAdded,this,&AmperageDialog::refresh);
    connect(model,&HarnessModel::entityRemoved,this,&AmperageDialog::refresh);
    connect(model,&HarnessModel::harnessReset,this,&AmperageDialog::refresh);
    connect(model,&HarnessModel::libraryChanged,this,&AmperageDialog::refresh);
    refresh();
}

QWidget *AmperageDialog::tpsWorksheet(Document *document, QWidget *parent)
{
    auto *tps = new QWidget(parent);
    auto *tpsLayout = new QVBoxLayout(tps);
    auto *tracks = new QHBoxLayout;
    tpsLayout->addLayout(tracks);
    auto *tpsResult = new QLabel(tps);
    tpsResult->setAccessibleName(tr("TPS results"));
    tpsResult->setWordWrap(true);
    tpsResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    struct TrackFields {
        QGroupBox *group;
        QComboBox *feed;
        QDoubleSpinBox *voltage, *maximum, *resistance, *minimum, *start, *end;
        QCheckBox *active, *unloaded, *independent;
        calc::TpsTrack values() const {
            return {voltage->value(),maximum->value(),resistance->value(),minimum->value(),
                start->value(),end->value(),active->isChecked(),unloaded->isChecked(),independent->isChecked()};
        }
    };
    const auto makeTrack = [&](int index) {
        auto *group = new QGroupBox(tr("Track %1").arg(index),tps);
        group->setCheckable(index == 2);
        if (index == 2) group->setChecked(false);
        tracks->addWidget(group);
        auto *form = new QFormLayout(group);
        auto *feed = new QComboBox(group);
        feed->setAccessibleName(tr("Track %1 feed").arg(index));
        const auto addInput = [&](const QString &label, double value) {
            auto *box = input(group,value);
            box->setAccessibleName(tr("Track %1 · %2").arg(index).arg(label));
            form->addRow(label,box);
            connect(box,&QDoubleSpinBox::valueChanged,tpsResult,&QLabel::clear);
            return box;
        };
        form->addRow(tr("Supply rail"),feed);
        auto *voltage = addInput(tr("Supply (V)"),5);
        auto *maximum = addInput(tr("Maximum supply (V)"),5.15);
        auto *resistance = addInput(tr("End-to-end resistance (Ω)"),5000);
        auto *minimum = addInput(tr("Minimum track resistance (Ω)"),4000);
        auto *start = addInput(tr("Start travel (%)"),10);
        auto *end = addInput(tr("End travel (%)"),90);
        start->setMaximum(100);
        end->setMaximum(100);
        auto *active = new QCheckBox(tr("Active TPS"),group);
        auto *unloaded = new QCheckBox(tr("Confirmed unloaded wiper"),group);
        auto *independent = new QCheckBox(tr("Independent track, no additional bias"),group);
        for (auto *check : {active,unloaded,independent}) {
            form->addRow(check);
            connect(check,&QCheckBox::toggled,tpsResult,&QLabel::clear);
        }
        connect(feed,&QComboBox::currentIndexChanged,group,[=] {
            const auto nominal = feed->currentData(Qt::UserRole+1);
            if (nominal.isValid()) {
                voltage->setValue(nominal.toDouble());
                maximum->setValue(0);
            }
            voltage->setReadOnly(nominal.isValid());
            unloaded->setChecked(false);
            independent->setChecked(false);
            tpsResult->clear();
        });
        connect(group,&QGroupBox::toggled,tpsResult,&QLabel::clear);
        return TrackFields{group,feed,voltage,maximum,resistance,minimum,start,end,active,unloaded,independent};
    };
    const auto first = makeTrack(1);
    const auto second = makeTrack(2);
    const auto refreshFeeds = [=] {
        const auto *model = document->model();
        const auto rails = calc::traceRails(model->harness(),&model->library());
        for (auto *feed : {first.feed,second.feed}) {
            feed->clear();
            feed->addItem(tr("Manual rail A"),u"manual-A"_s);
            feed->addItem(tr("Manual rail B"),u"manual-B"_s);
            for (const auto &rail : rails) {
                if (!rail.voltage || rail.topologyConflict) continue;
                feed->addItem(rail.name,rail.key);
                feed->setItemData(feed->count()-1,*rail.voltage,Qt::UserRole+1);
            }
        }
    };
    refreshFeeds();
    connect(document->model(),&HarnessModel::harnessReset,tps,refreshFeeds);
    connect(document->model(),&HarnessModel::libraryChanged,tps,refreshFeeds);
    connect(document->model(),&HarnessModel::entityChanged,tps,refreshFeeds);
    connect(document->model(),&HarnessModel::entityAdded,tps,refreshFeeds);
    connect(document->model(),&HarnessModel::entityRemoved,tps,refreshFeeds);
    auto *tpsCalculate = new QPushButton(tr("Calculate TPS"),tps);
    tpsLayout->addWidget(tpsCalculate);
    tpsLayout->addWidget(tpsResult);
    tpsLayout->addStretch();
    connect(tpsCalculate,&QPushButton::clicked,tps,[=] {
        const auto a = calc::tpsReading(first.values());
        const auto describe = [](int index, const TrackFields &field, const calc::TpsReading &reading) {
            QString text = tr("Track %1 · %2 · Output %3 to %4 V · Nominal %5 mA · Operating ceiling %6 mA")
                .arg(index).arg(field.feed->currentText(),quantity(reading.startV),quantity(reading.endV),
                    quantity(reading.current.averageMa),quantity(reading.current.operatingMa));
            if (!reading.current.notes.isEmpty()) text += u'\n'+reading.current.notes.join(u'\n');
            return text;
        };
        QStringList lines{describe(1,first,a)};
        if (second.group->isChecked()) {
            const auto b = calc::tpsReading(second.values());
            lines << describe(2,second,b);
            if (a.current.blocked || b.current.blocked) {
                lines << tr("Incomplete budget. Confirm both independent tracks.");
            } else if (first.feed->currentData() == second.feed->currentData()) {
                if (first.voltage->value() != second.voltage->value() || first.maximum->value() != second.maximum->value())
                    lines << tr("Incomplete budget. Use identical voltage bounds on a shared rail.");
                else {
                    const auto ceiling = a.current.operatingMa && b.current.operatingMa
                        ? std::optional(*a.current.operatingMa + *b.current.operatingMa) : std::nullopt;
                    lines << tr("%1 · Combined nominal %2 mA · Operating ceiling %3 mA")
                        .arg(first.feed->currentText(),quantity(*a.current.averageMa+*b.current.averageMa),quantity(ceiling));
                }
            } else {
                lines << tr("Separate rails · Each feed carries its own track current.");
            }
        }
        tpsResult->setText(lines.join(u'\n'));
    });
    return tps;
}

void AmperageDialog::refresh()
{
    const auto &harness = m_document->model()->harness();
    QString html;
    m_rails = calc::traceRails(harness,&m_document->model()->library());
    while (auto *item=m_cards->takeAt(0)) {
        if (auto *widget=item->widget()) { widget->hide(); widget->deleteLater(); }
        delete item;
    }
    if (!m_rails.empty() && std::none_of(m_rails.begin(),m_rails.end(),[&](const auto &r){return r.key==m_railKey;}))
        m_railKey=m_rails.front().key;
    if (m_rails.empty()) m_railKey.clear();
    if (auto *previous = findChild<QButtonGroup *>(u"railCards"_s)) previous->deleteLater();
    auto *group = new QButtonGroup(this);
    group->setObjectName(u"railCards"_s);
    for (const auto &rail : m_rails) {
        auto *card = new QPushButton;
        card->setCheckable(true);
        card->setChecked(rail.key==m_railKey);
        card->setProperty("railKey",rail.key);
        const auto status = rail.overload ? tr("Overload") : !rail.effectiveLimitMa || rail.topologyConflict ||
            rail.unknownSustained || rail.unknownStartup || rail.unknownAverage ? tr("Incomplete") : tr("Within limit");
        const auto margin = rail.effectiveLimitMa ? *rail.effectiveLimitMa-rail.sustainedMa : 0;
        const auto limit = rail.effectiveLimitMa ? quantity(rail.effectiveLimitMa) : tr("Unknown");
        const auto budget = rail.effectiveLimitMa && *rail.effectiveLimitMa>0
            ? tr("%1% · %2 mA %3").arg(100*rail.sustainedMa / *rail.effectiveLimitMa,0,'g',5)
                .arg(std::abs(margin)).arg(margin<0 ? tr("over") : rail.unknownSustained || rail.topologyConflict
                    ? tr("unconfirmed margin") : tr("remaining")) : tr("Unknown limit");
        card->setText(tr("%1 · %2\n%3 / %4 mA\n%5\n%6").arg(rail.name,status)
            .arg(rail.sustainedMa).arg(limit,budget,rail.pins.join(u" / "_s)));
        card->setAccessibleName(card->text());
        card->setToolTip(calc::railSummary(rail));
        card->setStyleSheet(rail.overload ? u"QPushButton { border: 2px solid #df7048; padding: 7px; }"_s :
            u"QPushButton { padding: 7px; }"_s);
        group->addButton(card);
        m_cards->addWidget(card);
        connect(card,&QPushButton::clicked,this,[this,key=rail.key]{m_railKey=key;showLoads();});
    }
    m_cards->addStretch();
    showLoads();
    for (const auto &rail : m_rails) {
        html += u"<h3>%1</h3><p>%2</p>"_s.arg(rail.name.toHtmlEscaped(),calc::railSummary(rail).toHtmlEscaped());
        if (rail.sourceUrl.startsWith(u"https://")) html += u"<a href='%1'>%1</a>"_s.arg(rail.sourceUrl.toHtmlEscaped());
        else if (!rail.sourceUrl.isEmpty()) html+=u"<p>"_s+rail.sourceUrl.toHtmlEscaped()+u"</p>"_s;
    }
    if (html.isEmpty()) html = tr("No documented power sources in this project.");
    for (const auto &connector : harness.connectors) {
        if (connector.extra.contains(u"sensor151")) {
            const auto assessment=calc::sensorInterface(harness,m_document->model()->library(),connector);
            html += u"<p>"_s+connector.label.toHtmlEscaped()+u" · "_s+assessment.description().toHtmlEscaped()+u"</p>"_s;
        }
        if (connector.extra.contains(u"sensor151") && !calc::sensorConfigurationCurrent(harness,connector,&m_document->model()->library()))
            html += u"<p>"_s + tr("Sensor %1 has a stale or retired configuration. Confirm a replacement before calculating.").arg(connector.label).toHtmlEscaped() + u"</p>"_s;
        if (!connector.deviceMember || (!m_connectorId.isEmpty() && connector.id != m_connectorId)) continue;
        html += u"<h3>"_s + connector.label.toHtmlEscaped() + u"</h3>"_s;
        for (const auto &pin : connector.pins) {
            const auto rating = io::review::rating(*connector.deviceMember,pin.label,pin.baseFunction);
            const auto detail = io::review::ratingText(rating);
            html += u"<p>%1 · %2 · %3</p>"_s.arg(pin.label.toHtmlEscaped(),pin.baseFunction.toHtmlEscaped(),
                detail.isEmpty() ? tr("Rating unknown") : detail.toHtmlEscaped());
        }
    }
    m_report->setHtml(html);
}

void AmperageDialog::showLoads()
{
    const auto current = std::find_if(m_rails.begin(),m_rails.end(),[&](const auto &r){return r.key == m_railKey;});
    m_loads->setSortingEnabled(false);
    m_loads->setRowCount(0);
    if (current==m_rails.end()) {
        m_details->setText(tr("No documented power sources. Use Sensor calculator for a standalone estimate."));
        m_loads->setSortingEnabled(true);
        return;
    }
    m_details->setText(tr("%1 · %2 V · Reserve %3% · Unknown running %4, average %5, startup %6")
        .arg(current->name,quantity(current->voltage)).arg(current->reservePercent).arg(current->unknownSustained)
        .arg(current->unknownAverage).arg(current->unknownStartup));
    for (const auto &load : current->loads) {
        const auto terms = QStringList{load.name,load.pin,load.origin,load.role}.join(u' ');
        if (!terms.contains(m_filter->text(),Qt::CaseInsensitive)) continue;
        const int row=m_loads->rowCount();
        m_loads->insertRow(row);
        const auto add = [&](int col,const QVariant &text) {
            auto *item = new QTableWidgetItem;
            item->setData(Qt::DisplayRole,text);
            m_loads->setItem(row,col,item);
        };
        add(0,load.name);
        add(1,load.pin);
        int col=2;
        for (auto value : {load.runningMa,load.averageMa,load.startupMa,load.durationS})
            add(col++,value ? QVariant(*value) : QVariant(tr("Unknown")));
        add(6,load.quantity);
        add(7,load.origin);
        auto *locate = new QPushButton(tr("Locate wire"));
        locate->setAccessibleName(tr("Locate wire for %1").arg(load.name));
        locate->setEnabled(m_view && !load.wireId.isEmpty());
        m_loads->setCellWidget(row,8,locate);
        connect(locate,&QPushButton::clicked,this,[this,wire=load.wireId]{
            accept();
            m_view->inspectCircuit(m_railKey,wire);
        });
    }
    m_loads->setSortingEnabled(true);
    m_loads->resizeColumnsToContents();
}

void editSensorProperties(Document *document, const QString &connectorId, QWidget *parent)
{
    auto *model = document->model();
    const auto *connector = model->find<Connector>(connectorId);
    if (!connector) return;
    const Connector original = *connector;
    const auto saved = original.extra.value(u"sensor151").toObject();
    QDialog dialog(parent);
    dialog.resize(1000,720);
    dialog.setWindowTitle(Tr::tr("Sensor properties"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *browser = new SensorBrowser(model->library(),&dialog);
    layout->addWidget(browser,1);
    const auto savedId = saved.value(u"id").toString();
    const auto snapshot = calc::sensorProfile(original);
    const auto incoming = io::review::sensor(model->library(),savedId);
    const bool stale = !saved.isEmpty() && !calc::sensorConfigurationCurrent(model->harness(),original,&model->library());
    const bool changedSource = stale && savedId.startsWith(u"user-") && !snapshot.isEmpty() && incoming != snapshot;
    auto *acceptRevision = new QCheckBox(Tr::tr("Review this change and confirm the selected source"),&dialog);
    auto *retain = new QCheckBox(Tr::tr("Retain the saved local limits for this project only"),&dialog);
    acceptRevision->setVisible(changedSource && !incoming.isEmpty());
    const bool canRetain = changedSource && !incoming.isEmpty() && !snapshot.value(u"locked").toBool()
        && !incoming.value(u"locked").toBool() && snapshot.value(u"part") == incoming.value(u"part")
        && snapshot.value(u"brand") == incoming.value(u"brand");
    retain->setVisible(canRetain);
    if (stale) {
        auto *warning = new QLabel(Tr::tr("Saved sensor %1 needs review. Select an exact replacement or reconfirm the changed circuit.")
            .arg(saved.value(u"part").toString()),&dialog);
        warning->setTextFormat(Qt::PlainText);
        warning->setWordWrap(true);
        if (changedSource) {
            const auto describe = [](const QJsonObject &record) {
                if (record.isEmpty()) return Tr::tr("Missing or disputed source");
                return Tr::tr("%1 · %2 · %3 mA").arg(record.value(u"part").toString(),
                    record.value(u"source").toString(),quantity(record.value(u"ownerMaximumMa").isDouble()
                        ? std::optional(record.value(u"ownerMaximumMa").toDouble()) : std::nullopt));
            };
            warning->setText(Tr::tr("Sensor evidence changed. Review the source and confirm the circuit again.\nSaved %1\nLibrary %2")
                .arg(describe(snapshot),describe(incoming)));
        }
        layout->addWidget(warning);
    }
    layout->addWidget(acceptRevision);
    layout->addWidget(retain);
    auto *form = new QFormLayout;
    auto *interface = new QComboBox(&dialog);
    auto *controller = new QLineEdit(saved.value(u"controller").toString(),&dialog);
    auto *controllerConfirmed = new QCheckBox(Tr::tr("Controller matches this LSU generation"),&dialog);
    auto *orientationConfirmed = new QCheckBox(Tr::tr("Confirm cavity orientation against the mating face"),&dialog);
    auto *length = input(&dialog,saved.value(u"lengthMm").toDouble(),1);
    auto *kit = new QLineEdit(saved.value(u"kit").toString(),&dialog);
    auto *kitStyle = new QComboBox(&dialog);
    kitStyle->setAccessibleName(Tr::tr("Connector kit option"));
    auto *condition = new QLabel(&dialog);
    condition->setWordWrap(true);
    condition->setTextFormat(Qt::PlainText);
    auto *feed = new QComboBox(&dialog);
    auto *signalFeed = new QComboBox(&dialog);
    auto *mapping = new QTableWidget(0,2,&dialog);
    // The editable cells have their own focusable combo boxes. Avoid cycling between
    // the table and its first cell instead of reaching circuit confirmation.
    mapping->setTabKeyNavigation(false);
    mapping->setFocusPolicy(Qt::NoFocus);
    mapping->setAccessibleName(Tr::tr("Sensor terminal mapping"));
    mapping->setHorizontalHeaderLabels({Tr::tr("Sensor terminal"),Tr::tr("Harness cavity")});
    mapping->horizontalHeader()->setStretchLastSection(true);
    mapping->setMaximumHeight(135);
    form->addRow(Tr::tr("Harness choice"),interface);
    form->addRow(Tr::tr("Controller"),controller);
    form->addRow(controllerConfirmed);
    form->addRow(orientationConfirmed);
    form->addRow(Tr::tr("Selected lead length (mm)"),length);
    form->addRow(Tr::tr("Connector kit option"),kitStyle);
    form->addRow(Tr::tr("Matching kit order"),kit);
    form->addRow(condition);
    form->addRow(Tr::tr("Supply terminal"),feed);
    form->addRow(Tr::tr("Separate pull-up terminal"),signalFeed);
    form->addRow(mapping);
    auto *circuit = new QPushButton(Tr::tr("Supply and circuit confirmation…"), &dialog);
    form->addRow(circuit);
    QJsonObject confirmedBias = saved.value(u"bias").toObject();
    const auto reviewedRecord = [&] {
        return retain->isChecked() && browser->selectedId() == savedId ? snapshot : browser->record();
    };
    bool explicitReview = false;
    QObject::connect(circuit,&QPushButton::clicked,&dialog,[&] {
        QDialog review(&dialog);
        review.setWindowTitle(Tr::tr("Supply and circuit confirmation"));
        auto *fields = new QFormLayout(&review);
        BiasFields bias(fields);
        bias.restore(confirmedBias);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&review);
        fields->addRow(buttons);
        QObject::connect(buttons,&QDialogButtonBox::accepted,&review,&QDialog::accept);
        QObject::connect(buttons,&QDialogButtonBox::rejected,&review,&QDialog::reject);
        if (review.exec()!=QDialog::Accepted) return;
        const auto assessment = calc::sensorCurrent(reviewedRecord(),bias.value());
        if (assessment.blocked) {
            QMessageBox::warning(&dialog,Tr::tr("Review required"),assessment.notes.join(u'\n'));
            return;
        }
        confirmedBias = bias.json();
        explicitReview = true;
    });
    const auto invalidate = [&] { explicitReview = false; };
    QObject::connect(retain,&QCheckBox::toggled,&dialog,invalidate);
    QObject::connect(acceptRevision,&QCheckBox::toggled,&dialog,invalidate);
    QObject::connect(interface,&QComboBox::currentIndexChanged,&dialog,invalidate);
    QObject::connect(feed,&QComboBox::currentIndexChanged,&dialog,invalidate);
    QObject::connect(signalFeed,&QComboBox::currentIndexChanged,&dialog,invalidate);
    QObject::connect(kit,&QLineEdit::textChanged,&dialog,invalidate);
    QObject::connect(kitStyle,&QComboBox::currentIndexChanged,&dialog,invalidate);
    QObject::connect(interface,&QComboBox::currentIndexChanged,&dialog,[&] {
        const auto type = interface->currentData().toString();
        kit->setEnabled(type==u"kit");
        kitStyle->setEnabled(type==u"kit");
    });
    QObject::connect(controller,&QLineEdit::textChanged,&dialog,invalidate);
    QObject::connect(controller,&QLineEdit::textChanged,&dialog,[controllerConfirmed]{controllerConfirmed->setChecked(false);});
    QObject::connect(controllerConfirmed,&QCheckBox::toggled,&dialog,invalidate);
    QObject::connect(orientationConfirmed,&QCheckBox::toggled,&dialog,invalidate);
    QObject::connect(length,&QDoubleSpinBox::valueChanged,&dialog,invalidate);
    auto *settings = new QWidget(&dialog);
    settings->setLayout(form);
    auto *scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    scroll->setWidget(settings);
    QObject::connect(qApp,&QApplication::focusChanged,scroll,[scroll,settings,mapping](QWidget *,QWidget *focused) {
        if (!focused || !settings->isAncestorOf(focused)) return;
        for (int row = 0; row < mapping->rowCount(); ++row) {
            if (mapping->cellWidget(row,1) == focused)
                mapping->scrollToItem(mapping->item(row,0),QAbstractItemView::EnsureVisible);
        }
        scroll->ensureWidgetVisible(focused,8,8);
    });
    scroll->setMaximumHeight(300);
    layout->addWidget(scroll);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    const auto choose = [&](const QString &id) {
        const auto record = browser->record();
        const bool reviewing = changedSource && id == savedId && !incoming.isEmpty();
        acceptRevision->setVisible(reviewing);
        retain->setVisible(reviewing && canRetain);
        acceptRevision->setChecked(false);
        retain->setChecked(!stale && id == savedId && saved.contains(u"reviewedOverride"));
        confirmedBias = id == saved.value(u"id").toString() && calc::sensorConfigurationCurrent(model->harness(), original,&model->library())
            ? saved.value(u"bias").toObject() : QJsonObject{};
        explicitReview = false;
        const bool oxygen = record.contains(u"oxygen_type");
        interface->clear();
        if (oxygen) {
            interface->addItem(Tr::tr("Original calibrated connector"),u"calibrated"_s);
            interface->addItem(Tr::tr("Downstream adapter"),u"downstream"_s);
        } else {
            interface->addItem(Tr::tr("Flying leads"),u"leads"_s);
            interface->addItem(Tr::tr("Selected housing %1").arg(original.partNumber),u"housing"_s);
            interface->addItem(Tr::tr("Matching kit"),u"kit"_s);
        }
        controller->setEnabled(oxygen);
        controllerConfirmed->setVisible(oxygen);
        controllerConfirmed->setChecked(id==saved.value(u"id").toString() && saved.value(u"controllerConfirmed").toBool());
        orientationConfirmed->setChecked(id==saved.value(u"id").toString() && saved.value(u"orientationConfirmed").toBool());
        kitStyle->clear();
        const bool ldm = record.value(u"brand").toString() == u"Lowdoller Motorsports" && record.value(u"part").toString() == u"153299";
        if (ldm) {
            kitStyle->addItem(Tr::tr("Bosch EV1 with straight boot"),u"ev1-straight"_s);
            kitStyle->addItem(Tr::tr("Bosch EV1 with 90° boot"),u"ev1-90"_s);
        } else kitStyle->addItem(Tr::tr("Owner-confirmed kit"),u"owner"_s);
        kit->setEnabled(interface->currentData().toString()==u"kit");
        kitStyle->setEnabled(kit->isEnabled());
        kit->setPlaceholderText(ldm ? Tr::tr("Optional verified kit code") : Tr::tr("Enter exact kit order"));
        condition->setText(oxygen ? Tr::tr("Confirm LSU controller, length and adapter. Preserve the calibrated connector.")
            : Tr::tr("Check mate, orientation, terminal, seal and strain relief. A cavity assignment alone leaves these checks open."));
        const bool existing = id == saved.value(u"id").toString();
        if (existing) {
            interface->setCurrentIndex(std::max(0,interface->findData(saved.value(u"interface").toString())));
            kitStyle->setCurrentIndex(std::max(0,kitStyle->findData(saved.value(u"kitStyle").toString())));
        }
        else {
            kit->clear();
            controller->clear();
            length->setValue(record.value(u"wire_mm").toString().toDouble());
        }
        const auto pins = record.value(u"SensorTerminals").toArray();
        feed->clear();
        signalFeed->clear();
        signalFeed->addItem(Tr::tr("Unconfirmed"),QString());
        feed->addItem(Tr::tr("Unconfirmed"),QString());
        mapping->setRowCount(int(pins.size()));
        QWidget *previous = signalFeed;
        for (int i=0;i<pins.size();++i) {
            const auto pin = pins[i].toObject();
            const auto label = pin.value(u"terminal_or_wire").toString();
            const auto description = label + u" · "_s + pin.value(u"function").toString();
            mapping->setItem(i,0,new QTableWidgetItem(description));
            mapping->item(i,0)->setData(Qt::UserRole,label);
            mapping->item(i,0)->setFlags(Qt::ItemIsEnabled);
            auto *choice = new QComboBox(mapping);
            choice->setAccessibleName(Tr::tr("Harness cavity for %1").arg(description));
            choice->addItem(Tr::tr("Unassigned"),QString());
            for (const auto &cavity : original.pins)
                if (!cavity.isCavityPlug) choice->addItem(cavity.label,cavity.label);
            if (existing) choice->setCurrentIndex(std::max(0,choice->findData(saved.value(u"mapping").toObject().value(label).toString())));
            QObject::connect(choice,&QComboBox::currentIndexChanged,&dialog,invalidate);
            QObject::connect(choice,&QComboBox::currentIndexChanged,&dialog,[orientationConfirmed]{orientationConfirmed->setChecked(false);});
            mapping->setCellWidget(i,1,choice);
            QWidget::setTabOrder(previous,choice);
            previous = choice;
            feed->addItem(description,label);
            signalFeed->addItem(description,label);
        }
        QWidget::setTabOrder(previous,circuit);
        if (existing) {
            feed->setCurrentIndex(std::max(0,feed->findData(saved.value(u"feed").toString())));
            signalFeed->setCurrentIndex(std::max(0,signalFeed->findData(saved.value(u"signalFeed").toString())));
        }
    };
    QObject::connect(browser,&SensorBrowser::selected,&dialog,choose);
    const auto existingId=savedId;
    browser->select(existingId);
    choose(browser->selectedId());
    if (!existingId.isEmpty() && browser->selectedId()!=existingId) {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
        QObject::connect(browser,&SensorBrowser::selected,&dialog,[buttons](const QString &id){
            buttons->button(QDialogButtonBox::Ok)->setEnabled(!id.isEmpty());
        });
        auto *list=browser->findChild<QListWidget *>();
        QObject::connect(list,&QListWidget::itemClicked,&dialog,[buttons]{buttons->button(QDialogButtonBox::Ok)->setEnabled(true);});
    }
    if (changedSource && !incoming.isEmpty()) {
        const auto updateReview = [&] {
            buttons->button(QDialogButtonBox::Ok)->setEnabled(browser->selectedId() != savedId || acceptRevision->isChecked());
        };
        QObject::connect(acceptRevision,&QCheckBox::toggled,&dialog,updateReview);
        QObject::connect(browser,&SensorBrowser::selected,&dialog,updateReview);
        updateReview();
    }
    while (dialog.exec() == QDialog::Accepted) {
        if (changedSource && browser->selectedId() == savedId && !acceptRevision->isChecked()) return;
        const auto record = reviewedRecord();
        if (record.isEmpty()) return;
        const auto type = interface->currentData().toString();
        const auto *current = model->find<Connector>(connectorId);
        if (!current || *current!=original) return;
        QJsonObject assignments;
        QSet<QString> occupied;
        QStringList duplicateAssignments;
        const bool listedKit = kitStyle->currentData().toString().startsWith(u"ev1-");
        bool invalid = (type == u"kit" && kit->text().trimmed().isEmpty() && !listedKit)
            || (type == u"housing" && original.partNumber.isEmpty());
        for (int i=0;i<mapping->rowCount();++i) {
            const auto *choice = qobject_cast<QComboBox *>(mapping->cellWidget(i,1));
            const auto label = choice->currentData().toString();
            if (label.isEmpty()) continue;
            if (occupied.contains(label)) {
                invalid = true;
                duplicateAssignments << Tr::tr("Terminal %1 uses the already assigned cavity %2.")
                    .arg(mapping->item(i,0)->text(),label);
            }
            occupied.insert(label);
            assignments.insert(mapping->item(i,0)->data(Qt::UserRole).toString(),label);
        }
        if (explicitReview && confirmedBias.value(u"separateBias").toBool()) {
            const auto signal=signalFeed->currentData().toString();
            invalid |= signal.isEmpty() || !assignments.contains(signal) || signal==feed->currentData().toString()
                || confirmedBias.value(u"externalVoltage").toDouble()<=0
                || confirmedBias.value(u"externalMaximumVoltage").toDouble()<confirmedBias.value(u"externalVoltage").toDouble();
        }
        if (invalid) {
            QMessageBox::warning(&dialog,Tr::tr("Sensor properties"),
                Tr::tr("Check the selected order and assign each available cavity only once.")
                +u'\n'+duplicateAssignments.join(u'\n'));
            continue;
        }
        QJsonObject data{{u"id"_s, browser->selectedId()},{u"part"_s,record.value(u"part")},{u"brand"_s,record.value(u"brand")},
            {u"interface"_s,type},{u"mapping"_s,assignments},{u"feed"_s,feed->currentData().toString()},
            {u"signalFeed"_s,signalFeed->currentData().toString()},
            {u"controller"_s,controller->text().trimmed()},{u"lengthMm"_s,length->value()},
            {u"kit"_s,type == u"kit" ? kit->text().trimmed() : QString()},
            {u"kitStyle"_s,type == u"kit" ? kitStyle->currentData().toString() : QString()},
            {u"circuit"_s,QString::fromLatin1(calc::circuitFingerprint(model->harness(),connectorId))}};
        if (record.value(u"origin").toString()==u"user") {
            data[u"localRecord"]=record;
            if (retain->isChecked() && browser->selectedId() == savedId)
                data[u"reviewedOverride"]=calc::sensorRevision(incoming);
        }
        if (record.contains(u"oxygen_type")) data[u"controllerConfirmed"]=controllerConfirmed->isChecked();
        if (type==u"housing" || type==u"downstream") data[u"orientationConfirmed"]=orientationConfirmed->isChecked();
        if (explicitReview) data[u"bias"] = confirmedBias;
        else if (!stale && data.value(u"localRecord") == saved.value(u"localRecord")
            && data.value(u"reviewedOverride") == saved.value(u"reviewedOverride")
            && data.value(u"id") == saved.value(u"id") && data.value(u"mapping") == saved.value(u"mapping")
            && data.value(u"feed") == saved.value(u"feed") && data.value(u"signalFeed").toString()==saved.value(u"signalFeed").toString()
            && data.value(u"circuit") == saved.value(u"circuit")
            && data.value(u"interface") == saved.value(u"interface") && data.value(u"kit") == saved.value(u"kit")
            && data.value(u"orientationConfirmed") == saved.value(u"orientationConfirmed")
            && data.value(u"controllerConfirmed") == saved.value(u"controllerConfirmed")
            && data.value(u"kitStyle").toString() == saved.value(u"kitStyle").toString()
            && data.value(u"lengthMm") == saved.value(u"lengthMm") && data.value(u"controller") == saved.value(u"controller"))
            data[u"bias"] = saved.value(u"bias");
        auto replacement = original;
        if (changedSource && data.value(u"localRecord") != saved.value(u"localRecord")) {
            auto history = saved.value(u"previousRecords").toArray();
            if (!history.contains(snapshot)) history.append(snapshot);
            data[u"previousRecords"] = history;
        } else if (saved.contains(u"previousRecords")) data[u"previousRecords"] = saved.value(u"previousRecords");
        if (explicitReview && data.value(u"bias").toObject().value(u"confirmed").toBool())
            data[u"powerCircuit"] = QString::fromLatin1(calc::sensorPowerFingerprint(model->harness(),original.id));
        else if (data.value(u"bias").toObject().value(u"confirmed").toBool() && saved.contains(u"powerCircuit"))
            data[u"powerCircuit"] = saved.value(u"powerCircuit");
        replacement.extra[u"sensor151"] = data;
        const auto assessment=calc::sensorInterface(model->harness(),model->library(),replacement);
        if (assessment.state()==calc::CheckState::Fail) {
            QMessageBox::warning(&dialog,Tr::tr("Sensor properties"),assessment.description());
            continue;
        }
        if (replacement != original)
            document->undoStack()->push(new UpdateEntityCommand<Connector>(model,replacement,Tr::tr("Edit sensor properties")));
        return;
    }
}

} // namespace tbh::app
