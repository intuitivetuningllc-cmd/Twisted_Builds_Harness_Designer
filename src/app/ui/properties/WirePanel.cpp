// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/WirePanel.h"

#include "Document.h"
#include "commands/EditOps.h"
#include "commands/EntityCommands.h"
#include "model/Queries.h"
#include "model/Library.h"
#include "calc/Bundle.h"
#include "calc/CurrentReview.h"
#include "ui/CatalogPicker.h"
#include "ui/Format.h"
#include "ui/properties/PanelWidgets.h"

#include <QCoreApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <cmath>
#include <algorithm>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QJsonArray>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace tbh::app {
using namespace Qt::StringLiterals;

WirePanel::WirePanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_title(new QLabel(this))
    , m_name(new QLineEdit(this))
    , m_circuitId(new QLineEdit(this))
    , m_base(new WireColorCombo(false, this))
    , m_stripe(new WireColorCombo(true, this))
    , m_baseCustom(new QPushButton(tr("..."), this))
    , m_stripeCustom(new QPushButton(tr("..."), this))
    , m_gauge(new GaugeEditor(this))
    , m_wireType(new QComboBox(this))
    , m_partNumber(new QLineEdit(this))
    , m_article(new QComboBox(this))
    , m_articleStatus(new QLabel(this))
    , m_form(new QFormLayout)
    , m_outerDiameter(new QLabel(this))
    , m_length(new QLabel(this))
    , m_lengthDetail(new QLabel(this))
    , m_lengthOverride(new QLineEdit(this))
    , m_overrideUnits(new QLabel(this))
    , m_factory(new QCheckBox(tr("&Factory wire"), this))
    , m_twist(new QPushButton(tr("Twist Selected Wires"), this))
    , m_shield(new QPushButton(tr("Add Shield"), this))
    , m_twistShield(new QPushButton(tr("Twist and Shield"), this))
    , m_group(new QPushButton(tr("Make Cable Group"), this))
    , m_constructionStatus(new QLabel(this))
    , m_currentStatus(new QLabel(this))
{
    m_title->setWordWrap(true);
    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    for (QPushButton *button : {m_baseCustom, m_stripeCustom})
        button->setFixedWidth(32);
    m_baseCustom->setToolTip(tr("Pick a custom wire color"));
    m_baseCustom->setAccessibleName(tr("Pick a custom wire color"));
    m_stripeCustom->setToolTip(tr("Pick a custom stripe color"));
    m_stripeCustom->setAccessibleName(tr("Pick a custom stripe color"));
    m_base->setAccessibleName(tr("Wire color"));
    m_stripe->setAccessibleName(tr("Stripe color"));
    m_gauge->setAccessibleName(tr("Gauge"));
    m_wireType->setAccessibleName(tr("Wire type"));
    m_partNumber->setAccessibleName(tr("Part number"));
    m_partNumber->setReadOnly(true);
    m_article->setAccessibleName(tr("Wire article"));
    m_articleStatus->setWordWrap(true);
    m_lengthOverride->setAccessibleName(tr("Length override"));
    m_length->setAccessibleName(tr("Cut length"));
    m_lengthDetail->setAccessibleName(tr("How the cut length was calculated"));
    m_wireType->setToolTip(tr("Wire types and their outer diameters come from the parts library "
                              "(Edit > Parts Library)."));
    m_outerDiameter->setWordWrap(true);
    QFont lengthFont = m_length->font();
    lengthFont.setBold(true);
    m_length->setFont(lengthFont);
    m_length->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_lengthDetail->setWordWrap(true);
    m_lengthDetail->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont detailFont = m_lengthDetail->font();
    if (detailFont.pointSizeF() > 0)
        detailFont.setPointSizeF(detailFont.pointSizeF() * 0.9);
    else if (detailFont.pixelSize() > 0)
        detailFont.setPixelSize(std::max(1,qRound(detailFont.pixelSize() * 0.9)));
    m_lengthDetail->setFont(detailFont);
    auto *validator = new QDoubleValidator(0, 1e7, 3, this);
    validator->setNotation(QDoubleValidator::StandardNotation);
    m_lengthOverride->setValidator(validator);
    m_lengthOverride->setPlaceholderText(tr("none"));

    auto row = [this](QWidget *a, QWidget *b) {
        auto *layout = new QHBoxLayout;
        layout->addWidget(a, 1);
        layout->addWidget(b);
        return layout;
    };
    auto *form = m_form;
    form->addRow(m_title);
    form->addRow(tr("Circuit &ID:"), m_circuitId);
    form->addRow(tr("&Name:"), m_name);
    form->addRow(tr("Color:"), row(m_base, m_baseCustom));
    form->addRow(tr("Stripe:"), row(m_stripe, m_stripeCustom));
    form->addRow(tr("Gauge:"), m_gauge);
    form->addRow(tr("Wire &type:"), m_wireType);
    form->addRow(tr("Part number:"), m_partNumber);
    form->addRow(tr("Wire article:"), m_article);
    form->addRow(m_articleStatus);
    form->addRow(tr("Outer diameter:"), m_outerDiameter);
    auto *measuredOd = new QPushButton(tr("Wire construction measurements..."), this);
    m_form->addRow(measuredOd);
    connect(measuredOd,&QPushButton::clicked,this,[this] {
        const auto wires=selectedWires();
        if(wires.empty())return;
        QDialog dialog(this);dialog.setWindowTitle(tr("Wire construction measurements"));
        auto *form=new QFormLayout(&dialog);
        auto *od=new QDoubleSpinBox(&dialog);od->setRange(0,100);od->setDecimals(3);
        od->setValue(wires.front().extra.value(u"measuredOdMm").toDouble());
        auto *area = new QDoubleSpinBox(&dialog);
        area->setRange(0, 10000);
        area->setDecimals(4);
        area->setValue(wires.front().extra.value(u"measuredConductorAreaMm2").toDouble());
        form->addRow(tr("Actual conductor area (mm²), zero clears"), area);
        auto *source=new QLineEdit(wires.front().extra.value(u"odMeasurementSource").toString(),&dialog);
        form->addRow(tr("Actual insulated OD (mm), zero clears"),od);form->addRow(tr("Measurement source / date"),source);
        auto *material = new QLineEdit(wires.front().extra.value(u"conductorMaterial").toString(),&dialog);
        form->addRow(tr("Conductor base material (if known)"),material);
        auto *bend = new QDoubleSpinBox(&dialog);bend->setRange(0,10000);bend->setDecimals(2);
        bend->setValue(wires.front().extra.value(u"minimumBendRadiusMm").toDouble());
        auto *separation = new QCheckBox(tr("Requires separate circuit routing"),&dialog);
        separation->setChecked(wires.front().extra.value(u"constructionSeparationRequired").toBool());
        form->addRow(tr("Minimum bend radius (mm), zero clears"),bend);
        form->addRow(separation);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        form->addRow(buttons);connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()!=QDialog::Accepted || ((od->value()>0 || area->value()>0) && source->text().trimmed().isEmpty()))return;
        apply([&](Wire &wire){
            if (od->value() > 0) wire.extra[u"measuredOdMm"] = od->value();
            else wire.extra.remove(u"measuredOdMm");
            if (area->value() > 0) wire.extra[u"measuredConductorAreaMm2"] = area->value();
            else wire.extra.remove(u"measuredConductorAreaMm2");
            if (od->value() > 0 || area->value() > 0) wire.extra[u"odMeasurementSource"] = source->text().trimmed();
            else wire.extra.remove(u"odMeasurementSource");
            if (!material->text().trimmed().isEmpty()) wire.extra[u"conductorMaterial"]=material->text().trimmed();
            else wire.extra.remove(u"conductorMaterial");
            if (bend->value()>0) wire.extra[u"minimumBendRadiusMm"]=bend->value();
            else wire.extra.remove(u"minimumBendRadiusMm");
            if (separation->isChecked()) wire.extra[u"constructionSeparationRequired"]=true;
            else wire.extra.remove(u"constructionSeparationRequired");
        },tr("Set wire construction measurements"));
    });
    form->addRow(tr("Cut length:"), m_length);
    auto *loadButton = new QPushButton(tr("Circuit operating load…"), this);
    form->addRow(loadButton);
    m_currentStatus->setWordWrap(true);
    m_currentStatus->setTextFormat(Qt::PlainText);
    m_currentStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(m_currentStatus);
    connect(loadButton, &QPushButton::clicked, this, [this] {
        const auto wires = selectedWires();
        if (wires.size() != 1) return;
        const auto previous = wires.front().extra.value(u"electricalLoad").toObject();
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Circuit operating load"));
        dialog.resize(610,680);
        auto *layout = new QVBoxLayout(&dialog);
        auto *scroll = new QScrollArea(&dialog);
        scroll->setWidgetResizable(true);
        auto *panel = new QWidget(scroll);
        auto *form = new QFormLayout(panel);
        scroll->setWidget(panel);
        layout->addWidget(scroll);
        const std::vector<std::pair<QString, QString>> numbers{
            {u"count"_s, tr("Identical loads (default 1)")},
            {u"runningA"_s, tr("Continuous running (A)")}, {u"averageA"_s, tr("Measured or weighted average (A)")},
            {u"standbyA"_s, tr("Standby (A)")}, {u"startingA"_s, tr("Starting / stall (A)")},
            {u"startingDurationS"_s, tr("Starting duration (s)")}, {u"voltageV"_s, tr("Voltage (V)")},
            {u"dutyPercent"_s, tr("Duty (%)")}, {u"ambientC"_s, tr("Ambient (°C)")},
            {u"confirmedContactWidthMm"_s, tr("Confirmed contact width (mm)")},
            {u"wireLimitA"_s,tr("Wire limit (A)")},{u"contactLimitA"_s,tr("Contact limit (A)")},
            {u"thermalLimitA"_s,tr("Connector thermal limit (A)")},{u"feedLimitA"_s,tr("Feed limit (A)")},
            {u"driverLimitA"_s,tr("Driver limit (A)")},{u"fuseLimitA"_s,tr("Fuse continuous limit (A)")},
            {u"returnLimitA"_s,tr("Return limit (A)")},{u"loopResistanceOhm"_s,tr("Loop resistance (Ω)")},
            {u"maximumDropV"_s,tr("Maximum voltage drop (V)")},{u"pulsePeriodS"_s,tr("Pulse interval (s)")},
            {u"minimumPulseIntervalS"_s,tr("Minimum repetition interval (s)")} };
        std::vector<QLineEdit *> numberEdits;
        for (const auto &[key, label] : numbers) {
            auto *edit = new QLineEdit(&dialog);
            edit->setPlaceholderText(tr("Unknown"));
            if (previous.value(key).isDouble()) edit->setText(QString::number(previous.value(key).toDouble(), 'g', 12));
            auto *validator = new QDoubleValidator(key == u"ambientC" ? -273.15 : 0, key == u"dutyPercent" ? 100 : 1e6, 6, edit);
            if (key == u"count") {
                validator->setRange(1,1000000,0);
            }
            validator->setNotation(QDoubleValidator::StandardNotation);
            validator->setLocale(QLocale::c());
            edit->setValidator(validator);
            form->addRow(label, edit);
            numberEdits.push_back(edit);
        }
        const std::vector<std::pair<QString, QString>> texts{
            {u"protection"_s, tr("Protection / fuse")}, {u"operatingMode"_s, tr("Operating mode / firmware")},
            {u"contactConditionSource"_s, tr("Exact contact and conditions evidence")},
            {u"adjacentPairId"_s, tr("Confirmed adjacent pair identifier")},
            {u"physicalLoadId"_s, tr("Shared physical feed ID")},
            {u"currentSource"_s, tr("Load specification or measurement source")}};
        std::vector<QLineEdit *> textEdits;
        for (const auto &[key, label] : texts) {
            auto *edit = new QLineEdit(previous.value(key).toString(), &dialog);
            form->addRow(label, edit);
            textEdits.push_back(edit);
        }
        auto *role = new QComboBox(&dialog);
        role->addItem(tr("Supply or consumer"),QString());
        role->addItem(tr("Separate bias"),QStringLiteral("bias"));
        role->addItem(tr("Heater"),QStringLiteral("heater"));
        role->addItem(tr("Motor"),QStringLiteral("motor"));
        role->addItem(tr("Return"),QStringLiteral("return"));
        role->setCurrentIndex(std::max(0,role->findData(previous.value(u"role").toString())));
        form->addRow(tr("Circuit function"),role);
        auto *returnPath = new QComboBox(&dialog);
        returnPath->addItem(tr("Unassigned"),QString());
        for (const auto &wire : m_document->model()->harness().wires) {
            if (wire.id==wires.front().id || wire.extra.value(u"electricalLoad").toObject().value(u"role").toString()!=u"return") continue;
            returnPath->addItem(wire.circuitId.isEmpty() ? wire.id : wire.circuitId+u" · "_s+wire.id,wire.id);
        }
        const auto priorPath=previous.value(u"returnPathId").toString();
        if (!priorPath.isEmpty() && returnPath->findData(priorPath)<0)
            returnPath->addItem(tr("Missing return · %1").arg(priorPath),priorPath);
        returnPath->setCurrentIndex(std::max(0,returnPath->findData(priorPath)));
        form->addRow(tr("Shared return wire"),returnPath);
        auto *curve=new QLineEdit(&dialog);
        curve->setPlaceholderText(tr("seconds / amps, seconds / amps"));
        QStringList points;
        for (const auto &value : previous.value(u"fuseCurve").toArray()) {
            const auto row=value.toObject();
            points << QString::number(row.value(u"seconds").toDouble(),'g',15)+u'/' +QString::number(row.value(u"amps").toDouble(),'g',15);
        }
        curve->setText(points.join(u", "_s));
        curve->setToolTip(tr("Enter documented maximum pulse current at increasing durations. Include the source in Protection / fuse."));
        form->addRow(tr("Fuse pulse limits (s / A)"),curve);
        auto *ground = new QComboBox(&dialog);
        ground->addItems({tr("Unknown"),tr("Confirmed"),tr("Unconfirmed")});
        if (previous.value(u"returnConfirmed").isBool()) ground->setCurrentIndex(previous.value(u"returnConfirmed").toBool()?1:2);
        form->addRow(tr("Ground and return"),ground);
        auto *signal = new QCheckBox(tr("Signal only, exclude from supply totals"),&dialog);
        signal->setChecked(previous.value(u"signalOnly").toBool());
        form->addRow(signal);
        auto *note = new QLabel(tr("Enter current per load. Leave unknown values blank. Use a shared feed ID only for the same physical load. Confirm both contacts before entering an adjacent pair."), &dialog);
        note->setWordWrap(true);
        form->addRow(note);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        QJsonArray fuseCurve;
        while (true) {
            if (dialog.exec()!=QDialog::Accepted) return;
            fuseCurve={};
            double lastDuration=0, lastAmps=0;
            bool valid=true;
            if (!curve->text().trimmed().isEmpty()) {
                for (const auto &pair : curve->text().split(u',')) {
                    const auto point=pair.split(u'/');
                    const auto seconds=point.value(0).trimmed().toDouble();
                    const auto amps=point.value(1).trimmed().toDouble();
                    if (point.size()!=2 || !std::isfinite(seconds) || !std::isfinite(amps)
                        || seconds<=lastDuration || amps<=0 || (lastDuration>0 && amps>lastAmps)) {
                        valid=false;
                        break;
                    }
                    fuseCurve.append(QJsonObject{{u"seconds"_s,seconds},{u"amps"_s,amps}});
                    lastDuration=seconds;
                    lastAmps=amps;
                }
            }
            if (valid) break;
            QMessageBox::warning(&dialog,tr("Fuse pulse limits"),tr("Use positive seconds / amps pairs in increasing time order, with current constant or decreasing."));
        }
        QJsonObject load = previous;
        if (returnPath->currentIndex()>0 && role->currentData().toString()!=u"return")
            load[u"returnPathId"]=returnPath->currentData().toString();
        else load.remove(u"returnPathId");
        if (fuseCurve.isEmpty()) load.remove(u"fuseCurve");
        else load[u"fuseCurve"]=fuseCurve;
        if (role->currentIndex()>0) load[u"role"]=role->currentData().toString();
        else load.remove(u"role");
        if (ground->currentIndex()>0) load[u"returnConfirmed"]=ground->currentIndex()==1;
        else load.remove(u"returnConfirmed");
        if (signal->isChecked()) load[u"signalOnly"] = true;
        else load.remove(u"signalOnly");
        for (const auto &[key, label] : numbers) load.remove(key);
        for (const auto &[key, label] : texts) load.remove(key);
        for (size_t i = 0; i < numbers.size(); ++i) {
            if (numberEdits[i]->text().trimmed().isEmpty()) continue;
            bool ok = false;
            const auto value = QLocale::c().toDouble(numberEdits[i]->text(), &ok);
            if (!ok || !numberEdits[i]->hasAcceptableInput()) return;
            load[numbers[i].first] = value;
        }
        for (size_t i = 0; i < texts.size(); ++i)
            if (!textEdits[i]->text().trimmed().isEmpty()) load[texts[i].first] = textEdits[i]->text().trimmed();
        apply([&](Wire &wire) {
            if (load.isEmpty()) wire.extra.remove(u"electricalLoad");
            else wire.extra[u"electricalLoad"] = load;
        }, tr("Set circuit operating load"));
    });
    form->addRow(m_lengthDetail);
    form->addRow(tr("Length override:"), row(m_lengthOverride, m_overrideUnits));
    m_factory->setToolTip(tr("Part of the existing (factory) harness: drawn dashed, and left out of "
                             "the BOM, cut list and pinouts. Right-click a wire to cut it for an add-on."));
    form->addRow(m_factory);
    m_constructionStatus->setWordWrap(true);
    form->addRow(m_twist);
    form->addRow(m_shield);
    form->addRow(m_twistShield);
    form->addRow(m_group);
    form->addRow(m_constructionStatus);
    connect(m_twist, &QPushButton::clicked, this, [this] { emit cableConstructionRequested(true, false); });
    connect(m_shield, &QPushButton::clicked, this, [this] { emit cableConstructionRequested(false, true); });
    connect(m_twistShield, &QPushButton::clicked, this, [this] { emit cableConstructionRequested(true, true); });
    connect(m_group, &QPushButton::clicked, this, [this] { emit cableConstructionRequested(false, false); });

    m_endA = makeEndEditor(tr("End A"));
    m_endB = makeEndEditor(tr("End B"));

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_endA.box);
    layout->addWidget(m_endB.box);
    layout->addStretch();

    m_circuitId->setToolTip(tr("Unique circuit number for build prints. New wires are numbered "
                               "automatically; the Problems panel flags an ID used twice."));
    connect(m_circuitId, &QLineEdit::editingFinished, this, [this] {
        const QString id = m_circuitId->text().trimmed();
        apply([&](Wire &w) { w.circuitId = id; }, tr("Change circuit ID"));
    });
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        const QString name = m_name->text();
        apply([&](Wire &w) { w.name = name; }, tr("Rename wire"));
    });
    auto commitColor = [this](WireColorCombo *combo, bool stripe) {
        const auto value = combo->value();
        if (!value) {
            refresh(); // invalid or "(multiple)" left empty: restore
            return;
        }
        apply([&](Wire &w) {
            auto &current = stripe ? w.stripeColor : w.baseColor;
            if (current != *value) {
                current = *value;
                resolveWireArticle(m_document->model()->library(), w);
            }
        },
              stripe ? tr("Set stripe color") : tr("Set wire color"));
        rememberStyle();
    };
    for (auto [combo, stripe] : {std::pair{m_base, false}, std::pair{m_stripe, true}}) {
        connect(combo, &QComboBox::activated, this, [=] { commitColor(combo, stripe); });
        connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [=] { commitColor(combo, stripe); });
    }
    for (auto [button, combo, stripe] :
         {std::tuple{m_baseCustom, m_base, false}, std::tuple{m_stripeCustom, m_stripe, true}}) {
        connect(button, &QPushButton::clicked, this, [=, this] {
            const QColor color = QColorDialog::getColor(Qt::white, this, tr("Wire Color"));
            if (!color.isValid())
                return;
            combo->setValue(color.name());
            commitColor(combo, stripe);
        });
    }
    m_gauge->onCommit = [this] {
        const auto gauge = m_gauge->value();
        if (!gauge) {
            refresh();
            return;
        }
        apply([&](Wire &w) {
            if (w.gauge != *gauge) {
                w.gauge = *gauge;
                resolveWireArticle(m_document->model()->library(), w);
            }
        }, tr("Set gauge"));
        rememberStyle();
    };
    connect(m_wireType, &QComboBox::activated, this, [this] {
        const QVariant data = m_wireType->currentData();
        if (!data.isValid())
            return; // "(multiple)" placeholder
        const QString type = data.toString();
        const bool family = m_wireType->currentData(Qt::UserRole + 1).toBool();
        apply([&](Wire &w) {
            if (family) {
                w.extra[u"wireFamily"] = type;
                resolveWireArticle(m_document->model()->library(), w);
            } else {
                w.extra.remove(u"wireFamily");
                w.wireTypeId = type;
            }
        }, tr("Set wire type"));
        rememberStyle();
    });
    connect(m_article, &QComboBox::activated, this, [this] {
        const auto article = m_article->currentData().toString();
        apply([&](Wire &w) { w.wireTypeId = article; }, tr("Select wire article"));
        rememberStyle();
    });
    connect(m_lengthOverride, &QLineEdit::editingFinished, this, [this] {
        const QString text = m_lengthOverride->text().trimmed();
        std::optional<double> mm;
        if (!text.isEmpty())
            mm = unitsToMm(QLocale().toDouble(text), m_document->model()->harness().info.units);
        apply([&](Wire &w) { w.lengthOverrideMm = mm; }, tr("Set length override"));
    });

    connect(m_factory, &QCheckBox::clicked, this, [this](bool on) {
        apply([&](Wire &w) { w.factory = on; }, on ? tr("Mark as factory wire") : tr("Mark as add-on wire"));
    });

    HarnessModel *model = document->model();
    connect(model, &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &id) {
        if ((kind == EntityKind::Wire && m_ids.contains(id)) || kind == EntityKind::FreeEnd)
            refresh();
    });
    connect(model, &HarnessModel::infoChanged, this, &WirePanel::refresh);
    // Lengths depend on the layout and settings.
    connect(model, &HarnessModel::settingsChanged, this, &WirePanel::refresh);
    connect(model, &HarnessModel::libraryChanged, this, &WirePanel::refresh);
    for (auto signal : {&HarnessModel::entityAdded, &HarnessModel::entityChanged, &HarnessModel::entityRemoved})
        connect(model, signal, this, [this](EntityKind kind) {
            if (isVisible() && (kind == EntityKind::LayoutNode || kind == EntityKind::LayoutSegment))
                refresh();
        });
}

void WirePanel::refreshLength(const std::vector<Wire> &wires)
{
    const Harness &h = m_document->model()->harness();
    const calc::LayoutGraph graph(h);
    if (wires.size() == 1) {
        const WireLengthText text = describeWireLength(h, wires.front(), calc::wireLength(h, graph, wires.front(), &m_document->model()->library()));
        m_length->setText(text.headline);
        m_lengthDetail->setText(text.detail);
        return;
    }
    double total = 0;
    int unknown = 0;
    for (const Wire &w : wires) {
        const calc::WireLength l = calc::wireLength(h, graph, w, &m_document->model()->library());
        if (l.isKnown())
            total += l.cutMm;
        else
            ++unknown;
    }
    m_length->setText(tr("%1 total").arg(formatLength(total, h.info.units)));
    m_lengthDetail->setText(unknown ? tr("%n selected wire(s) not routed and not counted.", nullptr, unknown)
                                    : QString());
}

WirePanel::EndEditor WirePanel::makeEndEditor(const QString &title)
{
    EndEditor e;
    e.box = new QGroupBox(title, this);
    e.description = new QLabel(e.box);
    e.description->setWordWrap(true);
    e.freeEnd = new FreeEndEditor(m_document, e.box);
    auto *layout = new QVBoxLayout(e.box);
    layout->addWidget(e.description);
    layout->addWidget(e.freeEnd);
    return e;
}

std::vector<Wire> WirePanel::selectedWires() const
{
    std::vector<Wire> wires;
    for (const Wire &w : m_document->model()->harness().wires) {
        if (m_ids.contains(w.id))
            wires.push_back(w);
    }
    return wires;
}

void WirePanel::setWires(const QSet<QString> &ids)
{
    m_ids = ids;
    refresh();
}

void WirePanel::refresh()
{
    const std::vector<Wire> wires = selectedWires();
    if (wires.empty())
        return;
    const Harness &h = m_document->model()->harness();
    const Wire &first = wires.front();
    const bool single = wires.size() == 1;
    QStringList current;
    if (single) {
        for (const auto &finding : calc::reviewOperatingCurrent(h,&m_document->model()->library()))
            if (finding.wireId == first.id) current << finding.station + QStringLiteral(" · ") + finding.message + QStringLiteral(" · ") + finding.source;
    }
    m_currentStatus->setText(current.join(u'\n'));
    m_currentStatus->setVisible(!current.isEmpty());
    const auto error = cableSelectionError(h, std::vector<QString>(m_ids.begin(), m_ids.end()));
    m_twist->setVisible(!single);
    m_twistShield->setVisible(!single);
    m_shield->setText(single ? tr("Add Shield / Create Shielded Wire") : tr("Add Common Shield"));
    for (auto *button : {m_twist, m_shield, m_twistShield, m_group}) {
        button->setEnabled(error.isEmpty());
        button->setToolTip(error);
    }
    m_constructionStatus->setText(error);
    m_constructionStatus->setVisible(!error.isEmpty());
    auto same = [&](auto getter) {
        return std::all_of(wires.begin(), wires.end(), [&](const Wire &w) { return getter(w) == getter(first); });
    };

    const QSignalBlocker b0(m_circuitId);
    m_circuitId->setEnabled(single);
    m_circuitId->setText(single ? first.circuitId : QString());
    const QSignalBlocker b1(m_name), b2(m_base), b3(m_stripe), b4(m_wireType), b5(m_lengthOverride);
    m_title->setText(single ? describeWire(h, first) : tr("%n wires selected", nullptr, int(wires.size())));
    m_name->setEnabled(single);
    m_name->setText(single ? first.name : QString());

    if (same([](const Wire &w) { return w.baseColor; }))
        m_base->setValue(first.baseColor);
    else
        m_base->setMixed();
    if (same([](const Wire &w) { return w.stripeColor; }))
        m_stripe->setValue(first.stripeColor);
    else
        m_stripe->setMixed();
    if (same([](const Wire &w) { return w.gauge; }))
        m_gauge->setValue(first.gauge);
    else
        m_gauge->setMixed();
    const Library &library = m_document->model()->library();
    const auto selectedFamily = selectedWireFamily(library, first);
    const auto selectedType = selectedFamily.isEmpty() ? first.wireTypeId : selectedFamily;
    const bool mixedType = !same([&](const Wire &w) {
        const auto family = selectedWireFamily(library, w);
        return std::pair{family, family.isEmpty() ? w.wireTypeId : QString()};
    });
    m_wireType->clear();
    if (mixedType)
        m_wireType->addItem(tr("(multiple)")); // no data: not applicable
    m_wireType->addItem(tr("None"), QString());
    QSet<QString> families;
    for (const WireType &t : library.wireTypes) {
        const auto family = t.extra.value(u"wireFamily").toString();
        if (family.isEmpty())
            m_wireType->addItem(t.approximate ? tr("%1 (approx.)").arg(t.name) : t.name, t.id);
        else
            families.insert(family);
    }
    if (!selectedFamily.isEmpty())
        families.insert(selectedFamily);
    auto sortedFamilies = families.values();
    sortedFamilies.sort(Qt::CaseInsensitive);
    int typeIndex = m_wireType->findData(selectedType);
    for (const auto &family : sortedFamilies) {
        const int index = m_wireType->count();
        m_wireType->addItem(family, family);
        m_wireType->setItemData(index, true, Qt::UserRole + 1);
        if (family == selectedFamily)
            typeIndex = index;
    }
    if (!mixedType && selectedFamily.isEmpty() && !first.wireTypeId.isEmpty() && !library.wireType(first.wireTypeId)) {
        typeIndex = m_wireType->count();
        m_wireType->addItem(tr("%1 (not in library)").arg(first.wireTypeId), first.wireTypeId);
    }
    m_wireType->setCurrentIndex(mixedType ? 0 : std::max(0, typeIndex));
    m_partNumber->clear();
    m_article->clear();
    m_articleStatus->clear();
    m_form->setRowVisible(m_article, false);
    m_articleStatus->hide();

    if (single) {
        const calc::WireDiameter od = calc::wireOuterDiameter(library, first);
        const WireType *type = library.wireType(first.wireTypeId);
        if (type)
            m_partNumber->setText(type->extra.value(u"orderingDesignation").toString());
        if (!selectedFamily.isEmpty()) {
            const auto matches = matchingWireArticles(library, first);
            if (matches.size() > 1) {
                m_article->addItem(tr("Choose an exact article"), QString());
                for (const auto *match : matches)
                    m_article->addItem(match->name, match->id);
                m_article->setCurrentIndex(std::max(0, m_article->findData(first.wireTypeId)));
                m_form->setRowVisible(m_article, true);
            } else if (!type) {
                m_articleStatus->setText(tr("No exact listed combination for this family, gauge and colors."));
                m_articleStatus->show();
            }
        }
        const bool familyEstimate = type && type->extra.value(u"familyOdEstimate").toBool();
        QString text = type && !m_partNumber->text().isEmpty()
            ? tr("%1 mm (%2 in)").arg(QLocale().toString(od.odMm, 'g', 8),
                                     QLocale().toString(od.odMm / 25.4, 'f', 3))
            : formatLength(od.odMm, h.info.units);
        if (familyEstimate)
            text += QLatin1Char(' ') + tr("(family estimate)");
        else if (od.estimated)
            text += QLatin1Char(' ') + tr("(estimated from gauge)");
        else if (type && type->approximate)
            text += QLatin1Char(' ') + tr("(approximate library value)");
        m_outerDiameter->setText(text);
    } else {
        m_outerDiameter->setText(tr("(several wires)"));
    }

    const Units units = h.info.units;
    m_overrideUnits->setText(unitsSymbol(units));
    if (same([](const Wire &w) { return w.lengthOverrideMm; })) {
        m_lengthOverride->setText(first.lengthOverrideMm
                                      ? QLocale().toString(mmToUnits(*first.lengthOverrideMm, units), 'f', 2)
                                      : QString());
        m_lengthOverride->setPlaceholderText(tr("none"));
    } else {
        m_lengthOverride->clear();
        m_lengthOverride->setPlaceholderText(tr("(multiple)"));
    }

    {
        const QSignalBlocker block(m_factory);
        if (same([](const Wire &w) { return w.factory; })) {
            m_factory->setTristate(false);
            m_factory->setChecked(first.factory);
        } else {
            m_factory->setCheckState(Qt::PartiallyChecked);
        }
    }

    refreshLength(wires);

    m_endA.box->setVisible(single);
    m_endB.box->setVisible(single);
    if (single) {
        refreshEnd(m_endA, first, false);
        refreshEnd(m_endB, first, true);
    }
}

void WirePanel::refreshEnd(EndEditor &e, const Wire &wire, bool endB)
{
    const WireEnd &end = endB ? wire.endB : wire.endA;
    const auto *free = std::get_if<FreeEndRef>(&end);
    e.description->setText(describeWireEnd(m_document->model()->harness(), end));
    e.freeEnd->setVisible(free != nullptr);
    if (free)
        e.freeEnd->setFreeEnd(free->freeEndId);
}

void WirePanel::apply(const std::function<void(Wire &)> &change, const QString &undoText)
{
    std::vector<Wire> wires = selectedWires();
    for (Wire &w : wires)
        change(w);
    auto command = updateWires(m_document->model(), wires, undoText);
    if (command->childCount() > 0)
        m_document->undoStack()->push(command.release());
}

void WirePanel::rememberStyle()
{
    const std::vector<Wire> wires = selectedWires();
    if (wires.empty())
        return;
    const Wire &w = wires.front();
    m_document->setWireStyle({w.baseColor, w.stripeColor, w.gauge, w.wireTypeId,
                              selectedWireFamily(m_document->model()->library(), w)});
}

// ---- FreeEndEditor -----------------------------------------------------------------

namespace {

class SymbolTr
{
    Q_DECLARE_TR_FUNCTIONS(SchematicSymbol)
};

// The schematic symbol choices of a splice or free end.
QComboBox *symbolCombo(QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->addItem(SymbolTr::tr("None"), int(SchematicSymbol::None));
    combo->addItem(SymbolTr::tr("Ground"), int(SchematicSymbol::Ground));
    combo->addItem(SymbolTr::tr("Chassis ground"), int(SchematicSymbol::ChassisGround));
    combo->addItem(SymbolTr::tr("Power (label names the supply)"), int(SchematicSymbol::Power));
    combo->setToolTip(SymbolTr::tr("Drawn on the schematic so a ground or supply point stands out. "
                                   "The part itself does not change."));
    return combo;
}

} // namespace

FreeEndEditor::FreeEndEditor(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_kind(new QComboBox(this))
    , m_terminal(new QLineEdit(this))
    , m_catalogTerminal(new QPushButton(tr("Choose Ring Terminal from Catalog…"), this))
    , m_studSize(new QComboBox(this))
    , m_requiredCurrent(new QDoubleSpinBox(this))
    , m_label(new QLineEdit(this))
    , m_symbol(symbolCombo(this))
{
    m_kind->addItem(tr("Flying lead"), int(FreeEndKind::FlyingLead));
    m_kind->addItem(tr("Eyelet"), int(FreeEndKind::Eyelet));
    m_kind->addItem(tr("Ring terminal"), int(FreeEndKind::RingTerminal));
    m_kind->addItem(tr("Bare end"), int(FreeEndKind::Bare));
    m_kind->addItem(tr("Cut (wire cut here)"), int(FreeEndKind::Cut));
    auto *form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(tr("End type:"), m_kind);
    form->addRow(tr("Terminal P/N:"), m_terminal);
    m_studSize->setEditable(true);
    m_studSize->addItems({QString(),QStringLiteral("#6"),QStringLiteral("#8"),QStringLiteral("#10"),QStringLiteral("M4"),
        QStringLiteral("M5"),QStringLiteral("M6"),QStringLiteral("M8"),QStringLiteral("M10")});
    m_studSize->setAccessibleName(tr("Required stud size"));
    m_requiredCurrent->setRange(0,10000);
    m_requiredCurrent->setSuffix(tr(" A"));
    m_requiredCurrent->setSpecialValueText(tr("Unknown"));
    m_requiredCurrent->setAccessibleName(tr("Required terminal current"));
    form->addRow(tr("Stud size:"),m_studSize);
    form->addRow(tr("Current:"),m_requiredCurrent);
    form->addRow(m_catalogTerminal);
    connect(m_studSize,&QComboBox::activated,this,&FreeEndEditor::commit);
    connect(m_studSize->lineEdit(),&QLineEdit::editingFinished,this,&FreeEndEditor::commit);
    connect(m_requiredCurrent,&QDoubleSpinBox::editingFinished,this,&FreeEndEditor::commit);
    form->addRow(tr("Label:"), m_label);
    form->addRow(tr("Symbol:"), m_symbol);
    connect(m_kind, &QComboBox::activated, this, &FreeEndEditor::commit);
    connect(m_symbol, &QComboBox::activated, this, &FreeEndEditor::commit);
    connect(m_terminal, &QLineEdit::editingFinished, this, &FreeEndEditor::commit);
    connect(m_catalogTerminal, &QPushButton::clicked, this, &FreeEndEditor::chooseRingTerminal);
    connect(document->model(), &HarnessModel::libraryChanged, this, &FreeEndEditor::refresh);
    connect(m_label, &QLineEdit::editingFinished, this, &FreeEndEditor::commit);
    connect(document->model(), &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &id) {
        if (kind == EntityKind::FreeEnd && id == m_id)
            refresh();
    });
}

void FreeEndEditor::setFreeEnd(const QString &id)
{
    m_id = id;
    refresh();
}

void FreeEndEditor::refresh()
{
    const FreeEnd *f = m_document->model()->find<FreeEnd>(m_id);
    if (!f)
        return;
    const QSignalBlocker b1(m_kind), b2(m_terminal), b3(m_label), b4(m_symbol);
    m_kind->setCurrentIndex(m_kind->findData(int(f->kind)));
    m_terminal->setText(f->terminalPartNumber);
    const QSignalBlocker studBlock(m_studSize),currentBlock(m_requiredCurrent);
    m_studSize->setCurrentText(f->extra.value(u"studSize").toString());
    m_requiredCurrent->setValue(f->extra.value(u"requiredCurrentA").toDouble());
    const bool ring=f->kind==FreeEndKind::RingTerminal||f->kind==FreeEndKind::Eyelet;
    if(auto *form=qobject_cast<QFormLayout*>(layout())){
        form->setRowVisible(m_studSize,ring);
        form->setRowVisible(m_requiredCurrent,ring);
    }
    m_catalogTerminal->setVisible(f->kind == FreeEndKind::RingTerminal || f->kind == FreeEndKind::Eyelet);
    m_catalogTerminal->setEnabled(!catalogRingTerminals(m_document->model()->library()).empty());
    m_label->setText(f->label);
    m_symbol->setCurrentIndex(m_symbol->findData(int(f->symbol)));
}

void FreeEndEditor::commit()
{
    const FreeEnd *current = m_document->model()->find<FreeEnd>(m_id);
    if (!current)
        return;
    FreeEnd updated = *current;
    updated.kind = FreeEndKind(m_kind->currentData().toInt());
    updated.terminalPartNumber = m_terminal->text();
    if(m_studSize->currentText().trimmed().isEmpty())updated.extra.remove(u"studSize");
    else updated.extra[u"studSize"]=m_studSize->currentText().trimmed();
    if(m_requiredCurrent->value()>0)updated.extra[u"requiredCurrentA"]=m_requiredCurrent->value();
    else updated.extra.remove(u"requiredCurrentA");
    if (updated.terminalPartNumber != current->terminalPartNumber
        || (updated.kind != FreeEndKind::RingTerminal && updated.kind != FreeEndKind::Eyelet))
        updated.extra.remove(u"catalogRef");
    updated.label = m_label->text();
    updated.symbol = SchematicSymbol(m_symbol->currentData().toInt());
    if (auto command = updateFreeEnd(m_document->model(), updated, tr("Edit free end")))
        m_document->undoStack()->push(command.release());
}

void FreeEndEditor::chooseRingTerminal()
{
    auto *model = m_document->model();
    const FreeEnd *current = model->find<FreeEnd>(m_id);
    const auto choices = catalogRingTerminals(model->library());
    if (!current || choices.empty())
        return;
    const FreeEnd before=*current;
    std::vector<const Wire*> wires;
    const auto &h=model->harness();
    const auto ids=wiresOnFreeEnd(h,before.id);
    for(const auto &wire:h.wires)if(std::find(ids.begin(),ids.end(),wire.id)!=ids.end())wires.push_back(&wire);
    const auto chosen=chooseCrimpCandidate(this,model->library(),choices,wires,before.extra.value(u"studSize").toString(),
        before.extra.value(u"requiredCurrentA").toDouble(),before.extra.value(u"catalogRef").toString(),false);
    current=model->find<FreeEnd>(before.id);
    if(!chosen||!current||*current!=before)return;
    const auto *part=catalogPartByReference(model->library(),*chosen);
    if(!part)return;
    FreeEnd updated=before;
    updated.terminalPartNumber=part->value(u"partNumber").toString();
    updated.extra[u"catalogRef"]=*chosen;
    if (auto command = updateFreeEnd(model, updated, tr("Select catalog ring terminal")))
        m_document->undoStack()->push(command.release());
}

// ---- SplicePanel -------------------------------------------------------------------

SplicePanel::SplicePanel(Document *document, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_label(new QLineEdit(this))
    , m_partNumber(new QLineEdit(this))
    , m_catalog(new QPushButton(tr("Choose Splice from Catalog…"), this))
    , m_symbol(symbolCombo(this))
{
    auto *form = new QFormLayout(this);
    form->addRow(tr("&Label:"), m_label);
    form->addRow(tr("&Part number:"), m_partNumber);
    form->addRow(QString(), m_catalog);
    form->addRow(tr("S&ymbol:"), m_symbol);
    connect(m_symbol, &QComboBox::activated, this, &SplicePanel::commit);
    connect(m_label, &QLineEdit::editingFinished, this, &SplicePanel::commit);
    connect(m_partNumber, &QLineEdit::editingFinished, this, &SplicePanel::commit);
    connect(m_catalog, &QPushButton::clicked, this, &SplicePanel::chooseSplice);
    connect(document->model(), &HarnessModel::libraryChanged, this, &SplicePanel::refresh);
    connect(document->model(), &HarnessModel::entityChanged, this, [this](EntityKind kind, const QString &id) {
        if (kind == EntityKind::Splice && id == m_id)
            refresh();
    });
}

void SplicePanel::setSplice(const QString &id)
{
    m_id = id;
    refresh();
}

void SplicePanel::refresh()
{
    const Splice *s = m_document->model()->find<Splice>(m_id);
    if (!s)
        return;
    const QSignalBlocker b1(m_label), b2(m_partNumber), b3(m_symbol);
    m_label->setText(s->label);
    m_partNumber->setText(s->partNumber);
    m_catalog->setEnabled(!catalogSpliceParts(m_document->model()->library()).empty());
    m_symbol->setCurrentIndex(m_symbol->findData(int(s->symbol)));
}

void SplicePanel::commit()
{
    const Splice *current = m_document->model()->find<Splice>(m_id);
    if (!current)
        return;
    Splice updated = *current;
    updated.label = m_label->text();
    updated.partNumber = m_partNumber->text();
    if (updated.partNumber != current->partNumber)
        updated.extra.remove(u"catalogRef");
    updated.symbol = SchematicSymbol(m_symbol->currentData().toInt());
    if (updated != *current)
        m_document->undoStack()->push(
            new UpdateEntityCommand<Splice>(m_document->model(), updated, tr("Edit splice")));
}

void SplicePanel::chooseSplice()
{
    auto *model = m_document->model();
    const auto *splice = model->find<Splice>(m_id);
    if (!splice)
        return;
    const Splice before = *splice;
    const auto &h=model->harness();
    const auto ids=wiresOnSplice(h,before.id);
    std::vector<const Wire*> wires;
    for(const auto &wire:h.wires)if(std::find(ids.begin(),ids.end(),wire.id)!=ids.end())wires.push_back(&wire);
    const auto chosen=chooseCrimpCandidate(this,model->library(),catalogSpliceParts(model->library()),wires,{},
        before.extra.value(u"requiredCurrentA").toDouble(),before.extra.value(u"catalogRef").toString(),true);
    const auto *current = model->find<Splice>(before.id);
    if (!chosen || !current || *current != before)
        return;
    const auto *part = catalogPartByReference(model->library(), *chosen);
    if (!part)
        return;
    Splice updated = before;
    updated.partNumber = part->value(u"partNumber").toString();
    updated.extra[u"catalogRef"] = *chosen;
    if (updated != before)
        m_document->undoStack()->push(new UpdateEntityCommand<Splice>(model, updated, tr("Select catalog splice")));
}

} // namespace tbh::app
