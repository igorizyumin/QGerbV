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

/** \file RulerWidget.h
    \brief Lightweight ruler widget (Qt has no GtkHRuler equivalent),
    replacing the rulers of interface.c:1249-1257. */

#ifndef RULERWIDGET_H
#define RULERWIDGET_H

#include <QWidget>

class RulerWidget : public QWidget
{
    Q_OBJECT
public:
    explicit RulerWidget(Qt::Orientation orientation, QWidget *parent = nullptr);

    /// Range in display units.
    void setRange(double minimum, double maximum);
    /// Pointer position in display units; NaN hides the pointer.
    void setPointer(double value);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Qt::Orientation m_orientation;
    double m_minimum = 0.0;
    double m_maximum = 1.0;
    double m_pointer = std::nan("");
};

#endif // RULERWIDGET_H