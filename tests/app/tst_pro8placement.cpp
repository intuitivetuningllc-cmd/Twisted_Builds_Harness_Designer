// SPDX-License-Identifier: GPL-3.0-or-later
#include "../core/Pro8Reference.h"
#include "../core/SampleHarness.h"
#include "Autosave.h"
#include "Document.h"
#include "LibraryStore.h"
#include "SelectionModel.h"
#include "bom/Bom.h"
#include "commands/EntityCommands.h"
#include "io/TbhFile.h"
#include "model/DiagnosticCode.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicView.h"
#include "ui/MainWindow.h"
#include "ui/HelpDialog.h"
#include "ui/properties/ConnectorPanel.h"
#include "ui/theme/Theme.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCompleter>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
using namespace Qt::StringLiterals;
using namespace tbh;
using namespace tbh::app;
using namespace tbh::testing::pro8;

namespace {

constexpr auto groupLabel = u"ECUMaster EMU PRO 8 — Complete ECU (A+B+C)";

template<typename Widget>
Widget *accessible(QWidget &parent, QStringView name)
{
    for (auto *child : parent.findChildren<Widget *>()) {
        if (child->accessibleName() == name)
            return child;
    }
    return nullptr;
}

void search(QLineEdit *partNumber, const QString &query)
{
    partNumber->setFocus();
    partNumber->selectAll();
    QTest::keyClicks(partNumber, query);
}

QModelIndex result(QLineEdit *partNumber, const QString &text, int role = Qt::DisplayRole)
{
    const auto *model = partNumber->completer()->popup()->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        if (index.data(role).toString() == text)
            return index;
    }
    return {};
}

bool capture(QWidget &widget, const QString &name)
{
    const auto directory = qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR");
    return directory.isEmpty() || widget.grab().save(QDir(directory).filePath(name));
}

void choose(QLineEdit *partNumber, const QModelIndex &choice, QString button,
            const QString &review = {}, const QStringList &expected = {})
{
    QVERIFY(choice.isValid());
    auto *popup = partNumber->completer()->popup();
    QVERIFY(popup->isVisible());
    popup->scrollTo(choice);
    bool confirmed = false;
    bool reviewMatches = false;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &driver, [&] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box)
            return;
        reviewMatches = std::all_of(expected.begin(), expected.end(), [&](const QString &text) {
            return box->text().contains(text);
        }) && (review.isEmpty() || capture(*box, review));
        auto *accept = box->button(QMessageBox::Cancel);
        for (auto *candidate : box->buttons()) {
            if (candidate->text() == button)
                accept = candidate;
        }
        confirmed = accept && (button.isEmpty() || accept->text() == button);
        if (accept)
            accept->click();
        else
            box->reject();
    });
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &deadline, [] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    deadline.start(5000);
    driver.start(10);
    QTest::mouseClick(popup->viewport(), Qt::LeftButton, Qt::NoModifier, popup->visualRect(choice).center());
    QVERIFY(confirmed);
    QVERIFY(reviewMatches);
}

void verifyGroup(const Harness &harness, const QString &instanceId, bool expectEmptyCircuits)
{
    QVERIFY(!instanceId.isEmpty());
    QSet<QString> ids, pins, roles;
    int connectorCount = 0;
    for (const auto &c : harness.connectors) {
        if (!c.deviceMember || c.deviceMember->instanceId != instanceId)
            continue;
        ++connectorCount;
        const auto &member = *c.deviceMember;
        const auto expected = std::find_if(references.begin(), references.end(), [&](const auto &ref) {
            return ref.role == member.role;
        });
        QVERIFY(expected != references.end());
        QCOMPARE(c.partNumber, expected->partNumber.toString());
        QCOMPARE(c.manufacturer, u"TE Connectivity"_s);
        QCOMPARE(c.pins.size(), size_t(expected->count));
        QCOMPARE(member.definitionId, u"ecumaster.emu-pro-8"_s);
        QCOMPARE(member.definitionVersion, 1);
        QCOMPARE(member.sourceRevision, u"1.0"_s);
        QCOMPARE(member.sourceUrl, u"https://ecumaster.com/files/EMU_PRO/EMU_PRO_8_Pinout_v1.0.pdf"_s);
        QCOMPARE(member.functionPage, expected->page);
        QVERIFY(c.extra.value(u"cavityLabelsUnverified").toBool());
        ids.insert(c.id);
        roles.insert(member.role);
        const auto tokens = expected->signalsByPosition.toString().split(u' ');
        for (int row = 0; row < expected->count; ++row) {
            const auto &pin = c.pins[size_t(row)];
            QCOMPARE(pin.label, member.role + QString::number(row + 1));
            QCOMPARE(pin.baseFunction, expectedLabel(tokens[row]));
            if (expectEmptyCircuits)
                QVERIFY(pin.circuitText.isEmpty());
            pins.insert(pin.id);
        }
    }
    QCOMPARE(connectorCount, 3);
    QCOMPARE(ids.size(), 3);
    QCOMPARE(roles.size(), 3);
    QCOMPARE(pins.size(), 94);
}

void verifyBom(const HarnessModel &model, int copies)
{
    const auto bom = bom::buildBom(model.harness(), model.library());
    QCOMPARE(bom.parts.size(), size_t(3));
    for (const auto &ref : references) {
        const auto count = std::count_if(bom.parts.begin(), bom.parts.end(), [&](const auto &line) {
            return line.category == bom::PartCategory::Connector && line.partNumber == ref.partNumber
                && line.quantity == copies;
        });
        QCOMPARE(count, 1);
    }
}

} // namespace

class TestPro8Placement : public QObject
{
    Q_OBJECT

private slots:
    void customerWorkflow()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(QUuid::createUuid().toString(QUuid::WithoutBraces));
        QApplication::setApplicationDisplayName(u"Twisted Builds Harness Designer ("_s
            + QStringLiteral(TBH_PREVIEW_NAME) + u')');
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
        // Each run has a unique app name, so recovery cannot load a previous fixture.
        QVERIFY(QDir(Autosave::recoveryDirectory()).entryList(QDir::Files).isEmpty());
        const QDir output(qEnvironmentVariable("TBH_PRO8_EVIDENCE_DIR", directory.path()));
        QVERIFY(output.exists());

        Theme theme;
        MainWindow window(&theme);
        window.resize(1350, 950);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto *doc = window.findChild<Document *>();
        auto *view = window.findChild<SchematicView *>();
        auto *selection = window.findChild<SelectionModel *>();
        auto *panel = window.findChild<ConnectorPanel *>();
        auto *props = window.findChild<QDockWidget *>(u"propertiesDock"_s);
        auto *add = accessible<QToolButton>(window, u"Add Connector");
        if (!add) {
            for (auto *tool : window.findChildren<QToolButton *>()) {
                if (tool->defaultAction() && tool->defaultAction()->text() == u"Add Connector")
                    add = tool;
            }
        }
        QVERIFY(doc && view && selection && panel && props && add);
        const auto selectConnector = [&](const QString &id) {
            Selection selected;
            selected.connectors.insert(id);
            selection->setSelection(selected);
        };
        auto *partNumber = accessible<QLineEdit>(*panel, u"Connector part number");
        auto *table = accessible<QTableView>(*panel, u"Pins");
        QVERIFY(partNumber && table && partNumber->completer());
        auto *model = doc->model();
        auto *undo = doc->undoStack();
        const auto &h = model->harness();
        const auto grouped = output.filePath(u"Pro8_Grouped_Test.tbh"_s);
        QString error;
        QVERIFY2(doc->writeCopy(output.filePath(u"Pro8_Blank_Test.tbh"_s), &error), qPrintable(error));

        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(h.connectors.size(), size_t(1));
        const Connector anchor = h.connectors.front();
        const auto before = h.schematic.placements;
        props->show();
        search(partNumber, u"pro8"_s);
        QVERIFY(result(partNumber, QString(groupLabel)).isValid());
        QVERIFY(capture(window, u"01-search-pro8.png"_s));
        QVERIFY(capture(*partNumber->completer()->popup(), u"02-complete-ecu-result.png"_s));
        choose(partNumber, result(partNumber, QString(groupLabel)), {}, u"02-package-review.png"_s,
               {u"4-1437290-1 (34 positions)"_s, u"1473416-1 (26 positions)"_s, u"4-1437290-0 (34 positions)"_s});
        QCOMPARE(h.connectors, std::vector<Connector>{anchor});
        QVERIFY(h.schematic.placements == before);
        QCOMPARE(undo->count(), 1);

        for (const QString &alias : {u"pro8"_s, u"pro 8"_s, u"emu pro 8"_s, u"ecumaster pro8"_s,
                                    u"ecu master pro 8"_s, u"ECUMaster, pro8"_s}) {
            search(partNumber, alias);
            QVERIFY2(result(partNumber, QString(groupLabel)).isValid(), qPrintable(alias));
            QCOMPARE(h.connectors.size(), size_t(1));
            QTest::keyClick(partNumber, Qt::Key_Escape);
        }
        search(partNumber, u"pro8"_s);
        for (const auto &ref : references)
            QVERIFY(result(partNumber, ref.partNumber.toString(), Qt::UserRole).isValid());
        choose(partNumber, result(partNumber, QString(groupLabel)), u"Add package to Schematic"_s);
        QCOMPARE(undo->count(), 2);
        QCOMPARE(h.connectors.size(), size_t(3));
        QCOMPARE(h.connectors.front().id, anchor.id);
        QCOMPARE(h.connectors.front().pins.front().id, anchor.pins.front().id);
        QVERIFY(h.connectors.front().deviceMember);
        const auto firstInstance = h.connectors.front().deviceMember->instanceId;
        verifyGroup(h, firstInstance, true);
        QVERIFY(h.wires.empty());
        verifyBom(*model, 1);

        const auto placed = h.connectors;
        const auto positions = h.schematic.placements;
        QRectF groupBounds;
        for (size_t a = 0; a < placed.size(); ++a) {
            auto *item = view->schematicScene()->connectorItem(placed[a].id);
            QVERIFY(item && item->isVisible());
            groupBounds |= item->sceneBoundingRect();
            for (size_t b = 0; b < a; ++b) {
                const auto *other = view->schematicScene()->connectorItem(placed[b].id);
                QVERIFY(!item->sceneBoundingRect().intersects(other->sceneBoundingRect()));
            }
        }
        QTRY_COMPARE(partNumber->text(), u"4-1437290-1"_s);
        QVERIFY(view->viewport()->rect().contains(view->mapFromScene(groupBounds).boundingRect()));
        if (qEnvironmentVariableIsSet("TBH_PRO8_EVIDENCE_DIR")) {
            for (auto *action : window.findChildren<QAction *>()) {
                if (action->text() == u"&Highlight Related Items" && action->isChecked()) {
                    action->trigger();
                    break;
                }
            }
            props->hide();
            QCoreApplication::processEvents();
            view->fitInView(groupBounds.adjusted(-24, -24, 24, 24), Qt::KeepAspectRatio);
            QVERIFY(capture(window, u"03-three-connectors.png"_s));
            props->show();
        }
        undo->undo();
        QCOMPARE(h.connectors, std::vector<Connector>{anchor});
        QVERIFY(h.schematic.placements == before);
        undo->redo();
        QCOMPARE(h.connectors, placed);
        QVERIFY(h.schematic.placements == positions);
        model->setUserLibrary(libraryStore::defaultLibrary());
        QCOMPARE(h.connectors, placed);
        QCOMPARE(undo->count(), 2);

        window.resizeDocks({props}, {520}, Qt::Horizontal);
        auto *pins = table->model();
        const auto a2Base = pins->index(1, PinTableModel::BaseFunction);
        const auto a2Circuit = pins->index(1, PinTableModel::Circuit);
        QVERIFY(!table->isColumnHidden(PinTableModel::BaseFunction));
        QCOMPARE(pins->data(a2Base).toString(), u"Injector 1"_s);
        QVERIFY(!(pins->flags(a2Base) & Qt::ItemIsEditable));
        QVERIFY(!pins->setData(a2Base, u"Wrong"_s));
        QVERIFY(!pins->setData(pins->index(1, PinTableModel::Label), u"A200"_s));
        QVERIFY(!table->isColumnHidden(PinTableModel::Circuit));
        QVERIFY(!table->isColumnHidden(PinTableModel::Wired));
        QVERIFY(pins->data(pins->index(1, PinTableModel::Wired)).toString().isEmpty());
        QCoreApplication::processEvents();
        QVERIFY(capture(window, u"04-base-functions.png"_s));
        table->setCurrentIndex(a2Circuit);
        table->edit(a2Circuit);
        auto *editor = table->findChild<QLineEdit *>();
        QVERIFY(editor);
        QTest::keyClicks(editor, u"Cylinder 1 Injector"_s);
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_COMPARE(pins->data(a2Circuit).toString(), u"Cylinder 1 Injector"_s);
        QCOMPARE(pins->data(a2Base).toString(), u"Injector 1"_s);
        QVERIFY(capture(window, u"05-circuit-edited.png"_s));

        QVERIFY2(doc->saveAs(grouped, &error), qPrintable(error));
        const auto edited = h.connectors;
        model->setUserLibrary({});
        QVERIFY(window.openFile(grouped));
        QCOMPARE(h.connectors, edited);
        verifyGroup(h, firstInstance, false);
        selectConnector(anchor.id);
        view->focusDrawingPoint(view->schematicScene()->connectorItem(anchor.id)->sceneBoundingRect().center());
        QVERIFY(capture(window, u"06-reopened.png"_s));
        QCOMPARE(pins->data(pins->index(1, PinTableModel::Circuit)).toString(), u"Cylinder 1 Injector"_s);
        QCOMPARE(pins->data(pins->index(1, PinTableModel::BaseFunction)).toString(), u"Injector 1"_s);
        QVERIFY(partNumber->isReadOnly());
        verifyBom(*model, 1);

        QTest::mouseClick(add, Qt::LeftButton);
        const auto secondAnchor = *selection->selection().connectors.cbegin();
        search(partNumber, u"pro 8"_s);
        choose(partNumber, result(partNumber, QString(groupLabel)), u"Add package to Schematic"_s);
        QCOMPARE(h.connectors.size(), size_t(6));
        const auto *second = model->find<Connector>(secondAnchor);
        QVERIFY(second && second->deviceMember);
        const auto secondInstance = second->deviceMember->instanceId;
        QVERIFY(secondInstance != firstInstance);
        verifyGroup(h, secondInstance, true);
        verifyGroup(h, firstInstance, false);
        verifyBom(*model, 2);
        QSet<QString> allIds;
        for (const auto &c : h.connectors)
            allIds.insert(c.id);
        QCOMPARE(allIds.size(), 6);
        for (size_t a = 0; a < h.connectors.size(); ++a) {
            const auto *item = view->schematicScene()->connectorItem(h.connectors[a].id);
            QVERIFY(item);
            for (size_t b = 0; b < a; ++b) {
                const auto *other = view->schematicScene()->connectorItem(h.connectors[b].id);
                QVERIFY(other);
                QVERIFY(!item->sceneBoundingRect().intersects(other->sceneBoundingRect()));
            }
        }
        const auto dual = output.filePath(u"Pro8_Dual_ECU_Test.tbh"_s);
        QVERIFY2(doc->saveAs(dual, &error), qPrintable(error));
        const auto twoDevices = h.connectors;
        QVERIFY(window.openFile(dual));
        QCOMPARE(h.connectors, twoDevices);

        Harness illustrated = h;
        const auto &a = illustrated.connectors[0];
        const auto &b = illustrated.connectors[1];
        auto demo = testing::wire(u"picture-fixture-wire"_s, PinRef{a.id, a.pins[1].id}, PinRef{b.id, b.pins[1].id});
        demo.baseColor = u"RED"_s;
        demo.stripeColor = u"WHT"_s;
        illustrated.wires.push_back(demo);
        const auto partlyWired = output.filePath(u"Pro8_Partly_Wired_Test.tbh"_s);
        QVERIFY2(io::writeTbhFile(partlyWired, illustrated, &error), qPrintable(error));
        QVERIFY(window.openFile(partlyWired));
        const auto beforePictures = h;
        const int commandCount = undo->count();
        auto *problems = accessible<QListWidget>(window, u"Problems");
        QVERIFY(problems);
        const auto containsDiagnostic = [problems](const QString &prefix) {
            for (int row = 0; row < problems->count(); ++row)
                if (problems->item(row)->text().contains(prefix)) return true;
            return false;
        };
        QTRY_VERIFY(containsDiagnostic(u"[004]"_s) && containsDiagnostic(u"[001]"_s));
        auto *thumbnail = accessible<QLabel>(*panel, u"Physical connector preview");
        auto *openPicture = [&]() -> QPushButton * {
            for (auto *button : panel->findChildren<QPushButton *>())
                if (button->text().startsWith(u"Physical Face / Compatible Parts"_s)) return button;
            return nullptr;
        }();
        QVERIFY(thumbnail && openPicture);
        theme.setMode(Theme::Mode::Dark);
        for (size_t housing = 0; housing < h.connectors.size(); ++housing) {
            if (housing == references.size())
                theme.setMode(Theme::Mode::Light);
            const auto &connector = h.connectors[housing];
            const auto &ref = references[housing % references.size()];
            selectConnector(connector.id);
            QVERIFY(thumbnail->text().contains(u"show-face"_s));
            bool examined = false;
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                const auto close = qScopeGuard([&] { dialog->reject(); });
                auto *directions = accessible<QComboBox>(*dialog, u"PRO 8 view direction");
                auto *picture = accessible<QGraphicsView>(*dialog, u"PRO 8 connector pin picture");
                auto *pin = accessible<QComboBox>(*dialog, u"PRO 8 device pin");
                auto *details = accessible<QTextBrowser>(*dialog, u"PRO 8 selected pin details");
                QVERIFY(directions && picture && pin && details);
                QCOMPARE(directions->count(), 2);
                QCOMPARE(pin->count(), ref.count);
                const auto functions = ref.signalsByPosition.toString().split(u' ');
                QMap<QString, QPointF> positions;
                for (const auto *item : picture->scene()->items()) {
                    if (item->flags().testFlag(QGraphicsItem::ItemIsSelectable))
                        positions.insert(item->data(0).toString(), item->sceneBoundingRect().center());
                }
                QCOMPARE(positions.size(), ref.count);
                for (int i = 0; i < pin->count(); ++i) {
                    const auto id = connector.pins[size_t(i)].id;
                    QVERIFY(positions.contains(id));
                    const QPoint click = picture->mapFromScene(positions.value(id));
                    QVERIFY(picture->viewport()->rect().contains(click));
                    QTest::mouseClick(picture->viewport(), Qt::LeftButton, Qt::NoModifier, click);
                    QCOMPARE(pin->currentData().toString(), id);
                    QVERIFY(details->toPlainText().contains(expectedLabel(functions.at(i))));
                }
                pin->setCurrentIndex(0);
                QTest::keyClick(pin, Qt::Key_Down);
                QCOMPARE(pin->currentIndex(), 1);
                QVERIFY(details->toPlainText().contains(connector.deviceMember->instanceId));
                QVERIFY(details->toPlainText().contains(expectedLabel(functions.at(1))));
                if (housing == 0) {
                    auto *expand = accessible<QPushButton>(*dialog, u"Enlarge pinout…");
                    QVERIFY(expand);
                    bool enlarged = false;
                    QTimer::singleShot(0, dialog, [&] {
                        auto *full = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                        QVERIFY(full && full != dialog);
                        const auto closeFull = qScopeGuard([&] { full->reject(); });
                        enlarged = accessible<QGraphicsView>(*full, u"PRO 8 connector pin picture") == picture
                            && accessible<QComboBox>(*full, u"PRO 8 device pin") == pin;
                        QTest::keyClick(pin, Qt::Key_Down);
                    });
                    expand->click();
                    QVERIFY(enlarged);
                    QCOMPARE(accessible<QGraphicsView>(*dialog, u"PRO 8 connector pin picture"), picture);
                    QCOMPARE(pin->currentIndex(), 2);
                    QVERIFY(details->toPlainText().contains(expectedLabel(functions.at(2))));
                    pin->setCurrentIndex(1);
                }
                if (housing < 2) {
                    QVERIFY(details->toPlainText().contains(u"Wire color: Red"_s));
                    QVERIFY(details->toPlainText().contains(u"Tracer: White"_s));
                    bool red = false, white = false;
                    for (auto *item : picture->scene()->items()) {
                        if (const auto *path = qgraphicsitem_cast<QGraphicsPathItem *>(item)) {
                            red |= path->brush().color() == QColor(0xd6,0x27,0x28);
                            white |= path->pen().color() == QColor(0xf5,0xf5,0xf5);
                        }
                    }
                    QVERIFY(red && white);
                } else {
                    QVERIFY(details->toPlainText().contains(u"Wired to: None"_s));
                }
                if (housing < references.size())
                    QVERIFY(capture(*dialog, u"07-Pro8-%1-reference.png"_s.arg(ref.role)));
                if (directions->count() == 2) {
                    directions->setCurrentIndex(1);
                    QVERIFY(details->toPlainText().contains(u"Molded cavity 2"_s));
                    if (housing < references.size())
                        QVERIFY(capture(*dialog, u"08-Pro8-%1-wire-entry.png"_s.arg(ref.role)));
                }
                examined = true;
            });
            if (housing == 0)
                emit thumbnail->linkActivated(u"show-face"_s);
            else
                openPicture->click();
            QVERIFY(examined);
        }
        QCOMPARE(h, beforePictures);
        QCOMPARE(undo->count(), commandCount);
        theme.setMode(Theme::Mode::Light);

        for (const QString &entry : {u"Error Codes"_s, u"Best Workflow Practices"_s}) {
            auto *action = [&]() -> QAction * {
                for (auto *candidate : window.findChildren<QAction *>()) {
                    auto title = candidate->text();
                    if (title.remove(u'&') == entry) return candidate;
                }
                return nullptr;
            }();
            QVERIFY(action);
            bool tested = false;
            QTimer::singleShot(0, &window, [&] {
                auto *help = qobject_cast<HelpDialog *>(QApplication::activeModalWidget());
                QVERIFY(help);
                const auto close = qScopeGuard([&] { help->reject(); });
                auto *tabs = help->findChild<QTabWidget *>();
                QVERIFY(tabs);
                QCOMPARE(tabs->tabText(tabs->currentIndex()), entry);
                if (entry == u"Error Codes") {
                    auto *query = accessible<QLineEdit>(*help, u"Search error codes");
                    auto *results = accessible<QTableWidget>(*help, u"Error code results");
                    QVERIFY(query && results);
                    QCOMPARE(results->rowCount(), 610);
                    QSet<QString> indexedCodes;
                    for (int i = 0; i < results->rowCount(); ++i) {
                        QCOMPARE(results->item(i,0)->text().toInt(), i + 1);
                        indexedCodes.insert(results->item(i,0)->text());
                        const auto record = results->item(i,0)->data(Qt::UserRole).toJsonObject();
                        for (const auto field : {u"area", u"classification", u"message", u"explanation"})
                            QVERIFY(!record.value(field).toString().isEmpty());
                    }
                    QSet<QString> runtimeCodes;
                    for (const auto diagnostic : registeredDiagnosticCodes) {
                        const auto code = diagnosticNumber(diagnostic);
                        QVERIFY(!runtimeCodes.contains(code));
                        QVERIFY(indexedCodes.contains(code));
                        runtimeCodes.insert(code);
                    }
                    for (const QString &code : {u"004"_s,u"4"_s,u"#004"_s,u"107"_s,u"108"_s,u"373"_s,u"481"_s,u"595"_s,u"596"_s}) {
                        query->setText(code);
                        QCOMPARE(results->rowCount(), 1);
                        QCOMPARE(results->item(0,0)->text().toInt(), QString(code).remove(u'#').toInt());
                    }
                    query->setText(u"Locked"_s);
                    QVERIFY(results->rowCount() > 1);
                    query->setText(u"zzzz-unmatched"_s);
                    QCOMPARE(results->rowCount(), 0);
                    query->clear();
                    QCOMPARE(results->rowCount(), 610);
                    query->setText(u"107"_s);
                    const auto *details = accessible<QTextBrowser>(*help, u"Error code explanation and corrective steps");
                    QVERIFY(details);
                    QVERIFY(details->toPlainText().contains(u"Existing and Incoming values side by side"));
                    QVERIFY(capture(*help, u"09-help-error-codes.png"_s));
                } else {
                    auto *walkthrough = accessible<QTextBrowser>(*help, u"Best Workflow Practices walkthrough");
                    QVERIFY(walkthrough);
                    QCOMPARE(walkthrough->toHtml().count(u"<li"_s), 8);
                    QVERIFY(walkthrough->toPlainText().contains(u"Export Build Package"_s));
                    QVERIFY(capture(*help, u"10-help-best-workflow.png"_s));
                    emit walkthrough->anchorClicked(QUrl(u"help:481"_s));
                    QCOMPARE(tabs->tabText(tabs->currentIndex()), u"Error Codes"_s);
                    QCOMPARE(accessible<QLineEdit>(*help, u"Search error codes")->text(), u"481"_s);
                }
                tested = true;
            });
            action->trigger();
            QVERIFY(tested);
        }
        QCOMPARE(h, beforePictures);
        QCOMPARE(undo->count(), commandCount);

        // Reopen the same connector after changing its actual wire and changing
        // the theme. The picture must use the selected instance's live wire.
        Wire recolored = h.wires.front();
        recolored.baseColor = u"BLU"_s;
        recolored.stripeColor = u"YEL"_s;
        undo->push(new UpdateEntityCommand<Wire>(model, recolored, u"Change fixture wire colors"_s));
        theme.setMode(Theme::Mode::Dark);
        selectConnector(h.connectors.front().id);
        bool recolorVerified = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto *pin = accessible<QComboBox>(*dialog, u"PRO 8 device pin");
            auto *details = accessible<QTextBrowser>(*dialog, u"PRO 8 selected pin details");
            QVERIFY(pin && details);
            pin->setCurrentIndex(1);
            QVERIFY(details->toPlainText().contains(u"Wire color: Blue"_s));
            QVERIFY(details->toPlainText().contains(u"Tracer: Yellow"_s));
            QVERIFY(capture(*dialog, u"14-Pro8-A-dark-theme.png"_s));
            recolorVerified = true;
        });
        openPicture->click();
        QVERIFY(recolorVerified);
        QCOMPARE(undo->count(), commandCount + 1);
        undo->undo();
        QCOMPARE(h, beforePictures);
        theme.setMode(Theme::Mode::Light);

        Harness existing;
        auto first = testing::connector(u"Sensor"_s, 2);
        auto last = testing::connector(u"J51"_s, 1);
        first.label = u"Sensor"_s;
        first.pins.front().circuitText = u"Customer sensor circuit"_s;
        existing.connectors = {first, last};
        existing.wires = {testing::wire(u"demo-wire"_s, PinRef{first.id, first.pins.front().id},
                                        PinRef{last.id, last.pins.front().id})};
        existing.schematic.placements[first.id].position = QPointF(0, 0);
        existing.schematic.placements[last.id].position = QPointF(400, 0);
        const auto wired = output.filePath(u"Pro8_Existing_Wiring_Test.tbh"_s);
        QVERIFY2(io::writeTbhFile(wired, existing, &error), qPrintable(error));
        QVERIFY(window.openFile(wired));
        model->setUserLibrary(libraryStore::defaultLibrary());
        selectConnector(first.id);
        search(partNumber, u"pro8"_s);
        choose(partNumber, result(partNumber, QString(groupLabel)), u"Add package to Schematic"_s);
        QCOMPARE(h.connectors.size(), size_t(5));
        QCOMPARE(h.connectors[0], first);
        QCOMPARE(h.connectors[1], last);
        QCOMPARE(h.wires, existing.wires);
        QVERIFY(h.schematic.placements.at(first.id) == existing.schematic.placements.at(first.id));
        const auto groupWithWire = h.connectors;
        undo->undo();
        QCOMPARE(h.connectors, existing.connectors);
        QCOMPARE(h.wires, existing.wires);
        undo->redo();
        QCOMPARE(h.connectors, groupWithWire);
        QCOMPARE(h.wires, existing.wires);
        const auto wiredCopy = directory.filePath(u"wiring-reopen.tbh"_s);
        QVERIFY2(doc->saveAs(wiredCopy, &error), qPrintable(error));
        QVERIFY(window.openFile(wiredCopy));
        QCOMPARE(h.connectors, groupWithWire);
        QCOMPARE(h.wires, existing.wires);

        QTest::mouseClick(add, Qt::LeftButton);
        const auto standaloneId = *selection->selection().connectors.cbegin();
        search(partNumber, u"4-1437290-1"_s);
        QVERIFY(!result(partNumber, QString(groupLabel)).isValid());
        const auto housingChoice = result(partNumber, u"4-1437290-1"_s, Qt::UserRole);
        QVERIFY(housingChoice.isValid());
        auto *housingPopup = partNumber->completer()->popup();
        housingPopup->scrollTo(housingChoice);
        QTest::mouseClick(housingPopup->viewport(), Qt::LeftButton, Qt::NoModifier,
                         housingPopup->visualRect(housingChoice).center());
        const auto *standalone = model->find<Connector>(standaloneId);
        QVERIFY(standalone && !standalone->deviceMember);
        QCOMPARE(standalone->partNumber, u"4-1437290-1"_s);
        QCOMPARE(standalone->pins.size(), size_t(34));
        QVERIFY(std::all_of(standalone->pins.begin(), standalone->pins.end(), [](const Pin &pin) {
            return pin.baseFunction.isEmpty() && pin.circuitText.isEmpty();
        }));
        QCOMPARE(h.connectors.size(), size_t(6));
        QCOMPARE(h.wires, existing.wires);
    }
};

QTEST_MAIN(TestPro8Placement)
#include "tst_pro8placement.moc"
