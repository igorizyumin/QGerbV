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

/** \file LogHub.h
    \brief Bridges libgerbv logging (GERB_MESSAGE & friends) into the Qt UI.

    Messages are
    buffered from startup (so parse warnings before the GUI exists are not
    lost) and re-broadcast as Qt signals. */

#ifndef LOGHUB_H
#define LOGHUB_H

#include <QObject>
#include <QVector>

struct LogMessage {
    int level; ///< gerbv log level flags
    QString text;
};

class LogHub : public QObject
{
    Q_OBJECT
public:
    static LogHub &instance();

    /// Install the log sink bridge (idempotent).
    void install();

    /// Messages emitted before any pane connected (replayed on demand).
    const QVector<LogMessage> &buffered() const { return m_buffer; }

    /// Drop the replay buffer (MessagesPane::clearLog() uses this so a
    /// re-created pane does not replay cleared messages).
    void clearBuffer();

    /// libgerbv sink callback; public so main.cpp's --log file handler can
    /// chain into it (gerbv_log_set_handler() is a single-slot sink).
    static void logBridge(void *userData, int level, const char *message);

signals:
    void messageLogged(int level, const QString &text);

private:
    explicit LogHub(QObject *parent = nullptr);

    QVector<LogMessage> m_buffer;
};

#endif // LOGHUB_H