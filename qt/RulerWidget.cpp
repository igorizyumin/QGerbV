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

/** \file RulerWidget.cpp */

#include "RulerWidget.h"

#include <QPainter>
#include <QFontMetrics>

#include <algorithm>
#include <cmath>

namespace {
constexpr int kRulerThickness = 24;
// GtkRuler constants (gtkruler.c): five subdivision levels, levels closer
// together than MINIMUM_INCR pixels are skipped.
constexpr int kMinimumIncr = 5;
constexpr int kScales[] = {1, 2, 5, 10, 25, 50, 100, 250, 500, 1000};
constexpr int kSubdivide[] = {1, 5, 10, 50, 100};
constexpr int kScaleCount = 10;
constexpr int kSubdivideCount = 5;
// Vertical ruler labels sit against the left edge, clear of the ticks.
constexpr int kLabelCenter = 7;
constexpr int kLabelHalfWidth = 8;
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

    // Pixels per ruler unit; the major step is the first entry of the
    // GtkRuler scale table wide enough for its integer label.
    const double increment = length / range;
    QFontMetrics metrics(font);
    const int textWidth = metrics.height() + 2; // label "0" plus padding
    // Vertical labels sit just below their tick instead of centered on it,
    // so the tick line never crosses the glyphs.
    const int labelOffset = 2 + metrics.height() / 2;
    int scale = kScaleCount - 1;
    for (int i = 0; i < kScaleCount; ++i) {
        if (kScales[i] * increment > 2 * textWidth) {
            scale = i;
            break;
        }
    }
    const double majorStep = kScales[scale];

    // The vertical ruler runs with the maximum at the top, like the GTK one.
    auto fractionOf = [&](double value) {
        const double f = (value - m_minimum) / range;
        return horizontal ? f : (1.0 - f);
    };

    // Tick levels, finest first: each level subdivides the major step by
    // kSubdivide[i]; ticks grow longer towards the major level, which is the
    // only one labelled (GtkRuler labels integers).
    const double edge = horizontal ? height() - 1 : width() - 1;
    const double span = (horizontal ? height() : width()) - 4;
    int tickLength = 0;
    for (int level = kSubdivideCount - 1; level >= 0; --level) {
        const double subd = majorStep / kSubdivide[level];
        if (subd * increment <= kMinimumIncr) {
            continue;
        }
        const int ideal = static_cast<int>(span / (level + 1)) - 1;
        if (ideal > ++tickLength) {
            tickLength = ideal;
        }
        const double start = std::floor(m_minimum / subd) * subd;
        const double end = std::ceil(m_maximum / subd) * subd;
        for (double value = start; value <= end + subd * 1e-9;
             value += subd) {
            const double fraction = fractionOf(value);
            if (fraction < 0 || fraction > 1) {
                continue;
            }
            const int pos = static_cast<int>(fraction * length);
            if (horizontal) {
                painter.drawLine(pos, edge, pos, edge - tickLength + 1);
            } else {
                painter.drawLine(edge, pos, edge - tickLength + 1, pos);
            }
            if (level != 0) {
                continue;
            }
            const QString label = QString::number(std::llround(value));
            if (horizontal) {
                painter.drawText(QRect(pos + 3, 1, width() - pos - 6,
                                       span),
                                 Qt::AlignLeft | Qt::AlignTop
                                     | Qt::TextSingleLine,
                                 label);
            } else {
                painter.save();
                painter.translate(kLabelCenter, pos + labelOffset);
                painter.rotate(-90);
                painter.drawText(QRect(-height(), -kLabelHalfWidth,
                                       2 * height(), 2 * kLabelHalfWidth),
                                 Qt::AlignCenter | Qt::TextSingleLine,
                                 label);
                painter.restore();
            }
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