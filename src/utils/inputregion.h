// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QRect>
#include <QRegion>

namespace krema
{

/// Thickness of the edge strip that reveals a hidden dock (and, in Follow
/// Active mode with the mouse trigger, moves the dock to that screen).
inline constexpr int kEdgeTriggerThickness = 4;

struct InputRegionParams {
    int surfaceWidth;
    int surfaceHeight;
    int panelX;
    int panelY;
    int panelWidth;
    int panelHeight;
    bool visible;
    int triggerStripHeight = kEdgeTriggerThickness;
    int margin = 4;
    int edge = 1; // 0=Top, 1=Bottom, 2=Left, 3=Right
    /// Depth of the band along the screen edge that other panels occupy
    /// (the dock is drawn past it). The dock's region and its trigger strip
    /// start past it so those panels keep their input.
    int edgeInset = 0;
    /// An external watcher (KWin script) reveals the dock from the outer
    /// screen edge, so the surface places no trigger strip of its own.
    bool externalEdgeTrigger = false;
    /// What takes input besides the panel, in surface coordinates: magnified
    /// icons as drawn and, while a preview is open, the way to its popup.
    QList<QRect> extraRects = {};
};

/// Compute the input region mask for the dock surface: the panel (with
/// @c margin) and @c extraRects. The transparent rest passes input through to
/// the windows below.
QRegion computeDockInputRegion(const InputRegionParams &p);

struct DockScreenRectParams {
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    int panelX; // surface-local; used along a horizontal edge
    int panelY; // surface-local; used along a vertical edge
    int panelWidth;
    int panelHeight;
    int edgeDistance; // from the screen edge to the dock at rest
    int edge; // 0=Top, 1=Bottom, 2=Left, 3=Right
};

/// Compute the screen rectangle of the dock panel at rest. The dock surface
/// spans its whole edge, so surface and screen coordinates agree along it.
QRect computeDockScreenRect(const DockScreenRectParams &p);

struct PreviewInputRegionParams {
    int surfaceWidth;
    int surfaceHeight;
    qreal contentX; // popup x along a horizontal dock (surface-local)
    qreal contentY; // popup y along a vertical dock (surface-local)
    qreal contentWidth;
    qreal contentHeight;
    qreal inset = 0; // between the popup and the surface's edge at the dock
    int edge; // 0=Top, 1=Bottom, 2=Left, 3=Right
};

/// Compute the input region mask for the visible preview popup.
/// The region is exactly the popup rectangle as placed by PreviewPopup.qml
/// (flush with the dock-side surface edge, centred along the dock axis), so
/// the transparent rest of the preview surface never takes pointer focus.
/// Never returns an empty region (an empty mask would accept ALL input).
QRegion computePreviewInputRegion(const PreviewInputRegionParams &p);

} // namespace krema
