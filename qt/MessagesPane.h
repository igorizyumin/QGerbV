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

/** \file MessagesPane.h
    \brief Read-only log output, replacing the "Messages" sidepane page. */

#ifndef MESSAGESPANE_H
#define MESSAGESPANE_H

#include <QTextEdit>

/** Colored log view. Connects to LogHub itself and replays the startup
    buffer, mirroring callbacks_handle_log_messages() colors:
    ERROR/CRITICAL red, WARNING darkred, MESSAGE darkblue, INFO darkgreen,
    DEBUG saddlebrown. */
class MessagesPane : public QTextEdit
{
    Q_OBJECT
public:
    explicit MessagesPane(QWidget *parent = nullptr);

public slots:
    void appendMessage(int glibLevel, const QString &text);
    void clearLog();

signals:
    void cleared();

private:
    static QColor colorForLevel(int level);
};

#endif // MESSAGESPANE_H