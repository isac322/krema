// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QMargins>
#include <QRect>
#include <QSize>

#include <algorithm>

namespace krema
{

/// Input of placePopup(). Lengths run along the dock, depths away from its edge.
struct PopupPlacementParams {
    int edge = 1; ///< 0=Top, 1=Bottom, 2=Left, 3=Right
    QSize outputSize;
    int dockLength = 0; ///< Extent of the dock surface along the edge
    double anchorCenter = 0; ///< Centre to align with, in dock surface coordinates
    int dockDepth = 0; ///< Depth of the visible dock, measured from its surface's edge
    int reservedDepth = 0; ///< Part of dockDepth the compositor already keeps the popup out of
    int gap = 0; ///< Distance between dock and popup
    int shadow = 0; ///< Room for the shadow around the popup
    QSize preferredSize; ///< Popup size without the shadow
};

struct PopupPlacement {
    QSize surfaceSize;
    QRect popupRect; ///< In surface coordinates
    /// Layer-shell margins for a surface anchored to the dock's edge and to the
    /// start (left or top) of the dock's axis.
    QMargins margins;
};

/// Place a popup surface beside the dock, centred on @p anchorCenter and kept
/// on the output. The surface adds room for the shadow, clipped at the output
/// and at the dock's edge so that it needs no negative margins.
[[nodiscard]] inline PopupPlacement placePopup(const PopupPlacementParams &p)
{
    const bool vertical = p.edge >= 2;
    const int screenGap = std::max(p.gap, 0);
    const int outputDepth = vertical ? p.outputSize.width() : p.outputSize.height();
    const int preferredLength = vertical ? p.preferredSize.height() : p.preferredSize.width();
    const int preferredDepth = vertical ? p.preferredSize.width() : p.preferredSize.height();

    const int length = std::clamp(preferredLength, 1, std::max(1, p.dockLength - 2 * screenGap));
    const int nearDepth = p.dockDepth + p.gap;
    const int depth = std::clamp(preferredDepth, 1, std::max(1, outputDepth - nearDepth - screenGap));
    const int start = std::clamp(qRound(p.anchorCenter - length / 2.0), screenGap, std::max(screenGap, p.dockLength - screenGap - length));

    // Shadow room on each side of the popup.
    const int before = std::min(p.shadow, start);
    const int after = std::clamp(p.dockLength - start - length, 0, p.shadow);
    const int inner = std::clamp(nearDepth - p.reservedDepth, 0, p.shadow); // towards the dock
    const int outer = std::clamp(outputDepth - nearDepth - depth, 0, p.shadow);

    const int axisMargin = start - before;
    const int edgeMargin = nearDepth - p.reservedDepth - inner;
    const int surfaceLength = before + length + after;
    const int surfaceDepth = inner + depth + outer;

    switch (p.edge) {
    case 0:
        return {{surfaceLength, surfaceDepth}, {before, inner, length, depth}, {axisMargin, edgeMargin, 0, 0}};
    case 2:
        return {{surfaceDepth, surfaceLength}, {inner, before, depth, length}, {edgeMargin, axisMargin, 0, 0}};
    case 3:
        return {{surfaceDepth, surfaceLength}, {outer, before, depth, length}, {0, axisMargin, edgeMargin, 0}};
    default:
        return {{surfaceLength, surfaceDepth}, {before, outer, length, depth}, {axisMargin, 0, 0, edgeMargin}};
    }
}

} // namespace krema
