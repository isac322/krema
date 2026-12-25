// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "utils/popupplacement.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using krema::placePopup;
using krema::PopupPlacement;
using krema::PopupPlacementParams;

namespace
{

PopupPlacementParams paramsFor(int edge)
{
    PopupPlacementParams p;
    p.edge = edge;
    p.outputSize = QSize(1600, 900);
    p.dockLength = edge < 2 ? 1600 : 900;
    p.anchorCenter = p.dockLength / 2.0;
    p.dockDepth = 92;
    p.gap = 8;
    p.shadow = 18;
    p.preferredSize = QSize(700, 500);
    return p;
}

/// Popup rectangle on the output, for a compositor that starts @p reserved
/// pixels away from the dock's edge.
QRect popupOnOutput(const PopupPlacementParams &p, const PopupPlacement &placed, int reserved = 0)
{
    const QSize size = placed.surfaceSize;
    QPoint origin(placed.margins.left(), placed.margins.top());
    switch (p.edge) {
    case 0:
        origin.ry() += reserved;
        break;
    case 1:
        origin.setY(p.outputSize.height() - reserved - placed.margins.bottom() - size.height());
        break;
    case 2:
        origin.rx() += reserved;
        break;
    case 3:
        origin.setX(p.outputSize.width() - reserved - placed.margins.right() - size.width());
        break;
    }
    return placed.popupRect.translated(origin);
}

} // namespace

TEST_CASE("The popup sits beside the dock on every edge", "[popupplacement]")
{
    const int edge = GENERATE(0, 1, 2, 3);
    // The space an always-visible dock reserves must not be counted twice.
    const int reserved = GENERATE(0, 92);
    CAPTURE(edge, reserved);
    PopupPlacementParams p = paramsFor(edge);
    p.reservedDepth = reserved;

    const PopupPlacement placed = placePopup(p);
    const QRect popup = popupOnOutput(p, placed, reserved);

    REQUIRE(popup.size() == p.preferredSize);
    const QRect expected = edge == 0 ? QRect(450, 100, 700, 500)
        : edge == 1                  ? QRect(450, 300, 700, 500)
        : edge == 2                  ? QRect(100, 200, 700, 500)
                                     : QRect(800, 200, 700, 500);
    REQUIRE(popup == expected);
}

TEST_CASE("The popup stays on the output next to the ends of the dock", "[popupplacement]")
{
    const int edge = GENERATE(0, 1, 2, 3);
    const bool atEnd = GENERATE(false, true);
    CAPTURE(edge, atEnd);
    PopupPlacementParams p = paramsFor(edge);
    p.anchorCenter = atEnd ? p.dockLength - 20 : 20;

    const PopupPlacement placed = placePopup(p);
    const QRect popup = popupOnOutput(p, placed);
    REQUIRE(QRect(QPoint(0, 0), p.outputSize).adjusted(8, 8, -8, -8).contains(popup));
    // The surface with the shadow does not spill over to a neighbouring output.
    const QMargins margins = placed.margins;
    REQUIRE(std::min({margins.left(), margins.top(), margins.right(), margins.bottom()}) >= 0);
    const int length = edge < 2 ? margins.left() + placed.surfaceSize.width() : margins.top() + placed.surfaceSize.height();
    REQUIRE(length <= p.dockLength);
}

TEST_CASE("The popup shrinks to a small output", "[popupplacement]")
{
    const int edge = GENERATE(0, 1, 2, 3);
    CAPTURE(edge);
    PopupPlacementParams p = paramsFor(edge);
    p.outputSize = QSize(640, 400);
    p.dockLength = edge < 2 ? 640 : 400;
    p.anchorCenter = p.dockLength / 2.0;

    const PopupPlacement placed = placePopup(p);
    const QRect popup = popupOnOutput(p, placed);
    REQUIRE(QRect(QPoint(0, 0), p.outputSize).adjusted(8, 8, -8, -8).contains(popup));
    REQUIRE(QRect(QPoint(0, 0), placed.surfaceSize).contains(placed.popupRect));
}
