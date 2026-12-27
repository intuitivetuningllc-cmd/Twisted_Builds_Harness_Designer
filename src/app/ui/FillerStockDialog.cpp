// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/FillerStockDialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QSet>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace tbh::app {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(FillerStockDialog) };
using namespace Qt::StringLiterals;
constexpr auto profileKey="construction/preferredFillerStock";

QString field(const calc::FillerStock &stock,QStringView key)
{
    return stock.article.value(key).toString();
}
QString precise(double mm,Units units)
{
    return QString::number(mmToUnits(mm,units),'f',4)+u' '+unitsSymbol(units);
}
QString basis(const calc::FillerStock &stock)
{
    if(stock.article.contains(u"measuredSource"))return Tr::tr("Measured stock");
    if(stock.article.value(u"familyOdEstimate").toBool())return Tr::tr("Family estimate");
    const auto evidence=field(stock,u"odBasis");
    if(field(stock,u"verification")==u"source-backed" && !evidence.isEmpty()) {
        if(evidence.contains(u"distributor",Qt::CaseInsensitive))return Tr::tr("Distributor documented");
        if(evidence.contains(u"manufacturer",Qt::CaseInsensitive)||evidence.startsWith(u"TE "))
            return Tr::tr("Manufacturer documented");
        for(const auto &source:stock.article.value(u"sources").toArray()) {
            const auto record=source.toObject();
            if(record.value(u"authority").toString()==u"manufacturer")
                return Tr::tr("Manufacturer source");
        }
        return Tr::tr("Source-documented OD");
    }
    return Tr::tr("Catalog dimension - review");
}
QString designation(const calc::FillerStock &stock)
{
    return stock.article.value(u"orderingDesignation").toString(stock.partNumber);
}
bool editDetails(QWidget *parent,calc::FillerStock &stock,Units units)
{
    QDialog dialog(parent);dialog.setWindowTitle(Tr::tr("Stock dimensions and availability"));
    QFormLayout form(&dialog);
    const auto catalogOd=stock.article.value(u"insulatedOdMm").toDouble(stock.odMm);
    auto *source=new QLabel(field(stock,u"odBasis"),&dialog);source->setWordWrap(true);
    form.addRow(Tr::tr("Article"),new QLabel(designation(stock)+u" / "_s+stock.partNumber,&dialog));
    form.addRow(Tr::tr("Original insulated OD"),new QLabel(precise(catalogOd,units),&dialog));
    form.addRow(Tr::tr("Dimension evidence"),source);
    auto *measured=new QCheckBox(Tr::tr("Use measured stock OD"),&dialog);
    measured->setChecked(stock.article.contains(u"measuredSource"));form.addRow(measured);
    auto spin=[&](double value,double minimum,double maximum,int decimals){
        auto *box=new QDoubleSpinBox(&dialog);box->setDecimals(decimals);box->setRange(minimum,maximum);box->setValue(value);return box;
    };
    auto *od=spin(mmToUnits(stock.odMm,units),mmToUnits(.01,units),mmToUnits(100,units),6);
    od->setEnabled(measured->isChecked());form.addRow(Tr::tr("Measured OD (%1)").arg(unitsSymbol(units)),od);
    auto *measurement=new QLineEdit(field(stock,u"measuredSource"),&dialog);
    measurement->setEnabled(measured->isChecked());form.addRow(Tr::tr("Measurement reference"),measurement);
    QObject::connect(measured,&QCheckBox::toggled,od,&QWidget::setEnabled);
    QObject::connect(measured,&QCheckBox::toggled,measurement,&QWidget::setEnabled);
    auto *available=new QCheckBox(Tr::tr("Customer stock length known"),&dialog);
    available->setChecked(stock.availableMm.has_value());form.addRow(available);
    auto *length=spin(mmToUnits(stock.availableMm.value_or(0),units),0,mmToUnits(1e9,units),4);
    length->setEnabled(available->isChecked());form.addRow(Tr::tr("Available length (%1)").arg(unitsSymbol(units)),length);
    QObject::connect(available,&QCheckBox::toggled,length,&QWidget::setEnabled);
    auto *costKnown=new QCheckBox(Tr::tr("Cost known"),&dialog);costKnown->setChecked(stock.costPerMetre.has_value());form.addRow(costKnown);
    auto *cost=spin(stock.costPerMetre.value_or(0)*unitsToMm(1,units)/1000,0,1e6,6);
    cost->setEnabled(costKnown->isChecked());form.addRow(Tr::tr("Cost per %1").arg(unitsSymbol(units)),cost);
    QObject::connect(costKnown,&QCheckBox::toggled,cost,&QWidget::setEnabled);
    auto *trim=spin(mmToUnits(stock.trimMm,units),0,mmToUnits(1000,units),4);
    form.addRow(Tr::tr("End trim per end (%1)").arg(unitsSymbol(units)),trim);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    form.addRow(buttons);QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    const auto validate=[&]{buttons->button(QDialogButtonBox::Ok)->setEnabled(!measured->isChecked()||!measurement->text().trimmed().isEmpty());};
    QObject::connect(measurement,&QLineEdit::textChanged,&dialog,validate);
    QObject::connect(measured,&QCheckBox::toggled,&dialog,validate);validate();
    if(dialog.exec()!=QDialog::Accepted)return false;
    stock.odMm=measured->isChecked()?unitsToMm(od->value(),units):catalogOd;
    if(measured->isChecked())stock.article[u"measuredSource"_s]=measurement->text().trimmed();
    else stock.article.remove(u"measuredSource"_s);
    stock.availableMm=available->isChecked()?std::optional(unitsToMm(length->value(),units)):std::nullopt;
    stock.costPerMetre=costKnown->isChecked()?std::optional(cost->value()*1000/unitsToMm(1,units)):std::nullopt;
    stock.trimMm=unitsToMm(trim->value(),units);
    return true;
}

void savePreferred(const calc::ConstructionOptions &options)
{
    QJsonArray entries;
    for(const auto &stock:options.fillerStock)entries.append(calc::fillerStockJson(stock));
    const QJsonObject value{{u"stock"_s,entries},{u"mixed"_s,options.allowMixedFiller},{u"lock"_s,options.lockedFillerKey}};
    QSettings().setValue(QLatin1String(profileKey),QJsonDocument(value).toJson(QJsonDocument::Compact));
}
}

void loadPreferredFillerStock(calc::ConstructionOptions &options)
{
    const auto value=QJsonDocument::fromJson(QSettings().value(QLatin1String(profileKey)).toByteArray()).object();
    QSet<QString> seen;
    for(const auto &entry:value.value(u"stock").toArray()) {
        auto stock=calc::readFillerStock(entry.toObject());
        const auto key=calc::fillerStockKey(stock);
        if(stock.odMm>0 && !seen.contains(key)) {
            seen.insert(key);options.fillerStock.push_back(std::move(stock));
        }
    }
    options.allowMixedFiller=value.value(u"mixed").toBool(true);
    options.lockedFillerKey=value.value(u"lock").toString();
}

bool editFillerStock(QWidget *parent,const Library &library,Units units,calc::ConstructionOptions &options)
{
    const auto catalog=calc::catalogFillerStock(library);
    auto approved=options.fillerStock;
    QDialog dialog(parent);dialog.setWindowTitle(Tr::tr("Approve filler from wire library"));dialog.resize(1140,770);
    auto *layout=new QVBoxLayout(&dialog);
    auto *hint=new QLabel(Tr::tr("Select exact catalog wires to approve for filler. Customer inventory is entered separately. Enter stock lengths and measured dimensions for each approved article when known."),&dialog);
    hint->setWordWrap(true);layout->addWidget(hint);
    auto *filters=new QFormLayout;layout->addLayout(filters);
    auto *search=new QLineEdit(&dialog);search->setPlaceholderText(Tr::tr("Ordering designation, manufacturer part number or alias"));search->setAccessibleName(Tr::tr("Filler part number search"));filters->addRow(Tr::tr("Search part number"),search);
    auto combo=[&](const QString &label,QStringView key,const QString &all){
        auto *box=new QComboBox(&dialog);box->setAccessibleName(label);box->addItem(all,QString());
        QStringList choices;
        for(const auto &stock:catalog) {
            const auto value=field(stock,key);
            if(!value.isEmpty()&&!choices.contains(value))choices<<value;
        }
        choices.sort(Qt::CaseInsensitive);for(const auto &choice:choices)box->addItem(choice,choice);
        filters->addRow(label,box);return box;
    };
    auto *family=combo(Tr::tr("Wire family"),u"family",Tr::tr("All families"));
    auto *manufacturer=combo(Tr::tr("Manufacturer"),u"manufacturer",Tr::tr("All manufacturers"));
    auto *gauge=combo(Tr::tr("Wire gauge"),u"gauge",Tr::tr("Automatic"));
    auto *color=new QComboBox(&dialog);color->setAccessibleName(Tr::tr("Base color preference"));
    color->addItem(Tr::tr("White or black"),u"white black"_s);
    color->addItem(Tr::tr("Solid white"),u"white"_s);color->addItem(Tr::tr("Solid black"),u"black"_s);
    color->addItem(Tr::tr("Solid gray"),u"gray"_s);color->addItem(Tr::tr("Any approved solid color"),u"solid"_s);
    color->addItem(Tr::tr("Specific approved part numbers / any color"),QString());
    filters->addRow(Tr::tr("Base color preference"),color);
    auto *baseColor=combo(Tr::tr("Base color"),u"primaryColor",Tr::tr("Any base color"));
    auto *stripe=combo(Tr::tr("Stripe color"),u"stripeColor",Tr::tr("Any stripe"));
    stripe->insertItem(0,Tr::tr("None"),u"none"_s);stripe->setCurrentIndex(0);
    auto *results=new QTableWidget(&dialog);results->setAccessibleName(Tr::tr("Catalog filler matches"));
    results->setColumnCount(8);results->setHorizontalHeaderLabels({Tr::tr("Ordering designation"),Tr::tr("Manufacturer part number"),
        Tr::tr("Manufacturer"),Tr::tr("Gauge"),Tr::tr("Color / stripe"),Tr::tr("Insulation"),Tr::tr("Finished OD / tolerance"),Tr::tr("Evidence")});
    results->setSelectionBehavior(QAbstractItemView::SelectRows);results->setSelectionMode(QAbstractItemView::ExtendedSelection);
    results->setEditTriggers(QAbstractItemView::NoEditTriggers);results->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(results,2);
    auto *approve=new QPushButton(Tr::tr("Approve selected wire(s)"),&dialog);
    auto *approveAll=new QPushButton(Tr::tr("Approve all matching gauges"),&dialog);
    auto *approvalRow=new QHBoxLayout;approvalRow->addWidget(approve);approvalRow->addWidget(approveAll);approvalRow->addStretch();layout->addLayout(approvalRow);
    auto *table=new QTableWidget(&dialog);table->setAccessibleName(Tr::tr("Approved filler inventory"));
    table->setColumnCount(8);table->setHorizontalHeaderLabels({Tr::tr("Approved designation"),Tr::tr("Exact part number"),Tr::tr("Gauge"),Tr::tr("Insulated OD"),Tr::tr("OD evidence"),Tr::tr("Customer length"),Tr::tr("Trim each end"),Tr::tr("Cost per unit")});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(new QLabel(Tr::tr("Approved stock for this calculation"),&dialog));layout->addWidget(table,1);
    auto *edit=new QPushButton(Tr::tr("Edit selected stock details"),&dialog);
    auto *remove=new QPushButton(Tr::tr("Remove selected approval"),&dialog);
    auto *mixed=new QCheckBox(Tr::tr("Allow mixed gauges"),&dialog);mixed->setChecked(options.allowMixedFiller);
    auto *stockActions=new QHBoxLayout;stockActions->addWidget(edit);stockActions->addWidget(remove);stockActions->addWidget(mixed);layout->addLayout(stockActions);
    auto *lock=new QComboBox(&dialog);lock->setAccessibleName(Tr::tr("Lock filler part number"));
    auto *wider=new QCheckBox(Tr::tr("Compare additional matching catalog wires if approved stock cannot meet targets (requires approval)"),&dialog);
    wider->setChecked(!options.widerFillerStock.empty());
    auto *save=new QCheckBox(Tr::tr("Save these preferred approvals in my profile"),&dialog);
    auto *optionsForm=new QFormLayout;optionsForm->addRow(Tr::tr("Lock filler part number"),lock);optionsForm->addRow(wider);optionsForm->addRow(save);layout->addLayout(optionsForm);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    std::vector<size_t> matches;
    const auto updateResults=[&] {
        matches.clear();results->setRowCount(0);
        const auto query=search->text().trimmed();
        for(size_t i=0;i<catalog.size();++i) {
            const auto &stock=catalog[i];
            const bool exactQuery=!query.isEmpty() && (designation(stock).compare(query,Qt::CaseInsensitive)==0 ||
                stock.partNumber.compare(query,Qt::CaseInsensitive)==0);
            if(!query.isEmpty()) {
                QString searchable=designation(stock)+u' '+stock.partNumber+u' '+field(stock,u"manufacturer");
                for(const auto &alias:stock.article.value(u"aliases").toArray())searchable+=u' '+alias.toString();
                if(!searchable.contains(query,Qt::CaseInsensitive))continue;
            }
            if(!exactQuery && !family->currentData().toString().isEmpty()&&field(stock,u"family")!=family->currentData().toString())continue;
            if(!exactQuery && !manufacturer->currentData().toString().isEmpty()&&field(stock,u"manufacturer")!=manufacturer->currentData().toString())continue;
            if(!exactQuery && !gauge->currentData().toString().isEmpty()&&field(stock,u"gauge")!=gauge->currentData().toString())continue;
            const auto base=field(stock,u"primaryColor"),mark=field(stock,u"stripeColor"),preference=color->currentData().toString();
            if(!exactQuery && !baseColor->currentData().toString().isEmpty()&&baseColor->currentData().toString()!=base)continue;
            if(!exactQuery && !preference.isEmpty()&&(!mark.isEmpty()||(preference!=u"solid"&&!preference.split(u' ').contains(base))))continue;
            const auto stripeFilter=stripe->currentData().toString();
            if(!exactQuery && stripeFilter==u"none"&&!mark.isEmpty())continue;
            if(!exactQuery && !stripeFilter.isEmpty()&&stripeFilter!=u"none"&&stripeFilter!=mark)continue;
            const auto min=stock.article.value(u"insulatedOdMinMm"),max=stock.article.value(u"insulatedOdMaxMm");
            QString od=precise(stock.odMm,units);
            if(min.isDouble()&&max.isDouble())od+=u" ("_s+precise(min.toDouble(),units)+u" to "_s+precise(max.toDouble(),units)+u')';
            const QStringList values{designation(stock),stock.partNumber,field(stock,u"manufacturer"),field(stock,u"gauge"),
                base+(mark.isEmpty()?QString():u" / "_s+mark),stock.material,od,basis(stock)};
            matches.push_back(i);const int row=results->rowCount();results->insertRow(row);
            for(int c=0;c<values.size();++c) {
                auto *item=new QTableWidgetItem(values[c]);item->setToolTip(field(stock,u"odBasis"));results->setItem(row,c,item);
            }
        }
        approveAll->setEnabled(!matches.empty());
    };
    const auto updateApproved=[&] {
        const auto prior=lock->count()?lock->currentData().toString():options.lockedFillerKey;
        table->setRowCount(0);lock->clear();lock->addItem(Tr::tr("Automatic (approved stock)"),QString());
        for(const auto &stock:approved) {
            const QStringList values{designation(stock),stock.partNumber,field(stock,u"gauge"),precise(stock.odMm,units),stock.article.isEmpty()?Tr::tr("Manual entry"):basis(stock),
                stock.availableMm?precise(*stock.availableMm,units):Tr::tr("Unknown"),precise(stock.trimMm,units),
                stock.costPerMetre?QString::number(*stock.costPerMetre*unitsToMm(1,units)/1000,'f',6):Tr::tr("Unknown")};
            const int row=table->rowCount();table->insertRow(row);
            for(int c=0;c<values.size();++c)table->setItem(row,c,new QTableWidgetItem(values[c]));
            lock->addItem(designation(stock)+u" / "_s+stock.partNumber,calc::fillerStockKey(stock));
        }
        lock->setCurrentIndex(std::max(0,lock->findData(prior)));
    };
    const auto add=[&](const QList<int> &rows) {
        for(int row:rows) {
            const auto &stock=catalog[matches[size_t(row)]];
            auto existing=std::find_if(approved.begin(),approved.end(),[&](const auto &old){
                return calc::fillerStockKey(old)==calc::fillerStockKey(stock) ||
                    (old.article.isEmpty() && !old.partNumber.isEmpty() &&
                     (old.partNumber.compare(stock.partNumber,Qt::CaseInsensitive)==0 ||
                      old.partNumber.compare(designation(stock),Qt::CaseInsensitive)==0));
            });
            if(existing==approved.end())approved.push_back(stock);
            else if(existing->article.isEmpty()) {
                // Upgrade an explicitly reapproved legacy stock entry to the
                // exact catalog article while retaining its entered inventory.
                const auto legacy=*existing;
                *existing=stock;
                existing->availableMm=legacy.availableMm;existing->costPerMetre=legacy.costPerMetre;
                existing->trimMm=legacy.trimMm;
                if(legacy.odMm!=stock.odMm) {
                    existing->odMm=legacy.odMm;
                    existing->article[u"measuredSource"_s]=Tr::tr("Legacy manually entered OD; confirm stock measurement");
                }
            }
        }
        updateApproved();
    };
    QObject::connect(approve,&QPushButton::clicked,&dialog,[&]{
        QList<int> rows;for(const auto &index:results->selectionModel()->selectedRows())rows<<index.row();add(rows);
    });
    QObject::connect(approveAll,&QPushButton::clicked,&dialog,[&]{QList<int> rows;for(int i=0;i<results->rowCount();++i)rows<<i;add(rows);});
    QObject::connect(edit,&QPushButton::clicked,&dialog,[&]{const int row=table->currentRow();if(row>=0&&editDetails(&dialog,approved[size_t(row)],units))updateApproved();});
    QObject::connect(remove,&QPushButton::clicked,&dialog,[&]{const int row=table->currentRow();if(row>=0){approved.erase(approved.begin()+row);updateApproved();}});
    QObject::connect(search,&QLineEdit::textChanged,&dialog,updateResults);
    for(auto *box:{family,manufacturer,gauge,color,baseColor,stripe})QObject::connect(box,&QComboBox::currentIndexChanged,&dialog,updateResults);
    // Filter by a common family initially; the existing approvals are always visible.
    family->setCurrentIndex(std::max(0,family->findData(u"M22759/18"_s)));
    updateResults();updateApproved();
    if(dialog.exec()!=QDialog::Accepted)return false;
    options.fillerStock=std::move(approved);options.allowMixedFiller=mixed->isChecked();options.lockedFillerKey=lock->currentData().toString();
    options.widerFillerStock.clear();
    if(wider->isChecked())for(const auto index:matches) {
        const auto &stock=catalog[index];
        if(std::none_of(options.fillerStock.begin(),options.fillerStock.end(),[&](const auto &approvedStock){
            return calc::fillerStockKey(approvedStock)==calc::fillerStockKey(stock);
        }))options.widerFillerStock.push_back(stock);
    }
    if(save->isChecked())savePreferred(options);
    return true;
}
}
