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

/** \file LogHub.cpp */

#include "LogHub.h"

#include "gerbv_log.h"

#include <QMessageBox>

#include <cstdlib>

LogHub &LogHub::instance()
{
    static LogHub hub;
    return hub;
}

LogHub::LogHub(QObject *parent)
    : QObject(parent)
{
}

void LogHub::install()
{
    static bool installed = false;
    if (installed) {
        return;
    }
    installed = true;
    gerbv_log_set_handler(&LogHub::logBridge, nullptr);
}

void LogHub::logBridge(void * /*userData*/, int level,
                      const char *message)
{
    LogHub &hub = instance();
    const QString text = QString::fromUtf8(message ? message : "");
    hub.m_buffer.append(LogMessage{level, text});

    if (level & GERBV_LOG_FATAL_FLAG) {
        QMessageBox::critical(
            nullptr, QStringLiteral("Fatal Error"),
            QObject::tr("Fatal error: %1\n\nQGerbV will be closed now!").arg(text));
        std::exit(1);
    }
    emit hub.messageLogged(level, text);
}