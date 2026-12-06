// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file LogHub.cpp */

#include "LogHub.h"

#include <glib.h>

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
    g_log_set_handler(nullptr, G_LOG_LEVEL_MASK,
                      reinterpret_cast<GLogFunc>(&LogHub::glibHandler),
                      nullptr);
}

void LogHub::glibHandler(const char * /*domain*/, int level,
                         const char *message, void * /*userData*/)
{
    LogHub &hub = instance();
    const QString text = QString::fromUtf8(message ? message : "");
    hub.m_buffer.append(LogMessage{level, text});

    if (level & G_LOG_FLAG_FATAL) {
        QMessageBox::critical(
            nullptr, QStringLiteral("Fatal Error"),
            QObject::tr("Fatal error: %1\n\nGerbv will be closed now!").arg(text));
        std::exit(1);
    }
    emit hub.messageLogged(level, text);
}