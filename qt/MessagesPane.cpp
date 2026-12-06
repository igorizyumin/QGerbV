// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file MessagesPane.cpp */

#include "MessagesPane.h"

#include "LogHub.h"
#include <QTextCursor>

#include <glib.h>

MessagesPane::MessagesPane(QWidget *parent)
    : QTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QTextEdit::WidgetWidth);
    setUndoRedoEnabled(false);

    // Replay everything logged before this pane existed.
    const QVector<LogMessage> &buffer = LogHub::instance().buffered();
    for (const LogMessage &message : buffer) {
        appendMessage(message.level, message.text);
    }
    connect(&LogHub::instance(), &LogHub::messageLogged, this,
            &MessagesPane::appendMessage);
}

QColor MessagesPane::colorForLevel(int level)
{
    if (level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL)) {
        return QColor(Qt::red);
    }
    if (level & G_LOG_LEVEL_WARNING) {
        return QColor(QStringLiteral("darkred"));
    }
    if (level & G_LOG_LEVEL_MESSAGE) {
        return QColor(QStringLiteral("darkblue"));
    }
    if (level & G_LOG_LEVEL_INFO) {
        return QColor(QStringLiteral("darkgreen"));
    }
    if (level & G_LOG_LEVEL_DEBUG) {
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
    emit cleared();
}