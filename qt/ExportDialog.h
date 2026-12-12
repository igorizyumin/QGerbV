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

/** \file ExportDialog.h
    \brief Save-as dialog with the per-format extra options the GTK app
    stuffed into its file chooser (DPI spin for PNG, layer/cairo checkboxes
    for SVG). */

#ifndef EXPORTDIALOG_H
#define EXPORTDIALOG_H

#include <QDialog>

#include "Export.h"

class QCheckBox;
class QDoubleSpinBox;
class QLineEdit;

class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    ExportDialog(gerbvExport::Type type, const QString &suggestedFileName,
                 QWidget *parent = nullptr);

    QString fileName() const;
    gerbvExport::Options options() const;
    /// true when the "use Cairo SVG (legacy)" box was checked (SVG only);
    /// caller applies it to the project.
    bool useCairoSvg() const;

private slots:
    void browse();

private:
    gerbvExport::Type m_type;
    QLineEdit *m_fileName = nullptr;
    QDoubleSpinBox *m_dpi = nullptr;
    QCheckBox *m_svgLayers = nullptr;
    QCheckBox *m_svgCairo = nullptr;
};

#endif // EXPORTDIALOG_H