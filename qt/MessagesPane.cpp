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

/** \file MessagesPane.cpp */

#include "MessagesPane.h"

#include "LogHub.h"
#include <QTextCursor>

#include "gerbv_log.h"

MessagesPane::MessagesPane(QWidget *parent)
    : QTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QTextEdit::WidgetWidth);
    setUndoRedoEnabled(false);

    // Replay everything logged before this pane existed in one batch:
    // setTextCursor()/ensureCursorVisible() per message would make a large
    // replay quadratic.
    const QVector<LogMessage> &buffer = LogHub::instance().buffered();
    if (!buffer.isEmpty()) {
        QTextCursor cursor = textCursor();
        cursor.movePosition(QTextCursor::End);
        for (const LogMessage &message : buffer) {
            QTextCharFormat format;
            format.setForeground(colorForLevel(message.level));
            cursor.insertText(message.text, format);
            cursor.insertText(QStringLiteral("\n"));
        }
        setTextCursor(cursor);
        ensureCursorVisible();
    }
    connect(&LogHub::instance(), &LogHub::messageLogged, this,
            &MessagesPane::appendMessage);
}

QColor MessagesPane::colorForLevel(int level)
{
    if (level & (GERBV_LOG_ERROR | GERBV_LOG_CRITICAL)) {
        return QColor(Qt::red);
    }
    if (level & GERBV_LOG_WARNING) {
        return QColor(QStringLiteral("darkred"));
    }
    if (level & GERBV_LOG_MESSAGE) {
        return QColor(QStringLiteral("darkblue"));
    }
    if (level & GERBV_LOG_INFO) {
        return QColor(QStringLiteral("darkgreen"));
    }
    if (level & GERBV_LOG_DEBUG) {
        return QColor(QStringLiteral("saddlebrown"));
    }
    return QColor(Qt::black);
}

void MessagesPane::appendMessage(int glibLevel, const QString &text)
{
    QTextCharFormat format;
    format.setForeground(colorForLevel(glibLevel));
    QTextCursor cursor = textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(text, format);
    cursor.insertText(QStringLiteral("\n"));
    setTextCursor(cursor);
    ensureCursorVisible();
}

void MessagesPane::clearLog()
{
    clear();
    // Drop the hub's replay buffer too, so a re-created pane does not
    // replay the messages the user just cleared.
    LogHub::instance().clearBuffer();
    emit cleared();
}