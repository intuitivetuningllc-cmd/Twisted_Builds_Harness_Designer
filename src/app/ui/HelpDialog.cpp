// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/HelpDialog.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QFile>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QSet>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace tbh::app {

namespace {

QTextBrowser *page(const QString &html, QWidget *parent)
{
    auto *browser = new QTextBrowser(parent);
    browser->setOpenExternalLinks(false);
    browser->setHtml(html);
    return browser;
}

} // namespace

std::vector<HelpDialog::ShortcutEntry>
HelpDialog::collectShortcuts(QWidget *window, const std::vector<std::pair<QWidget *, QString>> &editors)
{
    std::vector<ShortcutEntry> entries;
    QSet<QString> seen;
    for (QAction *action : window->findChildren<QAction *>()) {
        if (action->shortcuts().isEmpty() || action->text().isEmpty())
            continue;
        QString where = tr("Anywhere");
        if (action->shortcutContext() == Qt::WidgetWithChildrenShortcut) {
            QStringList places;
            for (const auto &[editor, name] : editors) {
                if (editor->actions().contains(action))
                    places << name;
            }
            if (places.isEmpty())
                continue; // only reachable from a menu
            where = places.join(QStringLiteral(", "));
        }
        QStringList keys;
        for (const QKeySequence &key : action->shortcuts())
            keys << key.toString(QKeySequence::NativeText);
        QString text = action->text();
        text.remove(QLatin1Char('&'));
        text.remove(QStringLiteral("..."));
        const QString id = text + keys.join(QLatin1Char('|')) + where;
        if (seen.contains(id))
            continue;
        seen.insert(id);
        entries.push_back({text, keys.join(QStringLiteral(", ")), where});
    }
    // Keys the editors handle themselves (not actions).
    entries.push_back({tr("Next / previous item"), QStringLiteral("] / ["), tr("Schematic, Layout")});
    entries.push_back({tr("Nudge selection (10x with Shift)"), tr("Arrow keys"), tr("Schematic, Layout")});
    entries.push_back({tr("Cancel / clear selection"), tr("Esc"), tr("Schematic, Layout")});
    entries.push_back({tr("Edit next row / previous row"), tr("Enter / Shift+Enter"), tr("Pin text editor")});
    entries.push_back({tr("Edit next / previous cell"), tr("Tab / Shift+Tab"), tr("Pin text editor")});
    std::stable_sort(entries.begin(), entries.end(), [](const ShortcutEntry &a, const ShortcutEntry &b) {
        return a.where < b.where;
    });
    return entries;
}

HelpDialog::HelpDialog(const std::vector<ShortcutEntry> &shortcuts, Page start, QWidget *parent)
    : QDialog(parent)
    , m_tabs(new QTabWidget(this))
{
    setWindowTitle(tr("Help"));
    resize(760, 600);

    const QString gettingStarted = tr(
        "<h2>Getting started</h2>"
        "<ol>"
        "<li><b>Schematic tab.</b> Add connectors (<b>C</b>). Set the pin count with "
        "<b>&minus;</b>/<b>+</b> in the header or by typing it, and fill labels in bulk with "
        "<i>Pin labels...</i> in Properties. Double-click a pin to type its label or circuit.</li>"
        "<li><b>Draw wires</b> by dragging from a pin, or the short lead next to it, to another pin or a "
        "splice (<b>S</b> adds one), or to empty space for a flying lead. <b>F</b> adds a flying lead and "
        "<b>E</b> an eyelet: drag from the short lead on either side to a pin to wire it, and set the end "
        "type (ring terminal, bare end), label and terminal P/N in Properties. <b>G</b> adds a ground eyelet; "
        "any splice or free end can show a ground, chassis ground or power symbol (Symbol in Properties). "
        "A pin's circuit text is copied to an empty pin at the other end, through any splices, and "
        "renaming it renames the pins and wires there that still had the old text (clear a pin's text "
        "first to give it its own). Preferences can turn on suggestions while typing circuit text. "
        "Set color, stripe, gauge and wire type in Properties; select "
        "several wires to change them together. Drag a selected wire's end to move it, or drag the wire "
        "sideways to move its vertical run so parallel wires do not overlap.</li>"
        "<li><b>Wire without dragging.</b> In a connector's pin table, type where a pin goes in "
        "<i>Wired to</i> (e.g. <i>ECU : 12</i>, a splice or a flying lead; commas for several), or "
        "right-click a pin and choose <i>Connect Pin To...</i>. Select several cells to wire many pins "
        "at once. Every wire gets a unique <b>circuit ID</b> (C001, C002, ...), shown in Properties, "
        "the cut list and pinouts; the Problems panel flags an ID used twice.</li>"
        "<li><b>Fill many cells.</b> In the pin table, select several cells and type, paste (Ctrl+V) "
        "or press Delete to change them all; Ctrl+C copies them.</li>"
        "<li><b>Labels.</b> On the Layout tab, right-click a segment and choose <i>Add Label Here</i>, "
        "then type what is printed on it (double-click a label to change it later). Drag a label along "
        "its segment, or type its distance in Properties, where you also set its part number and an "
        "optional protective cover such as clear heat shrink with its length. The BOM counts labels "
        "and adds the cover length to the sleeving totals.</li>"
        "<li><b>Backshells and strain relief.</b> A connector's Properties take a backshell part "
        "number and a strain relief part number (e.g. the zip tie or clamp on the backshell). On the "
        "Layout tab, right-click a segment and choose <i>Add Zip Tie Here</i>, or right-click a branch "
        "point for <i>Add Zip Tie at Branch</i> (it goes on the trunk at the breakout). Each new label or "
        "tie starts with the last one's part number. All are counted in the BOM.</li>"
        "<li><b>Factory harness and add-ons.</b> To tap into or copy an existing (factory) harness, "
        "draw it, then tick <i>Factory</i> in Properties for its wires and connectors: they are drawn "
        "dashed and left out of the BOM, cut list and pinouts (add-on wires into a factory connector "
        "still count their terminals). Right-click a wire and choose <i>Cut Wire Here</i> to cut it in "
        "two; right-click a cut end and choose <i>Replace Cut with Splice</i>, drag the other piece's "
        "end onto the splice if it continues, and draw the add-on wires from the splice. When the wire "
        "is routed in the layout, <i>Cut Wire Here</i> asks how far along it the cut is; both cut ends "
        "go to that one point in the loom, labeled with its distance from the nearest factory connector "
        "(drag one cut end onto the other to join cut ends placed apart). A cut made before the wire "
        "was routed is placed like a splice: both cut ends go to one point; drag it onto the loom, or "
        "draw its branch from a connector and type the distance. In the layout the factory "
        "harness is faded (<i>View &gt; Show Factory Harness</i> hides it), and the build package "
        "prints the layout both with it and as the add-on only.</li>"
        "<li><b>Twisted and shielded cables.</b> Select two or more wires (any number), right-click "
        "and choose <i>Make Twisted / Shielded Cable</i>. Each wire keeps its own ends, so it still goes "
        "to any pin, splice, flying lead or eyelet. Where the wires leave a connector side by side, the "
        "schematic draws them twisting around each other in their own colors, however many there are, "
        "with a dashed outline for a shield; otherwise a small tag on each wire. In the layout the "
        "cable's wires twist around each other along the bundle. In the cable's Properties: twisted or not, one twist every (printed), built from "
        "loose wires or bought, part numbers and the jacket diameter. <i>Add Shield Wire</i> adds the "
        "shield as a dotted wire with a loose end at each end of the cable: drag each end onto a splice, "
        "an eyelet or a pin, e.g. splice the shield and run a ground wire from the splice to a ground "
        "eyelet; a loose (bare) end means trimmed back. A wire can be in several cables, such as two "
        "twisted pairs under one overall shield. Wires of a cable you twist yourself are longer by the "
        "twist take-up (harness settings, an approximate 5 % by default). A bought cable is one BOM line "
        "by length (its wires stay in the cut list for each breakout) and its jacket sets the bundle size; "
        "a built cable's shield is counted as braid. Delete on a cable only ungroups its wires. The "
        "Problems panel warns when a twisted cable's wires take different routes in the layout.</li>"
        "<li><b>Connector parts library.</b> <i>Edit &gt; Parts Library</i> holds connector housings and "
        "the terminals, seals and cavity plugs made for them (Deutsch DT/DTM/DTP, AMPSEAL and Molex CMC "
        "are included, marked <i>approx.</i>: check them against the manufacturer's drawings). Add your "
        "own there or with <i>Import Parts CSV...</i> (<i>Save CSV Template...</i> shows the columns). "
        "Pick a housing in a connector's <i>Part number</i> to fill its pins; the terminal, seal and plug "
        "cells then list the parts made for it first. The Problems panel warns when a terminal or seal "
        "does not take its wire's size or insulation diameter, or is not listed for the housing.</li>"
        "<li><b>Sheets.</b> A large schematic can be split into sheets, like pages: the tabs above the "
        "schematic switch sheets, <b>+</b> adds one, double-click renames, and right-click moves or "
        "deletes one (its items move to the sheet before it). Right-click items, or use <i>Arrange &gt; "
        "Move to Sheet</i>, to move them. One connector or splice can be on several sheets, e.g. the ECU "
        "on an injector sheet and a coil sheet: paste it onto another sheet, use <i>Place &gt; Add "
        "Existing Item to Sheet</i>, or <i>Arrange &gt; Also Show on Sheet</i>. It stays one item in "
        "the layout and BOM, each wire stays on the sheet it was drawn on, and Delete on a shared item "
        "only removes it from that sheet. A wire can be shown on several sheets too (copy it with "
        "its ends, or <i>Also Show on Sheet</i>), e.g. a power feed to a splice: still one wire to "
        "cut. A wire to another sheet ends in a tag naming the other end "
        "and its sheet; double-click the tag to go there. The PDF build package prints all sheets "
        "side by side, then one page per sheet.</li>"
        "<li><b>Layout tab.</b> Double-click each item under <i>Not in the layout yet</i> to place it (or press "
        "<b>Place All</b> to drop them all in, slightly offset), add "
        "branch points (<b>B</b>), and draw segments by dragging the short lead on the side of a point (or "
        "anywhere on it with the Segment tool, <b>W</b>). Type each branch "
        "length: the drawing does not need to be to scale. A splice lives inside the sleeving: place it, "
        "then drag it onto a bundle. The bundle is split there; double-click the splice to type its "
        "distance from one end, and the bundle keeps its total length.</li>"
        "<li><b>Both at once.</b> <i>View &gt; Split Schematic and Layout</i> (<b>Ctrl+\\</b>, or the "
        "<i>Split View</i> button by the tabs) shows the two editors together; <i>View &gt; Split "
        "Direction</i> picks side by side or stacked. Menu commands act on the editor you last clicked.</li>"
        "<li><b>Settings.</b> With nothing selected, Properties shows the harness settings: end "
        "allowances, service loop, twist take-up, rounding and waste factors.</li>"
        "<li><b>Check.</b> Select a wire to see its cut length and how it was calculated. Select anything "
        "to highlight what it connects to. The <i>Problems</i> panel lists unrouted wires.</li>"
        "<li><b>Sleeving.</b> Select a segment to see its bundle diameter and pick sleeving; the "
        "recommended size follows your wires.</li>"
        "<li><b>BOM tab.</b> Review wire, cut list, cables, sleeving and parts, add other items, and export "
        "CSV.</li>"
        "</ol>"
        "<p>Every change can be undone. Unsaved work is autosaved for recovery (see Preferences; the "
        "status bar shows when it last ran). After a crash, File &gt; Recover Unsaved Work opens it. Wire "
        "and sleeving sizes shipped with the app are approximate: check them in "
        "<i>Edit &gt; Parts Library</i>.</p>"
        "<p>This application makes no network connections.</p>");

    const QString mouse = tr(
        "<h2>Mouse</h2>"
        "<table cellpadding='4'>"
        "<tr><td><b>Wheel</b></td><td>Zoom around the pointer. Alt+wheel scrolls the pin rows of a scrolling "
        "connector. With <i>Scroll wheel pans</i> in Preferences, the wheel or "
        "two-finger scroll pans and Ctrl+wheel zooms</td></tr>"
        "<tr><td><b>Pinch</b></td><td>Zoom (touchpads that report pinch gestures, and touchscreens)</td></tr>"
        "<tr><td><b>Touchscreen</b></td><td>One finger works like the left button: tap to click, "
        "double tap to double-click, drag to drag. Two fingers pinch to zoom and move together to "
        "pan</td></tr>"
        "<tr><td><b>Middle drag</b></td><td>Pan. Preferences can add right drag (a right-click "
        "without moving still opens the menu) or Space + left drag</td></tr>"
        "<tr><td><b>Middle double-click</b></td><td>Fit the drawing in the current view</td></tr>"
        "<tr><td><b>Drag on empty space</b></td><td>Select with a rectangle</td></tr>"
        "<tr><td><b>Drag a connector header</b></td><td>Move it</td></tr>"
        "<tr><td><b>Drag from a pin row or its lead</b></td><td>Draw a wire (a splice's lead works "
        "too)</td></tr>"
        "<tr><td><b>Drag a layout point's lead</b></td><td>Draw a segment to another point, or to empty "
        "space for a new branch point</td></tr>"
        "<tr><td><b>Drop a branch point onto another point</b></td><td>Join the two points</td></tr>"
        "<tr><td><b>Drag a selected segment's middle handle</b></td><td>Curve the segment (drag back to "
        "straighten, or right-click &gt; Straighten Segment)</td></tr>"
        "<tr><td><b>Double-click a note</b></td><td>Edit its text (clear it to delete the note); "
        "notes work on the schematic and the layout (Place &gt; Add Note, N)</td></tr>"
        "<tr><td><b>Drag a selected wire's end</b></td><td>Move the end (the round handle) to another pin, "
        "splice, flying lead or eyelet, or to empty space for a new flying lead</td></tr>"
        "<tr><td><b>Drag an outline's edge</b></td><td>Move the outline and everything inside it "
        "(Place &gt; Add Outline, O, draws one around the selected items); drag its corner handle "
        "to resize it, double-click its title to rename it</td></tr>"
        "<tr><td><b>Drag a flying lead's or eyelet's lead</b></td><td>Draw a wire from it</td></tr>"
        "<tr><td><b>Click a pin row</b></td><td>Select that pin (highlights its wires)</td></tr>"
        "<tr><td><b>Double-click text</b></td><td>Edit it (pin label, circuit, connector name, wire "
        "name, segment length)</td></tr>"
        "<tr><td><b>Ctrl+click</b></td><td>Add to or remove from the selection</td></tr>"
        "</table>");

    auto *table = new QTableWidget(int(shortcuts.size()), 3, this);
    table->setHorizontalHeaderLabels({tr("Action"), tr("Keys"), tr("Where")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setAccessibleName(tr("Keyboard shortcuts"));
    for (int r = 0; r < int(shortcuts.size()); ++r) {
        table->setItem(r, 0, new QTableWidgetItem(shortcuts[size_t(r)].action));
        table->setItem(r, 1, new QTableWidgetItem(shortcuts[size_t(r)].keys));
        table->setItem(r, 2, new QTableWidgetItem(shortcuts[size_t(r)].where));
    }
    table->resizeColumnsToContents();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);

    m_tabs->addTab(page(gettingStarted, this), tr("Getting Started"));
    m_tabs->addTab(table, tr("Keyboard Shortcuts"));
    m_tabs->addTab(page(mouse, this), tr("Mouse"));

    auto *errors = new QWidget(this);
    auto *errorLayout = new QVBoxLayout(errors);
    auto *search = new QLineEdit(errors);
    search->setAccessibleName(tr("Search error codes"));
    search->setPlaceholderText(tr("Code or words, for example 004 or Locked"));
    search->setClearButtonEnabled(true);
    auto *searchLabel = new QLabel(tr("&Search error codes"), errors);
    searchLabel->setBuddy(search);
    errorLayout->addWidget(searchLabel);
    errorLayout->addWidget(search);
    auto *status = new QLabel(errors);
    errorLayout->addWidget(status);
    auto *results = new QTableWidget(0, 4, errors);
    results->setAccessibleName(tr("Error code results"));
    results->setHorizontalHeaderLabels({tr("Code"), tr("Classification"), tr("Area"), tr("Message")});
    results->setSelectionBehavior(QAbstractItemView::SelectRows);
    results->setSelectionMode(QAbstractItemView::SingleSelection);
    results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    results->verticalHeader()->hide();
    results->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    results->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    results->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    results->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    errorLayout->addWidget(results, 2);
    auto *explanation = page({}, errors);
    explanation->setAccessibleName(tr("Error code explanation and corrective steps"));
    errorLayout->addWidget(explanation, 1);

    std::vector<QJsonObject> entries;
    for (const auto *path : {":/help/CatalogReview1.22-message-reference.json",
                            ":/help/CatalogReview1.24-message-additions.json"}) {
        QFile file(QString::fromLatin1(path));
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const auto records = QJsonDocument::fromJson(file.readAll()).object().value(u"entries").toArray();
        for (const auto &record : records)
            entries.push_back(record.toObject());
    }
    std::sort(entries.begin(), entries.end(), [](const QJsonObject &a, const QJsonObject &b) {
        return a.value(u"code").toString().toInt() < b.value(u"code").toString().toInt();
    });
    connect(results, &QTableWidget::currentCellChanged, this, [results, explanation](int row) {
        if (row < 0 || !results->item(row, 0)) {
            explanation->clear();
            return;
        }
        const auto entry = results->item(row, 0)->data(Qt::UserRole).toJsonObject();
        const auto field = [&](QStringView name) { return entry.value(name).toString().toHtmlEscaped(); };
        QString guidance = field(u"explanation");
        guidance.replace(u'\n', QStringLiteral("<br>"));
        explanation->setHtml(QStringLiteral("<h3>%1 · %2</h3><p>%3 · %4</p><p>%5</p><p><b>%6</b><br>%7</p>")
            .arg(field(u"code"), field(u"area"), field(u"classification"), field(u"section"),
                 field(u"message"), tr("Meaning and what to check").toHtmlEscaped(), guidance));
    });
    const auto filter = [this, entries = std::move(entries), results, explanation, status](const QString &query) {
        static const QRegularExpression exact(QStringLiteral("^#?([0-9]+)$"));
        const auto number = exact.match(query.trimmed());
        const auto terms = query.simplified().split(u' ', Qt::SkipEmptyParts);
        results->setRowCount(0);
        explanation->clear();
        for (const auto &entry : entries) {
            const QString code = entry.value(u"code").toString();
            const QString classification = entry.value(u"classification").toString();
            const QString area = entry.value(u"area").toString();
            const QString message = entry.value(u"message").toString();
            const QString searchable = QStringList{code, classification, area, message,
                entry.value(u"explanation").toString(), entry.value(u"section").toString()}.join(u' ');
            if (number.hasMatch()) {
                bool valid = false;
                const int requested = number.captured(1).toInt(&valid);
                if (!valid || code.toInt() != requested)
                    continue;
            } else if (!std::all_of(terms.begin(), terms.end(), [&](const QString &term) {
                return searchable.contains(term, Qt::CaseInsensitive);
            })) {
                continue;
            }
            const int row = results->rowCount();
            results->insertRow(row);
            auto *item = new QTableWidgetItem(code);
            item->setData(Qt::UserRole, entry);
            results->setItem(row, 0, item);
            results->setItem(row, 1, new QTableWidgetItem(classification));
            results->setItem(row, 2, new QTableWidgetItem(area));
            results->setItem(row, 3, new QTableWidgetItem(message));
        }
        if (results->rowCount() > 0)
            results->setCurrentCell(0, 0);
        status->setText(entries.empty() ? tr("The bundled diagnostic index is unavailable.")
            : results->rowCount() == 0 ? tr("No error codes match your search.")
            : tr("%1 matching entries").arg(results->rowCount()));
    };
    connect(search, &QLineEdit::textChanged, this, filter);
    filter({});
    m_tabs->addTab(errors, tr("Error Codes"));

    auto *workflow = page(tr(
        "<h2>Best Workflow Practices</h2>"
        "<p>Follow these steps for a new harness. Start with two bench connectors and a single wire, then repeat the same checks as you expand the design.</p>"
        "<ol>"
        "<li><b>Create and save the project.</b> Use <i>File &gt; New</i>, then <i>File &gt; Save As</i>. "
        "Set <i>Edit &gt; Preferences &gt; Units for current harness</i>. With nothing selected, set end allowances, service loop, rounding and waste in Properties. "
        "Verify the units and saved filename. For <a href='help:490'>490</a> keep unsaved work open and check the destination.</li>"
        "<li><b>Review parts and pin references.</b> Use <i>Edit &gt; Parts Library &gt; Update Library &gt; Review All Missing Library Updates</i>. "
        "Read Existing and Incoming before opting into changes, then Apply and click OK to save. Choose the exact housing in <i>Schematic &gt; Properties &gt; Part number</i>, "
        "then select terminals, seals and plugs in the pin table. For an EMU PRO 8, choose the named complete ECU, then open <i>Physical Face / Compatible Parts</i>. "
        "Verify role, part number and viewing direction before using a molded position. See <a href='help:107'>107</a>, <a href='help:108'>108</a> and <a href='help:595'>595</a>.</li>"
        "<li><b>Wire the schematic.</b> Add connectors, splices and endpoints in <i>Place</i>. Drag from one pin to another and set color, tracer, gauge and wire type in Properties. "
        "Use the pin table's Circuit / User Label and Wired to columns. Select the conductors, right-click and choose <i>Make Twisted / Shielded Cable</i> when specified. "
        "Use <i>Add Shield Wire</i> in the cable's Properties when required. Verify endpoints and compare Base Functions and circuit labels. Review <a href='help:005'>005</a> for reused circuit IDs.</li>"
        "<li><b>Build the physical routes.</b> In Layout, place connectors and endpoints under <i>Not in the layout yet</i>. Add branch points and draw segments. "
        "Enter actual branch lengths in Properties. Select each wire and verify its path and calculated cut length. Fix missing endpoint placements or disconnected branches before continuing. "
        "See <a href='help:001'>001</a> and <a href='help:004'>004</a>.</li>"
        "<li><b>Specify protection.</b> In Layout, select a branch and open <i>Manage Layers…</i>. Choose sleeving, verify the order and coverage, and add tape or installed lacing if used. "
        "A material left off adds no build; an installed layer with missing dimensions leaves fit unresolved. Measure the peak or add documented dimensions before trusting a recommendation. "
        "Check the bundle and sizing again after moving or removing a layer. See <a href='help:373'>373</a> before unlocking a reviewed assignment.</li>"
        "<li><b>Place labels and clear covers.</b> Right-click the branch and choose <i>Add Label Here</i>. Choose stock and enter the text or a measured length, then open the clear cover review. "
        "Compare the label and cover lengths, installed diameter and axial clearance. Missing fit inputs require measurements. "
        "<a href='help:481'>481</a> means that the recommendation is already applied. Review installation on the exact assembly before marking it approved.</li>"
        "<li><b>Review problems and quantities.</b> Follow Problems to the affected item and use <i>Help &gt; Error Codes</i> for any numbered messages. "
        "Check the BOM's Parts, wire and cut list quantities and the connector termination assignments. For the bench example, verify two housings and one routed wire before export. "
        "For <a href='help:006'>006</a>, enter the missing length in the affected branch's Properties and regenerate the cut list.</li>"
        "<li><b>Save a revision and check the export.</b> Use <i>File &gt; Save As</i> for the checked revision, reopen it, and verify the drawings, assigned parts and changed labels. "
        "Use <i>File &gt; Export Build Package (PDF)</i>. Open the PDF and inspect page size, layout, schematic, cut list and pinouts. "
        "For <a href='help:594'>594</a> check the export message and destination before retrying.</li>"
        "</ol>"), this);
    workflow->setAccessibleName(tr("Best Workflow Practices walkthrough"));
    workflow->setOpenLinks(false);
    connect(workflow, &QTextBrowser::anchorClicked, this, [this, search](const QUrl &link) {
        if (link.scheme() != QStringLiteral("help"))
            return;
        m_tabs->setCurrentIndex(int(Page::ErrorCodes));
        search->setText(link.path());
    });
    m_tabs->addTab(workflow, tr("Best Workflow Practices"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [search](int index) {
        if (index == int(Page::ErrorCodes))
            search->setFocus(Qt::TabFocusReason);
    });
    m_tabs->setCurrentIndex(int(start));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_tabs, 1);
    layout->addWidget(buttons);
}

} // namespace tbh::app
