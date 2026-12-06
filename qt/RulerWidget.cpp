// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file RulerWidget.cpp */

#include "RulerWidget.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace {
constexpr int kRulerThickness = 18;

/// "Nice" tick step covering the range with ~6-12 ticks.
double niceStep(double range)
{
    if (range <= 0) {
        return 1.0;
    }
    const double raw = range / 8.0;
    const double exponent = std::floor(std::log10(raw));
    const double power = std::pow(10.0, exponent);
    const double mantissa = raw / power;
    double nice = 10.0;
    if (mantissa <= 1.0) {
        nice = 1.0;
    } else if (mantissa <= 2.0) {
        nice = 2.0;
    } else if (mantissa <= 5.0) {
        nice = 5.0;
    }
    return nice * power;
}

int decimalsForStep(double step)
{
    if (step <= 0) {
        return 2;
    }
    return std::max(0, -static_cast<int>(std::floor(std::log10(step))));
}
} // namespace

RulerWidget::RulerWidget(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent)
    , m_orientation(orientation)
{
    setMinimumSize(kRulerThickness, kRulerThickness);
}

void RulerWidget::setRange(double minimum, double maximum)
{
    if (minimum == m_minimum && maximum == m_maximum) {
        return;
    }
    m_minimum = minimum;
    m_maximum = maximum;
    update();
}

void RulerWidget::setPointer(double value)
{
    if (value == m_pointer) {
        return;
    }
    m_pointer = value;
    update();
}

QSize RulerWidget::sizeHint() const
{
    return m_orientation == Qt::Horizontal
               ? QSize(200, kRulerThickness)
               : QSize(kRulerThickness, 200);
}

void RulerWidget::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    const bool horizontal = m_orientation == Qt::Horizontal;
    const double length = horizontal ? width() : height();
    const double range = m_maximum - m_minimum;

    painter.fillRect(rect(), palette().color(QPalette::Button));
    if (range <= 0 || length <= 0) {
        return;
    }

    painter.setPen(QColor(80, 80, 80));
    QFont font = painter.font();
    font.setPointSizeF(8.0);
    painter.setFont(font);

    const double step = niceStep(range);
    const int decimals = decimalsForStep(step);
    const double first = std::ceil(m_minimum / step) * step;

    // The vertical ruler runs with the maximum at the top, like the GTK one.
    auto fractionOf = [&](double value) {
        const double f = (value - m_minimum) / range;
        return horizontal ? f : (1.0 - f);
    };

    for (double value = first; value <= m_maximum + step * 1e-9;
         value += step) {
        const double fraction = fractionOf(value);
        const int pos = static_cast<int>(fraction * length);
        if (horizontal) {
            painter.drawLine(pos, height() - 1, pos, height() - 6);
            painter.drawText(QRect(pos + 3, 2, width() - pos - 6,
                                   height() - 4),
                             Qt::AlignLeft | Qt::AlignVCenter
                                 | Qt::TextSingleLine,
                             QString::number(value, 'f', decimals));
        } else {
            painter.drawLine(width() - 6, pos, width() - 1, pos);
            painter.save();
            painter.translate(2, pos - 3);
            painter.rotate(-90);
            painter.drawText(QRect(0, 0, height() - 4, width()),
                             Qt::AlignLeft | Qt::AlignVCenter
                                 | Qt::TextSingleLine,
                             QString::number(value, 'f', decimals));
            painter.restore();
        }
    }

    if (!std::isnan(m_pointer)) {
        const double fraction = fractionOf(m_pointer);
        if (fraction >= 0 && fraction <= 1) {
            const int pos = static_cast<int>(fraction * length);
            painter.setPen(QColor(200, 40, 40));
            if (horizontal) {
                painter.drawLine(pos, 0, pos, height());
            } else {
                painter.drawLine(0, pos, width(), pos);
            }
        }
    }
}