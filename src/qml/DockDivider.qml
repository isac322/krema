// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "dividers.js" as Dividers

/**
 * Line between two zones of the dock, in the middle between the drawn edges of
 * its neighbors. The zoom moves it along the dock and changes nothing else. It
 * is no dock item and no keyboard stop.
 */
Rectangle {
    id: divider

    /// Root of main.qml, and its Repeater of dock items.
    required property Item dock
    required property Repeater items
    /// Entry behind the line (see _entryItem()), -1 for none.
    property int boundary: -1
    /// In front of what is at the end of the dock, instead of the running apps.
    property bool atEnd: false
    /// Space it takes between its neighbors.
    property real space: 0
    /// Place of the panel, and device pixels per logical pixel along and
    /// across the dock.
    property point origin: Qt.point(0, 0)
    property size pixels: Qt.size(1, 1)

    z: -0.5
    antialiasing: false
    readonly property bool _bare: DockView.backgroundStyleType === 1
    color: _bare ? Dividers.bareInk
        : Dividers.ink(Kirigami.ColorUtils.brightnessForColor(DockView.backgroundColor) === Kirigami.ColorUtils.Dark)

    Rectangle {
        visible: divider._bare
        antialiasing: false
        x: DockView.isVertical ? 0 : parent.width
        y: DockView.isVertical ? parent.height : 0
        width: parent.width
        height: parent.height
        color: Dividers.bareEdge
    }

    readonly property Item itemBefore: {
        let revision = items.layoutRevision + items.count // itemAt() is not observable
        return boundary > 0 ? dock._entryItem(boundary - 1) : null
    }
    readonly property Item itemBehind: {
        let revision = items.layoutRevision + items.count
        return boundary > 0 ? dock._entryItem(boundary) : null
    }

    // Drawn edges of the neighbors. Icons that magnify in place leave it alone.
    function _edge(item, side) {
        if (!item) return 0
        const scale = DockSettings.zoomStyle === 1 ? 1 : item.currentScale
        return item.itemCenterX + item.currentOffset + side * dock._iconSize * scale / 2
    }
    readonly property real _start: _edge(itemBefore, 1)
    readonly property real _end: _edge(itemBehind, -1)
    readonly property real primaryCenter: (_start + _end) / 2 + gapShift

    // Moves with the icons that make room for the dragged one, or that
    // close its gap toward the middle once it is off the dock.
    property real gapShift: {
        const source = dock._dragSourceIndex
        if (dock._dragOutside) return source < boundary ? -dock._slotPitch / 2 : dock._slotPitch / 2
        // Only Trash changes sides. Dropped right at the boundary, it joins the
        // pinned apps.
        if (atEnd || source < 0 || source !== DockModel.trashIndex) return 0
        if (source < boundary) return dock._dragTargetIndex >= boundary ? -dock._slotPitch : 0
        return dock._dragTargetIndex <= boundary ? dock._slotPitch : 0
    }
    Behavior on gapShift {
        enabled: !divider.dock._dropping
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
    }

    readonly property real secondaryCenter: {
        if (!itemBefore) return 0
        // Half an icon inside the end away from the screen edge.
        const span = dock._secondarySpan(itemBefore, 1)
        return DockView.edge === 1 || DockView.edge === 3 ? span.near + dock._iconSize / 2 : span.far - dock._iconSize / 2
    }

    /// Whether the point, along the dock and across it in panel coordinates, is
    /// on the line or in the space around it that belongs to no icon.
    function isAt(along, across) {
        if (!visible || across < 0 || across > dock._iconSize + 2 * Kirigami.Units.largeSpacing) return false
        // Icons that magnify in place can cover the line.
        const covers = item => Math.abs(along - item.itemCenterX - item.currentOffset) <= dock._iconSize * item.currentScale / 2
        return !covers(itemBefore) && !covers(itemBehind)
            && Math.abs(along - primaryCenter) <= Math.max(4, Math.min(space / 2, Kirigami.Units.gridUnit))
    }

    // On whole device pixels: a thin line between two of them would be blurred.
    function _aligned(position, offset, scale) {
        return Math.round((offset + position) * scale) / scale - offset
    }
    readonly property real _pixels: DockView.isVertical ? pixels.height : pixels.width
    readonly property real thickness: Math.max(1, Math.round(_pixels)) / _pixels

    visible: itemBefore !== null && itemBehind !== null
    width: DockView.isVertical ? dock._iconSize : thickness
    height: DockView.isVertical ? thickness : dock._iconSize
    x: _aligned((DockView.isVertical ? secondaryCenter : primaryCenter) - width / 2, origin.x, pixels.width)
    y: _aligned((DockView.isVertical ? primaryCenter : secondaryCenter) - height / 2, origin.y, pixels.height)
    Accessible.role: Accessible.Separator
    Accessible.focusable: false
    Accessible.ignored: !visible
}
