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

/** \file ExportDialog.cpp */

#include "ExportDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

ExportDialog::ExportDialog(gerbvExport::Type type,
                           const QString &suggestedFileName, QWidget *parent)
    : QDialog(parent)
    , m_type(type)
{
    setWindowTitle(tr("Export %1").arg(QString::fromLatin1(
                       gerbvExport::typeName(type)).toUpper()));

    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();

    auto *fileRow = new QHBoxLayout();
    m_fileName = new QLineEdit(suggestedFileName, this);
    auto *browseButton = new QPushButton(tr("Browse…"), this);
    connect(browseButton, &QPushButton::clicked, this, &ExportDialog::browse);
    fileRow->addWidget(m_fileName);
    fileRow->addWidget(browseButton);
    form->addRow(tr("File:"), fileRow);

    if (type == gerbvExport::Type::Png) {
        m_dpi = new QDoubleSpinBox(this);
        m_dpi->setRange(0.0, 6000.0);
        m_dpi->setSingleStep(10.0);
        m_dpi->setValue(0.0);
        m_dpi->setToolTip(tr("DPI value, autoscaling if 0"));
        form->addRow(tr("DPI:"), m_dpi);
    }
    if (type == gerbvExport::Type::Svg) {
        m_svgLayers = new QCheckBox(tr("Export as Inkscape layers"), this);
        m_svgCairo = new QCheckBox(tr("Use Cairo SVG (legacy)"), this);
        auto *checks = new QVBoxLayout();
        checks->addWidget(m_svgLayers);
        checks->addWidget(m_svgCairo);
        form->addRow(QString(), checks);
    }

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    layout->addLayout(form);
    layout->addWidget(buttons);
}

void ExportDialog::browse()
{
    const QString file = QFileDialog::getSaveFileName(
        this, windowTitle(), m_fileName->text());
    if (!file.isEmpty()) {
        m_fileName->setText(file);
    }
}

QString ExportDialog::fileName() const
{
    return m_fileName->text();
}

gerbvExport::Options ExportDialog::options() const
{
    gerbvExport::Options options;
    if (m_dpi) {
        options.dpi = static_cast<int>(m_dpi->value());
    }
    if (m_svgLayers) {
        options.svgLayers = m_svgLayers->isChecked();
    }
    return options;
}

bool ExportDialog::useCairoSvg() const
{
    return m_svgCairo ? m_svgCairo->isChecked() : false;
}