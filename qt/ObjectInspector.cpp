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

/** \file ObjectInspector.cpp
    \brief Implementation of the selection inspector dock. */

#include "ObjectInspector.h"

#include <QFontDatabase>
#include <QTextEdit>
#include <QVBoxLayout>

ObjectInspector::ObjectInspector(gerbv_project_t &project, QWidget *parent)
    : QWidget(parent)
    , m_project(project)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);
    m_text = new QTextEdit(this);
    m_text->setReadOnly(true);
    m_text->setLineWrapMode(QTextEdit::WidgetWidth);
    // Monospaced: the report lines are aligned column-style output.
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(m_text);
    showPlaceholder();
}

void ObjectInspector::showPlaceholder()
{
    m_text->setHtml(QStringLiteral(
        "<html><body><p><i>%1</i></p></body></html>")
                        .arg(tr("No objects selected.")));
}

void ObjectInspector::update(gerbv_selection_info_t &selection,
                             DisplayUnit unit)
{
    // Fresh length-sum per rebuild: the "sum" is meaningful across the
    // items of one selection report, not across successive updates.
    m_report.reset();
    QString html;
    int shown = 0;
    const unsigned int count = selection_length(&selection);
    for (unsigned int i = 0; i < count; ++i) {
        const std::optional<gerbv_selection_item_location> loc =
            gerbv_selection_locate(
                m_project, selection_get_item_by_index(&selection, i));
        if (!loc) {
            /* Stale item (e.g. the layer was reloaded with fewer nets):
               self-heals once the selection changes — just skip it. */
            continue;
        }
        if (shown != 0) {
            html += QStringLiteral("<br>");
        }
        const QString fileName =
            QString::fromUtf8(loc->file->name.c_str()).toHtmlEscaped();
        html += QStringLiteral("<b>%1</b> &mdash; %2<br>")
                    .arg(tr("Object %1").arg(++shown), fileName);
        const QStringList lines = m_report.build(*loc, m_project, unit);
        for (const QString &line : lines) {
            html += line.toHtmlEscaped() + QStringLiteral("<br>");
        }
    }
    if (shown == 0) {
        showPlaceholder();
        return;
    }
    m_text->setHtml(QStringLiteral("<html><body>") + html
                    + QStringLiteral("</body></html>"));
}