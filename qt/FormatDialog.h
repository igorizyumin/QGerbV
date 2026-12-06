// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file FormatDialog.h
    \brief Dynamic "Edit file format" dialog built from the HID attribute
    list of the active layer (Excellon drill formats), ported from
    attribute.c. Unlike the GTK original (which mutated the attributes in
    place), changes are applied only on OK. */

#ifndef FORMATDIALOG_H
#define FORMATDIALOG_H

#include <QDialog>

#include <gerbv.h>

class FormatDialog : public QDialog
{
    Q_OBJECT
public:
    FormatDialog(gerbv_HID_Attribute *attrs, int nAttrs, const QString &title,
                 const QString &descr, QWidget *parent = nullptr);
};

#endif // FORMATDIALOG_H