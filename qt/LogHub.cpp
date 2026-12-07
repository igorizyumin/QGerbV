// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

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
            QObject::tr("Fatal error: %1\n\nGerbv will be closed now!").arg(text));
        std::exit(1);
    }
    emit hub.messageLogged(level, text);
}