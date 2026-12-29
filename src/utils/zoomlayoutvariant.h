// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "zoomcalculator.h"

#include <QVariantList>
#include <QVariantMap>
#include <QVector4D>

namespace krema
{

/// The control points of the ZoomCurveX1, Y1, X2 and Y2 settings. Without all
/// four, those closest to Bell.
[[nodiscard]] inline ZoomCurve::Points zoomCurvePoints(const QVector4D &points)
{
    if (points.x() < 0 || points.y() < 0 || points.z() < 0 || points.w() < 0) {
        return {0.35, 0.9, 0.36, 0.05};
    }
    return ZoomCurve::Points{points.x(), points.y(), points.z(), points.w()}.valid();
}

/// The zoom curve of the ZoomShape and ZoomCurveX1 to Y2 settings; unknown
/// shapes fall back to Bell. The last Custom curve is kept, because the layout
/// asks for it in every frame and making its table takes longer than that. For
/// the GUI thread.
[[nodiscard]] inline const ZoomCurve &zoomCurveFor(int shape, const QVector4D &points)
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
                                                   const QVector4D &points,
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
