// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, see
// <https://www.gnu.org/licenses/>.

/** \file AnalyzeDialog.cpp */

#include "AnalyzeDialog.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QScrollArea>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include "drill.h"
#include "gerber.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
using enum gerbv_layertype_t;


namespace {

QString errorTypeString(gerbv_message_type_t type)
{
    switch (type) {
    case GERBV_MESSAGE_FATAL:
        return QStringLiteral("FATAL");
    case GERBV_MESSAGE_ERROR:
        return QStringLiteral("ERROR");
    case GERBV_MESSAGE_WARNING:
        return QStringLiteral("Warning");
    case GERBV_MESSAGE_NOTE:
        return QStringLiteral("Note");
    default:
        return QStringLiteral("Unknown");
    }
}

QTableWidget *makeTable(const QStringList &headers)
{
    auto *table = new QTableWidget(0, headers.size());
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionsClickable(true);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->setVisible(false);
    return table;
}

// A cell that displays fixed text but sorts numerically. Used for columns
// holding doubles (e.g. drill diameters, aperture parameters): a
// QVariant(double) in the DisplayRole would render through
// QVariant::toString(), which uses a higher precision than QString::number()
// and could change the displayed digits, so the DisplayRole keeps the
// original string instead. The virtual operator<() below — the comparator
// QTableWidget's sorting calls — then compares the stored values.
class NumericItem : public QTableWidgetItem
{
public:
    NumericItem(const QString &text, double value)
        : QTableWidgetItem(text), value(value)
    {
    }

    bool operator<(const QTableWidgetItem &other) const override
    {
        return value < numericValueOf(other);
    }

private:
    static double numericValueOf(const QTableWidgetItem &item)
    {
        if (const auto *numeric = dynamic_cast<const NumericItem *>(&item)) {
            return numeric->value;
        }
        return item.data(Qt::DisplayRole).toDouble();
    }

    double value;
};

// QTableWidgetItem::operator<() compares the DisplayRole value, so a cell
// built from a QString sorts numbers lexicographically ("13" before "5").
// Columns holding pure numbers list their indices here: int cells get a
// qint64 DisplayRole (rendered identically through QVariant::toString()),
// double cells a NumericItem that keeps the exact text and compares
// numerically. The displayed text is unchanged either way.
void addRow(QTableWidget *table, const QStringList &cells,
            std::initializer_list<int> intColumns = {},
            std::initializer_list<int> doubleColumns = {})
{
    const int row = table->rowCount();
    table->insertRow(row);
    for (int col = 0; col < cells.size() && col < table->columnCount();
         ++col) {
        QTableWidgetItem *item;
        if (std::find(intColumns.begin(), intColumns.end(), col)
            != intColumns.end()) {
            // The qint64 sort key is set as the DisplayRole explicitly;
            // default-constructing first keeps that intent visible
            // (constructing from the text and overwriting it here with
            // setData() would be equivalent).
            item = new QTableWidgetItem();
            item->setData(Qt::DisplayRole, qint64(cells[col].toLongLong()));
        } else if (std::find(doubleColumns.begin(), doubleColumns.end(), col)
                   != doubleColumns.end()) {
            item = new NumericItem(cells[col], cells[col].toDouble());
        } else {
            item = new QTableWidgetItem(cells[col]);
        }
        table->setItem(row, col, item);
    }
}

// Sorting must only be enabled once all rows have been inserted: enabling it
// during insertion re-sorts the table on every insert, which invalidates the
// row index captured by addRow().
void finalizeTable(QTableWidget *table)
{
    QHeaderView *header = table->horizontalHeader();

    // Size the short columns to their content and let the last column,
    // which holds the long descriptions/notes, absorb the remaining width
    // instead of staying at the default 100 px section size.
    const int last = table->columnCount() - 1;
    for (int col = 0; col < last; ++col) {
        header->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    }
    header->setSectionResizeMode(last, QHeaderView::Stretch);

    // Clear the header's default sort indicator before enabling sorting:
    // QTableView::setSortingEnabled() immediately sorts by the current
    // indicator (column 0, descending by default), which would reorder the
    // freshly inserted rows. With no indicator set, the enabling sort is a
    // no-op and rows stay in insertion order until a header is clicked.
    header->setSortIndicator(-1, Qt::AscendingOrder);
    table->setSortingEnabled(true);
}

QScrollArea *scrollFor(QWidget *widget)
{
    auto *area = new QScrollArea();
    area->setWidgetResizable(true);
    area->setWidget(widget);
    return area;
}

QWidget *generalTab(const QString &summary, QTableWidget *table)
{
    auto *widget = new QWidget();
    auto *layout = new QVBoxLayout(widget);
    auto *label = new QLabel(summary, widget);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(label);
    layout->addWidget(table);
    return scrollFor(widget);
}

void fillGeneralErrors(QTableWidget *table,
                       std::vector<gerbv_error_list_t> const &errors,
                       int layerIndex)
{
    for (const auto &err : errors) {
        if (layerIndex != err.layer - 1) {
            continue;
        }
        addRow(table, {QString::number(err.layer),
                       errorTypeString(err.type),
                       QString::fromUtf8(err.error_text)}, {0});
    }
}

QString boundingSize(const gerbv_image_t &image, DisplayUnit unit)
{
    const double w = std::fabs(image.info.max_x - image.info.min_x);
    const double h = std::fabs(image.info.max_y - image.info.min_y);
    return QStringLiteral("%1 x %2 %3")
        .arg(toDisplay(w, unit), 0, 'g', 6)
        .arg(toDisplay(h, unit), 0, 'g', 6)
        .arg(unitName(unit));
}

} // namespace

AnalyzeDialog::AnalyzeDialog(Kind kind, gerbv_project_t *project,
                             DisplayUnit unit, QWidget *parent)
    : QDialog(parent)
{
    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);

    if (kind == Kind::Gerber) {
        setWindowTitle(tr("Gerber codes report on visible layers"));
        gerbv_stats_t stat = project->analyze_stats();

        QString summary;
        if (stat.layer_count == 0) {
            summary = tr("No Gerber layers visible!");
        } else if (stat.error_list.empty()) {
            summary = tr("No errors found in %1 visible Gerber layer(s).")
                          .arg(stat.layer_count);
        } else {
            summary =
                tr("Found errors in %1 visible Gerber layer(s).")
                    .arg(stat.layer_count);
        }

        auto *general = makeTable({tr("Layer"), tr("Type"), tr("Description")});
        for (int i = 0; i <= project->last_loaded; ++i) {
            gerbv_fileinfo_t *file = project->file[i].get();
            if (!file || !file->isVisible || !file->image
                || file->image->layertype != GERBV_LAYERTYPE_RS274X) {
                continue;
            }
            addRow(general, {QString::number(i + 1), tr("RS-274X file"),
                             QString::fromUtf8(file->fullPathname.c_str())},
                   {0});
            addRow(general, {QString::number(i + 1), tr("Bounding size"),
                             boundingSize(*file->image, unit)}, {0});
            if (stat.layer_count > 0 && !stat.error_list.empty()) {
                fillGeneralErrors(general, stat.error_list, i);
            }
        }
        finalizeTable(general);
        tabs->addTab(generalTab(summary, general), tr("General"));

        const struct {
            const char *title;
            const char *note;
            int count;
        } gCodes[] = {
            {"G00", nullptr, stat.G0},   {"G01", nullptr, stat.G1},
            {"G02", nullptr, stat.G2},   {"G03", nullptr, stat.G3},
            {"G04", nullptr, stat.G4},   {"G10", nullptr, stat.G10},
            {"G11", nullptr, stat.G11},  {"G12", nullptr, stat.G12},
            {"G36", nullptr, stat.G36},  {"G37", nullptr, stat.G37},
            {"G54", nullptr, stat.G54},  {"G55", nullptr, stat.G55},
            {"G70", nullptr, stat.G70},  {"G71", nullptr, stat.G71},
            {"G74", nullptr, stat.G74},  {"G75", nullptr, stat.G75},
            {"G90", nullptr, stat.G90},  {"G91", nullptr, stat.G91},
        };
        auto *gTable =
            makeTable({tr("Code"), tr("Count"), tr("Note")});
        for (const auto &code : gCodes) {
            addRow(gTable, {QString::fromLatin1(code.title),
                            QString::number(code.count),
                            QString::fromUtf8(
                                gerber_g_code_name(atoi(code.title + 1)))},
                   {1});
        }
        addRow(gTable, {QString(), QString::number(stat.G_unknown),
                        tr("unknown G-codes")}, {1});
        finalizeTable(gTable);
        tabs->addTab(scrollFor(gTable), tr("G codes"));

        auto *dTable = makeTable({tr("Code"), tr("Count"), tr("Note")});
        addRow(dTable, {"D01", QString::number(stat.D1),
                        QString::fromUtf8(gerber_d_code_name(1))}, {1});
        addRow(dTable, {"D02", QString::number(stat.D2),
                        QString::fromUtf8(gerber_d_code_name(2))}, {1});
        addRow(dTable, {"D03", QString::number(stat.D3),
                        QString::fromUtf8(gerber_d_code_name(3))}, {1});
        addRow(dTable, {QString(), QString::number(stat.D_unknown),
                        tr("unknown D-codes")}, {1});
        addRow(dTable, {QString(), QString::number(stat.D_error),
                        tr("D-code errors")}, {1});
        finalizeTable(dTable);
        tabs->addTab(scrollFor(dTable), tr("D codes"));

        auto *mTable = makeTable({tr("Code"), tr("Count"), tr("Note")});
        addRow(mTable, {"M00", QString::number(stat.M0),
                        QString::fromUtf8(gerber_m_code_name(0))}, {1});
        addRow(mTable, {"M01", QString::number(stat.M1),
                        QString::fromUtf8(gerber_m_code_name(1))}, {1});
        addRow(mTable, {"M02", QString::number(stat.M2),
                        QString::fromUtf8(gerber_m_code_name(2))}, {1});
        addRow(mTable, {QString(), QString::number(stat.M_unknown),
                        tr("unknown M-codes")}, {1});
        finalizeTable(mTable);
        tabs->addTab(scrollFor(mTable), tr("M codes"));

        auto *miscTable = makeTable({tr("Code"), tr("Count")});
        addRow(miscTable, {"X", QString::number(stat.X)}, {1});
        addRow(miscTable, {"Y", QString::number(stat.Y)}, {1});
        addRow(miscTable, {"I", QString::number(stat.I)}, {1});
        addRow(miscTable, {"J", QString::number(stat.J)}, {1});
        addRow(miscTable, {"*", QString::number(stat.star)}, {1});
        addRow(miscTable, {tr("Unknown"), QString::number(stat.unknown)},
               {1});
        finalizeTable(miscTable);
        tabs->addTab(scrollFor(miscTable), tr("Misc. codes"));

        if (stat.aperture_list.empty()) {
            auto *emptyApTable =
                makeTable({tr("Layer"), tr("D code"),
                           tr("Aperture"), tr("Param[0]"),
                           tr("Param[1]"), tr("Param[2]")});
            finalizeTable(emptyApTable);
            tabs->addTab(
                generalTab(tr("No aperture definitions found in active "
                              "Gerber file(s)!"),
                           emptyApTable),
                tr("Aperture definitions"));
        } else {
            auto *apTable =
                makeTable({tr("Layer"), tr("D code"), tr("Aperture"),
                           tr("Param[0]"), tr("Param[1]"), tr("Param[2]")});
            for (const auto &ap : stat.aperture_list) {
                addRow(apTable, {
                    QString::number(ap.layer),
                    QStringLiteral("D%1").arg(ap.number),
                    QString::fromUtf8(
                        gerbv_aperture_type_name(ap.type)),
                    QString::number(ap.parameter[0]),
                    QString::number(ap.parameter[1]),
                    QString::number(ap.parameter[2]),
                }, {0}, {3, 4, 5});
            }
            finalizeTable(apTable);
            tabs->addTab(scrollFor(apTable), tr("Aperture definitions"));
        }

        if (stat.D_code_list.empty()) {
            auto *emptyUseTable = makeTable({tr("Code"), tr("Count")});
            finalizeTable(emptyUseTable);
            tabs->addTab(
                generalTab(tr("No apertures used in Gerber file(s)!"),
                           emptyUseTable),
                tr("Aperture usage"));
        } else {
            auto *useTable = makeTable({tr("Code"), tr("Count")});
            unsigned int total = 0;
            for (const auto &ap : stat.D_code_list) {
                addRow(useTable, {QStringLiteral("D%1").arg(ap.number),
                                  QString::number(ap.count)}, {1});
                total += ap.count;
            }
            addRow(useTable, {tr("Total"), QString::number(total)}, {1});
            finalizeTable(useTable);
            tabs->addTab(scrollFor(useTable), tr("Aperture usage"));
        }

        layout->addWidget(tabs);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, this);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        layout->addWidget(buttons);
        // Open wide enough that the stretched final column (long
        // descriptions/notes) is readable without manual resizing.
        resize(720, sizeHint().height());
        return;
    }

    // Drill report
    setWindowTitle(tr("Drill codes report on visible layers"));
    gerbv_drill_stats_t stat = project->analyze_drill_stats();

    QString summary;
    if (stat.layer_count == 0) {
        summary = tr("No drill layers visible!");
    } else if (stat.error_list.empty()) {
        summary = tr("No errors found in %1 visible drill layer(s).")
                      .arg(stat.layer_count);
    } else {
        summary = tr("Found errors found in %1 visible drill layer(s).")
                      .arg(stat.layer_count);
    }

    auto *general = makeTable({tr("Layer"), tr("Type"), tr("Description")});
    for (int i = 0; i <= project->last_loaded; ++i) {
        gerbv_fileinfo_t *file = project->file[i].get();
        if (!file || !file->isVisible || !file->image
            || file->image->layertype != GERBV_LAYERTYPE_DRILL) {
            continue;
        }
        addRow(general, {QString::number(i + 1), tr("Excellon file"),
                         QString::fromUtf8(file->fullPathname.c_str())},
               {0});
        addRow(general, {QString::number(i + 1), tr("Bounding size"),
                         boundingSize(*file->image, unit)}, {0});
        if (stat.layer_count > 0 && !stat.error_list.empty()) {
            fillGeneralErrors(general, stat.error_list, i);
        }
    }
    finalizeTable(general);
    tabs->addTab(generalTab(summary, general), tr("General"));

    auto *gTable = makeTable({tr("Code"), tr("Count"), tr("Note")});
    const struct {
        const char *title;
        int count;
    } drillG[] = {
        {"G00", stat.G00}, {"G01", stat.G01}, {"G02", stat.G02},
        {"G03", stat.G03}, {"G04", stat.G04}, {"G05", stat.G05},
        {"G32", stat.G32}, {"G33", stat.G33}, {"G85", stat.G85},
        {"G87", stat.G87}, {"G90", stat.G90}, {"G91", stat.G91},
        {"G93", stat.G93},
    };
    for (const auto &code : drillG) {
        addRow(gTable, {QString::fromLatin1(code.title),
                        QString::number(code.count),
                        QString::fromUtf8(drill_g_code_name(
                            static_cast<drill_g_code_t>(atoi(code.title + 1))))},
               {1});
    }
    addRow(gTable, {QString(), QString::number(stat.G_machine_only),
                    tr("machine-only G-codes (ignored)")}, {1});
    addRow(gTable, {QString(), QString::number(stat.G_unknown),
                    tr("unknown G-codes")}, {1});
    finalizeTable(gTable);
    tabs->addTab(scrollFor(gTable), tr("G codes"));

    auto *mTable = makeTable({tr("Code"), tr("Count"), tr("Note")});
    const struct {
        const char *title;
        int count;
    } drillM[] = {
        {"M00", stat.M00}, {"M01", stat.M01}, {"M02", stat.M02},
        {"M18", stat.M18}, {"M25", stat.M25}, {"M30", stat.M30},
        {"M45", stat.M45}, {"M47", stat.M47}, {"M48", stat.M48},
        {"M70", stat.M70}, {"M71", stat.M71}, {"M72", stat.M72},
        {"M80", stat.M80}, {"M90", stat.M90}, {"M95", stat.M95},
        {"M97", stat.M97}, {"M98", stat.M98},
    };
    for (const auto &code : drillM) {
        addRow(mTable, {QString::fromLatin1(code.title),
                        QString::number(code.count),
                        QString::fromUtf8(drill_m_code_name(
                            static_cast<drill_m_code_t>(atoi(code.title + 1))))},
               {1});
    }
    addRow(mTable, {QString(), QString::number(stat.M_machine_only),
                    tr("machine-only M-codes (ignored)")}, {1});
    addRow(mTable, {QString(), QString::number(stat.M_unknown),
                    tr("unknown M-codes")}, {1});
    finalizeTable(mTable);
    tabs->addTab(scrollFor(mTable), tr("M codes"));

    auto *miscTable =
        makeTable({tr("Count"), tr("Code")});
    addRow(miscTable, {QString::number(stat.comment), tr("Comments")}, {0});
    addRow(miscTable, {QString::number(stat.unknown), tr("Unknown codes")},
           {0});
    addRow(miscTable, {QString::number(stat.R), tr("Repeat hole (R)")}, {0});
    if (!stat.detect.empty()) {
        // No count for this row: leave the Count cell unset. An empty-string
        // item would mix types in the column; null cells sort to the end
        // deterministically (QTableModel::sort) and render the same.
        const int row = miscTable->rowCount();
        miscTable->insertRow(row);
        miscTable->setItem(
            row, 1,
            new QTableWidgetItem(QString::fromUtf8(stat.detect.c_str())));
    }
    finalizeTable(miscTable);
    tabs->addTab(scrollFor(miscTable), tr("Misc. codes"));

    auto *usageTable =
        makeTable({tr("Drill no."), tr("Dia."), tr("Units"), tr("Count")});
    for (const auto &drill : stat.drill_list) {
        addRow(usageTable, {
            QString::number(drill.drill_num),
            QString::number(drill.drill_size),
            QString::fromUtf8(drill.drill_unit.c_str()),
            QString::number(drill.drill_count),
        }, {0, 3}, {1});
    }
    finalizeTable(usageTable);
    tabs->addTab(scrollFor(usageTable), tr("Drill usage"));

    layout->addWidget(tabs);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    layout->addWidget(buttons);
    // Open wide enough that the stretched final column (long
    // descriptions/notes) is readable without manual resizing.
    resize(720, sizeHint().height());
}

AnalyzeDialog::~AnalyzeDialog() = default;