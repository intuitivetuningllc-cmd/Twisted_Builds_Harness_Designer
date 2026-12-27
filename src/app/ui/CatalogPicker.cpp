// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/CatalogPicker.h"
#include "calc/PartFit.h"
#include "ui/ConnectorPreview.h"
#include "io/CatalogCsv.h"
#include "model/Library.h"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QTextBrowser>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>

namespace tbh::app {
namespace {
class Tr { Q_DECLARE_TR_FUNCTIONS(tbh::app::CatalogPicker) };
}

CatalogPicker::CatalogPicker(const QString &accessibleName, QWidget *parent)
    : QWidget(parent), m_search(new QLineEdit(this)), m_results(new QListWidget(this)), m_status(new QLabel(this))
{
    setAccessibleName(accessibleName);
    m_search->setAccessibleName(tr("Search catalog choices"));
    m_search->setPlaceholderText(tr("Search part number, custom name, maker, family or alias"));
    m_search->setClearButtonEnabled(true);
    m_results->setAccessibleName(tr("Catalog choice results"));
    m_results->setSelectionMode(QAbstractItemView::SingleSelection);
    m_results->setMinimumHeight(100);
    m_status->setAccessibleName(tr("Catalog choice status"));
    m_status->setWordWrap(true);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    layout->addWidget(m_search);
    layout->addWidget(m_results,1);
    layout->addWidget(m_status);
    m_search->installEventFilter(this);
    m_results->installEventFilter(this);
    connect(m_search,&QLineEdit::textChanged,this,&CatalogPicker::filter);
    connect(m_results,&QListWidget::itemClicked,this,&CatalogPicker::choose);
    connect(m_results,&QListWidget::itemActivated,this,&CatalogPicker::choose);
    connect(m_results,&QListWidget::currentItemChanged,this,&CatalogPicker::updateState);
}

void CatalogPicker::setChoices(std::vector<CatalogChoice> choices, const QString &initialId)
{
    m_choices = std::move(choices);
    m_chosenId.clear();
    // Reject duplicate stable IDs, rather than selecting the first by accident.
    QSet<QString> seen, duplicates;
    for (const auto &choice : m_choices) {
        if (seen.contains(choice.id)) duplicates.insert(choice.id);
        seen.insert(choice.id);
    }
    std::erase_if(m_choices,[&](const auto &choice) {return choice.id.isEmpty() || duplicates.contains(choice.id);});
    if (std::any_of(m_choices.begin(),m_choices.end(),[&](const auto &choice){return choice.id==initialId;}))
        m_chosenId=initialId;
    filter();
}

const CatalogChoice *CatalogPicker::chosen() const
{
    const auto at=std::find_if(m_choices.begin(),m_choices.end(),[&](const auto &choice){return choice.id==m_chosenId;});
    return at==m_choices.end()?nullptr:&*at;
}

bool CatalogPicker::canApply() const
{
    const auto *item=m_results->currentItem();
    return !m_chosenId.isEmpty() && item && item->data(Qt::UserRole).toString()==m_chosenId;
}

void CatalogPicker::filter()
{
    QToolTip::hideText();
    const auto previous = m_chosenId;
    std::vector<std::pair<int,size_t>> matched;
    for (size_t i=0;i<m_choices.size();++i)
        if (const auto score=io::catalog::searchRelevance(m_choices[i].record,m_search->text()))
            matched.emplace_back(*score,i);
    std::stable_sort(matched.begin(),matched.end(),[](const auto &a,const auto &b){return a.first<b.first;});
    {
        const QSignalBlocker blocker(m_results);
        m_results->clear();
        for (const auto &[score,index] : matched) {
            Q_UNUSED(score);
            const auto &choice=m_choices[index];
            const auto name = choice.record.value(u"userLabel").toString();
            const auto label = name.isEmpty() ? choice.label : tr("%1 — %2").arg(choice.label, name);
            auto *item=new QListWidgetItem(label,m_results);
            item->setData(Qt::UserRole,choice.id);
            item->setToolTip(label);
            if (choice.id==m_chosenId) m_results->setCurrentItem(item);
        }
        if (!canApply()) {
            m_chosenId.clear();
            m_results->setCurrentRow(-1);
        }
    }
    if (previous != m_chosenId) emit choiceChanged();
    updateState();
}

void CatalogPicker::choose(QListWidgetItem *item)
{
    if (!item) return;
    const QString id=item->data(Qt::UserRole).toString();
    if (id.isEmpty()) return;
    m_chosenId=id;
    m_results->setCurrentItem(item);
    emit choiceChanged();
    updateState();
}

void CatalogPicker::updateState()
{
    QString text=m_results->count()==0?tr("No matching choices. Clear or change the search."):
        tr("%1 matching choices. Click a row or highlight and press Enter to select.").arg(m_results->count());
    if (const auto *choice=chosen()) {
        text+=tr("\nSelected: %1").arg(m_results->currentItem() && canApply() ? m_results->currentItem()->text() : choice->label);
        if (!canApply()) text+=tr(" (highlight the selected row or choose a different part).");
    } else text+=tr("\nNo part selected.");
    m_status->setText(text);
    emit stateChanged();
}

bool CatalogPicker::eventFilter(QObject *object,QEvent *event)
{
    if (event->type()==QEvent::KeyPress) {
        auto *key=static_cast<QKeyEvent *>(event);
        if (key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter) {
            if (object==m_search) {
                // Enter in the query moves focus, not selection or dialog OK.
                m_results->setFocus();
                return true;
            }
            if (object==m_results) {choose(m_results->currentItem()); return true;}
        }
        if (object==m_results && key->key()==Qt::Key_Space) {
            choose(m_results->currentItem()); return true;
        }
    }
    return QWidget::eventFilter(object,event);
}

QString catalogChoiceLabel(const QJsonObject &record)
{
    return QStringLiteral("%1 — %2 — %3 — %4 (%5)").arg(record.value(u"manufacturer").toString(),
        catalogOrderingDisplay(record),record.value(u"family").toString(),record.value(u"description").toString(),record.value(u"type").toString());
}

QString catalogSourceLinks(const QJsonObject &record)
{
    QString html;
    QSet<QString> seen;
    const auto link=[&](const QString &url,const QString &caption){
        if (!isCatalogPublicLink(url)||seen.contains(url)) return;
        seen.insert(url);
        html+=QStringLiteral("<p><a href=\"%1\">%2</a></p>").arg(url.toHtmlEscaped(),caption.toHtmlEscaped());
    };
    link(record.value(u"productUrl").toString(),Tr::tr("Manufacturer product page"));
    link(record.value(u"datasheetUrl").toString(),Tr::tr("Datasheet"));
    for (const auto &value:record.value(u"sources").toArray()) {
        const auto source=value.toObject();
        const auto caption=source.value(u"title").toString(Tr::tr("Technical source"));
        link(source.value(u"currentUrl").toString(),caption);
        link(source.value(u"url").toString(),caption);
        for (const auto &url:source.value(u"alternateUrls").toArray()) link(url.toString(),Tr::tr("Alternate source"));
    }
    return html.isEmpty()?QStringLiteral("<p>%1</p>").arg(Tr::tr("No documentation link recorded.").toHtmlEscaped()):html;
}

std::optional<QString> chooseCatalogPart(QWidget *parent,const QString &title,const QString &prompt,
    const QString &pickerName,const QString &detailsName,std::vector<CatalogChoice> choices,
    const QString &initialId,const std::function<QString(const CatalogChoice &)> &details)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout=new QVBoxLayout(&dialog);
    auto *help=new QLabel(prompt,&dialog);
    help->setWordWrap(true);
    layout->addWidget(help);
    auto *picker=new CatalogPicker(pickerName,&dialog);
    layout->addWidget(picker,2);
    auto *info=new QTextBrowser(&dialog);
    info->setAccessibleName(detailsName);
    info->setOpenLinks(false);
    QObject::connect(info, &QTextBrowser::anchorClicked, &dialog, [&](const QUrl &url) {
        openCatalogPublicLink(url, &dialog);
    });
    layout->addWidget(info,1);
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Ok)->setAutoDefault(false);
    const auto refresh=[&]{
        const auto *choice=picker->chosen();
        info->setHtml(choice?details(*choice):Tr::tr("Choose an exact part. Nothing is assigned until OK."));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(picker->canApply());
    };
    QObject::connect(picker,&CatalogPicker::choiceChanged,&dialog,refresh);
    QObject::connect(picker,&CatalogPicker::stateChanged,&dialog,[&]{buttons->button(QDialogButtonBox::Ok)->setEnabled(picker->canApply());});
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{if(picker->canApply())dialog.accept();});
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    picker->setChoices(std::move(choices),initialId);
    refresh();
    dialog.resize(760,560);
    if(dialog.exec()!=QDialog::Accepted || !picker->canApply()) return {};
    return picker->chosenId();
}
std::optional<QString> chooseCrimpCandidate(QWidget *parent,const Library &library,
    const std::vector<const QJsonObject *> &parts,const std::vector<const Wire *> &wires,
    const QString &studSize,double currentA,const QString &initialRef,bool splice)
{
    const auto candidates=calc::crimpCandidates(parts,library,wires,studSize,currentA);
    std::vector<CatalogChoice> choices;
    QHash<QString,QString> descriptions;
    for(const auto &candidate:candidates){
        if(candidate.state==calc::CrimpCandidateState::Excluded)continue;
        const auto &part=*candidate.part;
        const auto ref=catalogReference(part);
        const QString status=candidate.state==calc::CrimpCandidateState::SuitableDimensions
            ? Tr::tr("Dimensional candidate") : Tr::tr("Needs application evidence");
        choices.push_back({ref,catalogChoiceLabel(part)+QStringLiteral(" - ")+status,part});
        QString text=Tr::tr("Combined conductor area %1 mm? (%2 CMA), %3 wire(s).")
            .arg(candidate.combinedAreaMm2,0,'f',3).arg(candidate.combinedCma,0,'f',0).arg(wires.size());
        for(const auto &reason:candidate.reasons)text+=QStringLiteral("<br>")+reason.toHtmlEscaped();
        descriptions[ref]=QStringLiteral("<p>")+text+QStringLiteral("</p>")+catalogSourceLinks(part);
    }
    return chooseCatalogPart(parent,splice?Tr::tr("Choose Splice from Catalog"):Tr::tr("Select Ring Terminal"),
        Tr::tr("Ranked against the actual conductors%1. %2 incompatible articles excluded. Confirm the application before crimping.")
            .arg(studSize.isEmpty()?QString():Tr::tr(" and stud %1").arg(studSize)).arg(candidates.size()-choices.size()),
        splice?Tr::tr("Splice catalog choices"):Tr::tr("Ring terminal catalog choices"),
        Tr::tr("Crimp fit and source evidence"),std::move(choices),initialRef,
        [&](const CatalogChoice &choice){return descriptions.value(choice.id);});
}
} // namespace tbh::app
