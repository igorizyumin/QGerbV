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

/** \file FormatDialog.h
    \brief Dynamic "Edit file format" dialog built from the HID attribute
    list of the active layer (Excellon drill formats), ported from
    attribute.c. Unlike the GTK original (which mutated the attributes in
    place), the dialog works on a copy and exposes the edited list only
    after OK. */

#ifndef FORMATDIALOG_H
#define FORMATDIALOG_H

#include <QDialog>

#include <gerbv.h>

#include <span>
#include <vector>

class QCheckBox;

class FormatDialog : public QDialog
{
    Q_OBJECT
public:
    FormatDialog(std::span<const gerbv_HID_Attribute> attrs,
                 const QString &title, const QString &descr,
                 QWidget *parent = nullptr);

    /* The attribute list with the dialog's edits applied; only
     * meaningful after exec() returned QDialog::Accepted. */
    std::vector<gerbv_HID_Attribute> editedAttributes() const
    {
        return m_attributes;
    }

private:
    QCheckBox *m_autoDetectCheck = nullptr;
    std::vector<gerbv_HID_Attribute> m_attributes;
};

#endif // FORMATDIALOG_H