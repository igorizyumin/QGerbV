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

/** \file FormatDialog.cpp */

#include "FormatDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QVBoxLayout>

#include <memory>

FormatDialog::FormatDialog(std::span<const gerbv_HID_Attribute> attrs,
                           const QString &title, const QString &descr,
                           QWidget *parent)
    : QDialog(parent), m_attributes(attrs.begin(), attrs.end())
{
    setWindowTitle(title);

    auto *layout = new QVBoxLayout(this);
    if (!descr.isEmpty()) {
        auto *header = new QLabel(descr, this);
        header->setWordWrap(true);
        layout->addWidget(header);
    }

    // Local mirrors of the attribute values; written back on accept.
    // QVector is implicitly shared, so capturing by value is safe.
    const int nAttrs = static_cast<int>(attrs.size());
    auto intValues = std::make_shared<QVector<int>>(nAttrs);
    auto realValues = std::make_shared<QVector<double>>(nAttrs);
    auto stringValues = std::make_shared<QVector<QString>>(nAttrs);
    for (int j = 0; j < nAttrs; ++j) {
        (*intValues)[j] = attrs[j].default_val.int_value;
        (*realValues)[j] = attrs[j].default_val.real_value;
        (*stringValues)[j] =
            QString::fromUtf8(attrs[j].default_val.str_value.c_str());
    }

    bool hasAutoDetect = nAttrs > 0 && attrs[0].name == "autodetect";
    QVector<QWidget *> dependents;

    for (int j = 0; j < nAttrs; ++j) {
        const gerbv_HID_Attribute &attr = attrs[j];
        const QString name = QString::fromUtf8(attr.name.c_str());
        const QString help =
            QString::fromUtf8(attr.help_text.c_str());

        auto *row = new QHBoxLayout();
        QWidget *widget = nullptr;
        bool isCheck = false;

        switch (attr.type) {
        case HID_Integer: {
            auto *spin = new QSpinBox(this);
            spin->setRange(attr.min_val, attr.max_val);
            spin->setValue((*intValues)[j]);
            connect(spin, qOverload<int>(&QSpinBox::valueChanged), this,
                    [j, intValues](int value) { (*intValues)[j] = value; });
            widget = spin;
            break;
        }
        case HID_Real: {
            auto *spin = new QDoubleSpinBox(this);
            spin->setRange(attr.min_val, attr.max_val);
            spin->setDecimals(3);
            spin->setSingleStep(0.01);
            spin->setValue((*realValues)[j]);
            connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged),
                    this, [j, realValues](double value) {
                        (*realValues)[j] = value;
                    });
            widget = spin;
            break;
        }
        case HID_String:
        case HID_Path: {
            auto *entry = new QLineEdit((*stringValues)[j], this);
            connect(entry, &QLineEdit::textChanged, this,
                    [j, stringValues](const QString &text) {
                        (*stringValues)[j] = text;
                    });
            widget = entry;
            break;
        }
        case HID_Boolean: {
            auto *check = new QCheckBox(name, this);
            check->setChecked((*intValues)[j] != 0);
            connect(check, &QCheckBox::toggled, this,
                    [j, intValues](bool on) { (*intValues)[j] = on ? 1 : 0; });
            widget = check;
            isCheck = true;
            if (hasAutoDetect && j == 0) {
                m_autoDetectCheck = check;
            }
            break;
        }
        case HID_Enum: {
            auto *combo = new QComboBox(this);
            for (const auto &e : attr.enumerations) {
                combo->addItem(QString::fromUtf8(e.c_str()));
            }
            combo->setCurrentIndex((*intValues)[j]);
            connect(combo, qOverload<int>(&QComboBox::currentIndexChanged),
                    this, [j, intValues](int index) {
                        (*intValues)[j] = index;
                    });
            widget = combo;
            break;
        }
        case HID_Label:
        default:
            widget = new QLabel(name, this);
            break;
        }

        if (!help.isEmpty()) {
            widget->setToolTip(help);
        }

        if (isCheck) {
            layout->addWidget(widget);
        } else {
            if (attr.type != HID_Label) {
                row->addWidget(widget);
                auto *nameLabel = new QLabel(name, this);
                row->addWidget(nameLabel);
            }
            row->addStretch();
            layout->addLayout(row);
        }

        if (hasAutoDetect && j > 0 && !isCheck) {
            dependents.append(widget);
        }
    }

    // The GTK original disables every other widget while the magic
    // "autodetect" check (first attribute) is on.
    if (hasAutoDetect && m_autoDetectCheck && !dependents.isEmpty()) {
        const bool initiallyChecked = m_autoDetectCheck->isChecked();
        connect(m_autoDetectCheck, &QCheckBox::toggled, this,
                [dependents](bool on) {
                    for (QWidget *widget : dependents) {
                        widget->setEnabled(!on);
                    }
                });
        for (QWidget *widget : dependents) {
            widget->setEnabled(!initiallyChecked);
        }
    }

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                             this);
    connect(buttons, &QDialogButtonBox::accepted, this,
            [this, nAttrs, intValues, realValues, stringValues] {
                for (int j = 0; j < nAttrs; ++j) {
                    switch (m_attributes[j].type) {
                    case HID_Integer:
                    case HID_Boolean:
                    case HID_Enum:
                        m_attributes[j].default_val.int_value = (*intValues)[j];
                        break;
                    case HID_Real:
                        m_attributes[j].default_val.real_value = (*realValues)[j];
                        break;
                    case HID_String:
                    case HID_Path:
                        m_attributes[j].default_val.str_value =
                            (*stringValues)[j].toStdString();
                        break;
                    default:
                        break;
                    }
                }
                accept();
            });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}