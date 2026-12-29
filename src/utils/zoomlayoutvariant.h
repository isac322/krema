// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "zoomcalculator.h"

#include <QList>
#include <QVariantList>
#include <QVariantMap>

namespace krema
{

/// The control points of the ZoomCurve setting, which holds x1, y1, x2, y2 in
/// percent. Without all four, those closest to Bell.
[[nodiscard]] inline ZoomCurve::Points zoomCurvePoints(const QList<int> &percent)
{
    if (percent.size() != 4) {
        return {0.35, 0.9, 0.36, 0.05};
    }
    return ZoomCurve::Points{percent[0] / 100.0, percent[1] / 100.0, percent[2] / 100.0, percent[3] / 100.0}.valid();
}

/// The ZoomCurve setting for control points.
[[nodiscard]] inline QList<int> zoomCurvePercent(const ZoomCurve::Points &points)
{
    const auto percent = [](double value) {
        return static_cast<int>(std::lround(value * 100.0));
    };
    return {percent(points.x1), percent(points.y1), percent(points.x2), percent(points.y2)};
}

/// The zoom curve of the ZoomShape and ZoomCurve settings; unknown
/// shapes fall back to Bell. The last Custom curve is kept, because the layout
/// asks for it in every frame and making its table takes longer than that. For
/// the GUI thread.
[[nodiscard]] inline const ZoomCurve &zoomCurveFor(int shape, const QList<int> &points)
{
    static const std::array named{ZoomCurve(ZoomCurve::Shape::Bell), ZoomCurve(ZoomCurve::Shape::Dome), ZoomCurve(ZoomCurve::Shape::Straight)};
    if (shape != static_cast<int>(ZoomCurve::Shape::Custom)) {
        return named[shape > 0 && shape < static_cast<int>(named.size()) ? static_cast<std::size_t>(shape) : 0];
    }
    static ZoomCurve custom(zoomCurvePoints(points));
    if (const ZoomCurve::Points wanted = zoomCurvePoints(points); custom.points() != wanted) {
        custom = ZoomCurve(wanted);
    }
    return custom;
}

/// QML-facing form of computeDockZoom(): same arguments, result as a
/// QVariantMap (see DockView::zoomLayout and SettingsWindow::zoomLayout).
/// @p style is a krema::ZoomStyle int (0=Parabolic, 1=InPlace);
/// unknown values fall back to Parabolic. @p spread, @p shape and
/// @p points are the zoom curve, see zoomCurveFor(). @p boundary is the first item
/// in the second zone, or -1 when no separator is present. @p boundaryGap
/// is the fixed extra primary-axis gap inserted before it, and @p endGap that
/// before @p endBoundary, for a second divider.
/// minEdge/maxEdge bound the grown background (pass -Infinity/Infinity for
/// no bound).
/// Returns keys: scales, offsets (QVariantList of double), leadingGrowth
/// and trailingGrowth (double).
[[nodiscard]] inline QVariantMap zoomLayoutVariant(int count,
                                                   qreal restStart,
                                                   qreal iconSize,
                                                   qreal spacing,
                                                   int boundary,
                                                   qreal boundaryGap,
                                                   qreal restBackgroundStart,
                                                   qreal restBackgroundEnd,
                                                   qreal maxZoomFactor,
                                                   int style,
                                                   qreal spread,
                                                   int shape,
                                                   const QList<int> &points,
                                                   bool active,
                                                   qreal cursor,
                                                   qreal minEdge,
                                                   qreal maxEdge,
                                                   int endBoundary = -1,
                                                   qreal endGap = 0.0)
{
    // Unknown values fall back to the default, Parabolic.
    const ZoomStyle zoomStyle = style == static_cast<int>(ZoomStyle::InPlace) ? ZoomStyle::InPlace : ZoomStyle::Parabolic;
    const DockZoomLayout layout = computeDockZoom(count,
                                                  restStart,
                                                  iconSize,
                                                  spacing,
                                                  boundary,
                                                  boundaryGap,
                                                  restBackgroundStart,
                                                  restBackgroundEnd,
                                                  maxZoomFactor,
                                                  zoomStyle,
                                                  active,
                                                  cursor,
                                                  minEdge,
                                                  maxEdge,
                                                  spread,
                                                  {.first = endBoundary, .extra = endGap},
                                                  zoomCurveFor(shape, points));

    QVariantList scales;
    scales.reserve(static_cast<qsizetype>(layout.scales.size()));
    for (double scale : layout.scales) {
        scales.append(scale);
    }
    QVariantList offsets;
    offsets.reserve(static_cast<qsizetype>(layout.offsets.size()));
    for (double offset : layout.offsets) {
        offsets.append(offset);
    }

    return {
        {QStringLiteral("scales"), scales},
        {QStringLiteral("offsets"), offsets},
        {QStringLiteral("leadingGrowth"), layout.leadingGrowth},
        {QStringLiteral("trailingGrowth"), layout.trailingGrowth},
    };
}

} // namespace krema
