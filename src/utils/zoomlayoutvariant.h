// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "zoomcalculator.h"

#include <QVariantList>
#include <QVariantMap>

#include <vector>

namespace krema
{

/// QML-facing form of computeDockZoom(): same arguments, result as a
/// QVariantMap (see DockView::zoomLayout and SettingsWindow::zoomLayout).
/// @p style is a krema::ZoomStyle int (0=Parabolic, 1=InPlace);
/// unknown values fall back to Parabolic. @p boundary is the first item
/// in the second zone, or -1 when no separator is present. @p boundaryGap
/// is the fixed extra primary-axis gap inserted before it.
/// minEdge/maxEdge bound the grown background (pass -Infinity/Infinity for
/// no bound).
/// Returns keys: scales, offsets (QVariantList of double), leadingGrowth
/// and trailingGrowth (double).
[[nodiscard]] inline QVariantMap zoomLayoutVariant(int count,
                                                   qreal restStart,
                                                   qreal iconSize,
                                                   qreal spacing,
                                                   const std::vector<ZoomGap> &gaps,
                                                   qreal restBackgroundStart,
                                                   qreal restBackgroundEnd,
                                                   qreal maxZoomFactor,
                                                   int style,
                                                   bool active,
                                                   qreal cursor,
                                                   qreal minEdge,
                                                   qreal maxEdge)
{
    // Unknown values fall back to the default, Parabolic.
    const ZoomStyle zoomStyle = style == static_cast<int>(ZoomStyle::InPlace) ? ZoomStyle::InPlace
        : style == static_cast<int>(ZoomStyle::MacOS)                         ? ZoomStyle::MacOS
                                                                              : ZoomStyle::Parabolic;
    const DockZoomLayout layout = computeDockZoom(count,
                                                  restStart,
                                                  iconSize,
                                                  spacing,
                                                  gaps,
                                                  restBackgroundStart,
                                                  restBackgroundEnd,
                                                  maxZoomFactor,
                                                  zoomStyle,
                                                  active,
                                                  cursor,
                                                  minEdge,
                                                  maxEdge);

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

/// Single-separator form: @p boundary is the first item in the second zone
/// (or -1) and @p boundaryGap its fixed extra gap.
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
                                                   bool active,
                                                   qreal cursor,
                                                   qreal minEdge,
                                                   qreal maxEdge)
{
    std::vector<ZoomGap> gaps;
    if (boundary >= 0) {
        gaps.push_back({boundary, boundaryGap});
    }
    return zoomLayoutVariant(count,
                             restStart,
                             iconSize,
                             spacing,
                             gaps,
                             restBackgroundStart,
                             restBackgroundEnd,
                             maxZoomFactor,
                             style,
                             active,
                             cursor,
                             minEdge,
                             maxEdge);
}

/// Converts QML's list of {index, size} maps into ZoomGap entries.
[[nodiscard]] inline std::vector<ZoomGap> zoomGapsFromVariant(const QVariantList &list)
{
    std::vector<ZoomGap> gaps;
    gaps.reserve(static_cast<std::size_t>(list.size()));
    for (const QVariant &entry : list) {
        const QVariantMap map = entry.toMap();
        gaps.push_back({map.value(QStringLiteral("index"), -1).toInt(), map.value(QStringLiteral("size"), 0.0).toDouble()});
    }
    return gaps;
}

} // namespace krema
