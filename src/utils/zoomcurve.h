// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace krema
{

/// Default spread of the zoom curve.
inline constexpr double kDefaultZoomSpread = 1.2;

/// How much of the pointer's zoom an icon at some distance from it gets: 1 at
/// the pointer, falling towards 0, alike on both sides.
///
/// Distances are counted in widths, and one width is
///     spread * icon size                 for Bell
///     spread * (icon size + spacing)     for the other shapes,
/// so that these reach the same number of icons at every spacing. With u the
/// distance in widths, the height is
///     Bell      exp(-u^2), which is 0.02 at u = 2
///     Dome      cos(pi/2 * u / 2)        up to u = 2
///     Straight  1 - u / 2                up to u = 2
///     Custom    a cubic Bezier curve     up to u = 2
/// So every shape reaches equally far at one spread, and they differ in how
/// much of the zoom the icons on the way get.
///
/// Dome is the magnification of the macOS Dock: half a cosine wave that reaches
/// 3 icons to each side, here at a spread of 1.5. Peter Jin (mooseses) found
/// the wave and its reach for PR #169.
class ZoomCurve
{
public:
    enum class Shape : int {
        Bell = 0,
        Dome = 1,
        Straight = 2,
        Custom = 3,
    };

    /// The control points of Custom, from (0, 1) at the pointer to (1, 0) at
    /// the end of the reach.
    struct Points {
        double x1 = 0.0;
        double y1 = 0.0;
        double x2 = 0.0;
        double y2 = 0.0;

        bool operator==(const Points &) const = default;

        /// Within 0 to 1 and with y1 >= y2, which keeps the curve falling.
        [[nodiscard]] constexpr Points valid() const
        {
            const double first = std::clamp(y1, 0.0, 1.0);
            return {std::clamp(x1, 0.0, 1.0), first, std::clamp(x2, 0.0, 1.0), std::clamp(y2, 0.0, first)};
        }
    };

    /// Where the curves reach 0; Bell only comes close.
    static constexpr double kEnd = 2.0;

    ZoomCurve() = default;

    /// Not Custom.
    explicit ZoomCurve(Shape shape)
        : m_shape(shape)
    {
    }

    explicit ZoomCurve(const Points &points)
        : m_shape(Shape::Custom)
        , m_points(points.valid())
        , m_table(kCells + 1)
    {
        // The height at even distances, and the area up to each of them.
        double low = 0.0;
        for (std::size_t i = 0; i <= kCells; ++i) {
            const double x = static_cast<double>(i) / kCells;
            double high = 1.0;
            for (int step = 0; step < 40; ++step) {
                const double middle = (low + high) * 0.5;
                (bezier(middle, 0.0, m_points.x1, m_points.x2, 1.0) < x ? low : high) = middle;
            }
            // A curve that is upright at an end has every height there.
            const double t = i == 0 ? 0.0 : i == kCells ? 1.0 : high;
            m_table[i].height = bezier(t, 1.0, m_points.y1, m_points.y2, 0.0);
            if (i > 0) {
                m_table[i].area = m_table[i - 1].area + (m_table[i - 1].height + m_table[i].height) * 0.5 * kCellWidth;
            }
        }
    }

    [[nodiscard]] Shape shape() const
    {
        return m_shape;
    }

    [[nodiscard]] const Points &points() const
    {
        return m_points;
    }

    /// One width in pixels.
    [[nodiscard]] double widthFor(double spread, double iconSize, double spacing) const
    {
        return spread * (m_shape == Shape::Bell ? iconSize : iconSize + spacing);
    }

    /// Height at @p distance widths from the pointer, 0 to 1.
    [[nodiscard]] double height(double distance) const
    {
        const double u = std::abs(distance);
        if (m_shape == Shape::Bell) {
            return std::exp(-u * u);
        }
        if (u >= kEnd) {
            return 0.0;
        }
        switch (m_shape) {
        case Shape::Dome:
            return std::cos(std::numbers::pi / 2.0 * u / kEnd);
        case Shape::Straight:
            return 1.0 - u / kEnd;
        default:
            const auto [cell, part] = cellAt(u);
            return std::lerp(m_table[cell].height, m_table[cell + 1].height, part);
        }
    }

    /// Area under one side of the curve, in widths.
    [[nodiscard]] double sideArea() const
    {
        switch (m_shape) {
        case Shape::Dome:
            return 2.0 / std::numbers::pi * kEnd;
        case Shape::Straight:
            return kEnd / 2.0;
        case Shape::Custom:
            return m_table.back().area;
        case Shape::Bell:
            break;
        }
        return 0.5 / std::numbers::inv_sqrtpi;
    }

    /// Share of sideArea() between the pointer and @p distance widths from it;
    /// negative before the pointer.
    [[nodiscard]] double areaShare(double distance) const
    {
        if (m_shape == Shape::Bell) {
            return std::erf(distance);
        }
        const double u = std::min(std::abs(distance), kEnd);
        double share = 1.0;
        if (u < kEnd) {
            switch (m_shape) {
            case Shape::Dome:
                share = std::sin(std::numbers::pi / 2.0 * u / kEnd);
                break;
            case Shape::Straight:
                share = u / kEnd * (2.0 - u / kEnd);
                break;
            default:
                const auto [cell, part] = cellAt(u);
                const Sample &from = m_table[cell];
                const Sample &to = m_table[cell + 1];
                share = (from.area + (from.height + std::lerp(from.height, to.height, part)) * 0.5 * part * kCellWidth) / sideArea();
            }
        }
        return std::copysign(share, distance);
    }

    /// How far from the pointer, in widths, the curve has fallen to @p height
    /// (above 0, up to 1).
    [[nodiscard]] double distanceAt(double height) const
    {
        double low = 0.0;
        double high = m_shape == Shape::Bell ? 6.0 : kEnd;
        for (int step = 0; step < 48; ++step) {
            const double middle = (low + high) * 0.5;
            (this->height(middle) > height ? low : high) = middle;
        }
        return high;
    }

    /// The Custom curve closest to this one at the same spread.
    [[nodiscard]] Points fittedPoints(double iconSize, double spacing) const
    {
        if (m_shape == Shape::Custom) {
            return m_points;
        }
        const double widths = kEnd * (iconSize + spacing) / widthFor(1.0, iconSize, spacing);
        const auto error = [&](const Points &p) {
            constexpr int samples = 96;
            double sum = 0.0;
            double previous = 0.0;
            for (int i = 1; i <= samples; ++i) {
                const double t = static_cast<double>(i) / samples;
                const double x = bezier(t, 0.0, p.x1, p.x2, 1.0);
                const double miss = bezier(t, 1.0, p.y1, p.y2, 0.0) - height(x * widths);
                sum += miss * miss * (x - previous);
                previous = x;
            }
            return sum;
        };
        Points best{0.35, 1.0, 0.4, 0.0};
        double least = error(best);
        for (double step = 0.16; step > 0.001;) {
            bool improved = false;
            for (double Points::*value : {&Points::x1, &Points::y1, &Points::x2, &Points::y2}) {
                for (const double change : {step, -step}) {
                    Points candidate = best;
                    candidate.*value += change;
                    candidate = candidate.valid();
                    if (const double found = error(candidate); found < least) {
                        least = found;
                        best = candidate;
                        improved = true;
                    }
                }
            }
            step *= improved ? 1.0 : 0.5;
        }
        return best;
    }

private:
    static constexpr std::size_t kCells = 256;
    static constexpr double kCellWidth = kEnd / kCells;

    struct Sample {
        double height = 0.0;
        double area = 0.0;
    };
    struct Place {
        std::size_t cell;
        double part;
    };

    [[nodiscard]] static Place cellAt(double distance)
    {
        const double at = distance / kCellWidth;
        const std::size_t cell = std::min(static_cast<std::size_t>(at), kCells - 1);
        return {cell, at - static_cast<double>(cell)};
    }

    [[nodiscard]] static double bezier(double t, double from, double first, double second, double to)
    {
        const double s = 1.0 - t;
        return s * s * s * from + 3.0 * s * s * t * first + 3.0 * s * t * t * second + t * t * t * to;
    }

    Shape m_shape = Shape::Bell;
    Points m_points;
    std::vector<Sample> m_table; ///< Custom only
};

} // namespace krema
