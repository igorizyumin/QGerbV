// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file LogHub.h
    \brief Bridges GLib logging (GERB_MESSAGE & friends) into the Qt UI.

    Replaces the old g_log_set_handler plumbing in callbacks.c: messages are
    buffered from startup (so parse warnings before the GUI exists are not
    lost) and re-broadcast as Qt signals. */

#ifndef LOGHUB_H
#define LOGHUB_H

#include <QObject>
#include <QVector>

struct LogMessage {
    int level; ///< GLib log level flags
    QString text;
};

class LogHub : public QObject
{
    Q_OBJECT
public:
    static LogHub &instance();

    /// Install the GLib log handler (idempotent).
    void install();

    /// Messages emitted before any pane connected (replayed on demand).
    const QVector<LogMessage> &buffered() const { return m_buffer; }

signals:
    void messageLogged(int level, const QString &text);

private:
    explicit LogHub(QObject *parent = nullptr);
    static void glibHandler(const char *domain, int level, const char *message,
                            void *userData);

    QVector<LogMessage> m_buffer;
};

#endif // LOGHUB_H