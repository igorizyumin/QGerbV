// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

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

FormatDialog::FormatDialog(gerbv_HID_Attribute *attrs, int nAttrs,
                           const QString &title, const QString &descr,
                           QWidget *parent)
    : QDialog(parent)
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
    auto intValues = std::make_shared<QVector<int>>(nAttrs);
    auto realValues = std::make_shared<QVector<double>>(nAttrs);
    auto stringValues = std::make_shared<QVector<QString>>(nAttrs);
    for (int j = 0; j < nAttrs; ++j) {
        (*intValues)[j] = attrs[j].default_val.int_value;
        (*realValues)[j] = attrs[j].default_val.real_value;
        (*stringValues)[j] =
            attrs[j].default_val.str_value
                ? QString::fromUtf8(attrs[j].default_val.str_value)
                : QString();
    }

    bool hasAutoDetect = nAttrs > 0 && attrs[0].name
                         && qstrcmp(attrs[0].name, "autodetect") == 0;
    QVector<QWidget *> dependents;

    for (int j = 0; j < nAttrs; ++j) {
        const gerbv_HID_Attribute &attr = attrs[j];
        const QString name = QString::fromUtf8(attr.name ? attr.name : "");
        const QString help =
            QString::fromUtf8(attr.help_text ? attr.help_text : "");

        auto *row = new QHBoxLayout();
        QWidget *widget = nullptr;
        bool isCheck = false;

        switch (attr.type) {
        case gerbv_HID_Attribute::HID_Integer: {
            auto *spin = new QSpinBox(this);
            spin->setRange(attr.min_val, attr.max_val);
            spin->setValue((*intValues)[j]);
            connect(spin, qOverload<int>(&QSpinBox::valueChanged), this,
                    [j, intValues](int value) { (*intValues)[j] = value; });
            widget = spin;
            break;
        }
        case gerbv_HID_Attribute::HID_Real: {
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
        case gerbv_HID_Attribute::HID_String:
        case gerbv_HID_Attribute::HID_Path: {
            auto *entry = new QLineEdit((*stringValues)[j], this);
            connect(entry, &QLineEdit::textChanged, this,
                    [j, stringValues](const QString &text) {
                        (*stringValues)[j] = text;
                    });
            widget = entry;
            break;
        }
        case gerbv_HID_Attribute::HID_Boolean: {
            auto *check = new QCheckBox(name, this);
            check->setChecked((*intValues)[j] != 0);
            connect(check, &QCheckBox::toggled, this,
                    [j, intValues](bool on) { (*intValues)[j] = on ? 1 : 0; });
            widget = check;
            isCheck = true;
            break;
        }
        case gerbv_HID_Attribute::HID_Enum: {
            auto *combo = new QComboBox(this);
            for (int i = 0; attr.enumerations && attr.enumerations[i]; ++i) {
                combo->addItem(QString::fromUtf8(attr.enumerations[i]));
            }
            combo->setCurrentIndex((*intValues)[j]);
            connect(combo, qOverload<int>(&QComboBox::currentIndexChanged),
                    this, [j, intValues](int index) {
                        (*intValues)[j] = index;
                    });
            widget = combo;
            break;
        }
        case gerbv_HID_Attribute::HID_Label:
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
            if (attr.type != gerbv_HID_Attribute::HID_Label) {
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
    if (hasAutoDetect && !dependents.isEmpty()) {
        QCheckBox *autoCheck = qobject_cast<QCheckBox *>(
            findChildren<QCheckBox *>().value(0));
        if (autoCheck) {
            const bool initiallyChecked = autoCheck->isChecked();
            connect(autoCheck, &QCheckBox::toggled, this,
                    [dependents](bool on) {
                        for (QWidget *widget : dependents) {
                            widget->setEnabled(!on);
                        }
                    });
            for (QWidget *widget : dependents) {
                widget->setEnabled(!initiallyChecked);
            }
        }
    }

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
                             this);
    connect(buttons, &QDialogButtonBox::accepted, this,
            [this, attrs, nAttrs, intValues, realValues, stringValues] {
                for (int j = 0; j < nAttrs; ++j) {
                    switch (attrs[j].type) {
                    case gerbv_HID_Attribute::HID_Integer:
                    case gerbv_HID_Attribute::HID_Boolean:
                    case gerbv_HID_Attribute::HID_Enum:
                        attrs[j].default_val.int_value = (*intValues)[j];
                        break;
                    case gerbv_HID_Attribute::HID_Real:
                        attrs[j].default_val.real_value = (*realValues)[j];
                        break;
                    case gerbv_HID_Attribute::HID_String:
                    case gerbv_HID_Attribute::HID_Path:
                        g_free(attrs[j].default_val.str_value);
                        attrs[j].default_val.str_value = g_strdup(
                            (*stringValues)[j].toUtf8().constData());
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