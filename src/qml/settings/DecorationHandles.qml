// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "../decorationlayout.js" as Layout

// Hands on the decorations of a stage's icon. Every decoration `icon` draws
// can be clicked to select it, dragged to a slot around the icon, and dragged
// off the icon to hide it. The setting follows the drag, so the dock does too;
// Escape puts everything back. Keyboard: arrow keys go from slot to slot,
// Delete hides.
//
// Lies over `icon` and shares its parent, the miniature screen.
Item {
    id: root

    /// The DecorationLayer (MiniDockDecorations) of the icon.
    required property Item icon
    /// { kind, name, icon } per decoration, in the order of the Tab key.
    required property var parts
    /// Kind of the decoration being edited.
    property int selected: Decoration.Badge
    /// Kind being dragged, or -1.
    property int dragged: -1
    readonly property bool leaving: dragged >= 0 && _candidate === -1

    signal picked(int kind)

    readonly property real _scale: icon.scale
    readonly property real _cell: icon.iconSize * _scale
    readonly property real _cellX: icon.x + icon.cellX * _scale
    readonly property real _cellY: icon.y + icon.cellY * _scale

    property point _pointer: Qt.point(0, 0)
    property string _pressSpec
    property int _pressSlot: Decoration.Auto
    // What the stage shows of the miniature screen, at the start of a drag.
    property rect _visibleArea: Qt.rect(0, 0, 0, 0)
    // Slot under the dragged decoration; -1 is off the icon.
    property int _candidate: -1

    readonly property var _slotNames: [
        i18nc("@info place of a badge", "Follows the screen edge"),
        i18nc("@info place of a badge", "Top left"), i18nc("@info place of a badge", "Top"),
        i18nc("@info place of a badge", "Top right"), i18nc("@info place of a badge", "Left"),
        i18nc("@info place of a badge", "Right"), i18nc("@info place of a badge", "Bottom left"),
        i18nc("@info place of a badge", "Bottom"), i18nc("@info place of a badge", "Bottom right")
    ]
    readonly property var _columns: [0, 0, 1, 2, 0, 2, 0, 1, 2]
    readonly property var _rows: [0, 0, 0, 0, 1, 1, 2, 2, 2]

    // "Auto" sits beside the icon, on the side away from the screen edge.
    readonly property real _autoGap: Kirigami.Units.gridUnit * 1.6
    readonly property real _leaveDistance: _autoGap + autoTarget.height + Kirigami.Units.gridUnit

    function _resolved(kind) {
        return Layout.resolveSlot(kind, Decorations.at(kind).slot, icon.edge, Decorations.badge.slot)
    }

    function slotCenter(slot) {
        const at = [0.08, 0.5, 0.92]
        return Qt.point(_cellX + _cell * at[_columns[slot]], _cellY + _cell * at[_rows[slot]])
    }

    function _candidateAt(x, y, decoration) {
        const margin = Kirigami.Units.largeSpacing
        if (decoration.allowsSlot(Decoration.Auto) && x > autoTarget.x - margin && x < autoTarget.x + autoTarget.width + margin
                && y > autoTarget.y - margin && y < autoTarget.y + autoTarget.height + margin) {
            return Decoration.Auto
        }
        const dx = Math.max(_cellX - x, 0, x - _cellX - _cell)
        const dy = Math.max(_cellY - y, 0, y - _cellY - _cell)
        if (Math.hypot(dx, dy) > _leaveDistance) return -1
        let best = -1
        let bestDistance = Infinity
        for (let slot = Decoration.TopLeft; slot <= Decoration.BottomRight; ++slot) {
            const center = slotCenter(slot)
            const distance = Math.hypot(center.x - x, center.y - y)
            if (distance < bestDistance) {
                best = slot
                bestDistance = distance
            }
        }
        return best
    }

    function _begin(kind) {
        const decoration = Decorations.at(kind)
        _pressSpec = decoration.spec
        _pressSlot = decoration.slot
        let frame = root
        while (frame.parent && !frame.clip) frame = frame.parent
        _visibleArea = root.mapFromItem(frame, 0, 0, frame.width, frame.height)
        dragged = kind
    }

    function _drag(point) {
        const decoration = Decorations.at(dragged)
        _pointer = point
        _candidate = _candidateAt(point.x, point.y, decoration)
        if (_candidate >= 0) decoration.slot = _candidate
        decoration.shown = _candidate >= 0
    }

    function _end(keep) {
        if (dragged < 0) return
        const kind = dragged
        const decoration = Decorations.at(kind)
        if (!keep) {
            decoration.spec = _pressSpec
        } else if (_candidate < 0) {
            // Shown again, it returns to where it was taken from.
            decoration.slot = _pressSlot
            _announce(i18nc("@info:status %1 is a decoration", "%1 hidden", _name(kind)))
        } else {
            _announce(_slotNames[_candidate])
        }
        dragged = -1
        _candidate = -1
    }
    function _name(kind) {
        return parts.find(part => part.kind === kind)?.name ?? ""
    }

    function _announce(text) {
        root.Accessible.announce(text, Accessible.Polite)
    }

    function _step(kind, dx, dy) {
        const slot = _resolved(kind)
        let column = _columns[slot] + dx
        let row = _rows[slot] + dy
        // Over the middle of the icon to the other side.
        if (column === 1 && row === 1) {
            column += dx
            row += dy
        }
        if (column < 0 || column > 2 || row < 0 || row > 2) return
        for (let next = Decoration.TopLeft; next <= Decoration.BottomRight; ++next) {
            if (_columns[next] === column && _rows[next] === row) {
                Decorations.at(kind).slot = next
                _announce(_slotNames[next])
            }
        }
    }

    function hide(kind) {
        Decorations.at(kind).shown = false
        _announce(i18nc("@info:status %1 is a decoration", "%1 hidden", _name(kind)))
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: i18nc("@label", "Around the icon")

    // --- Slots, while something is dragged ---
    Repeater {
        model: 8

        Rectangle {
            id: marker

            required property int index
            readonly property int slot: index + 1
            readonly property point center: root.slotCenter(slot)
            readonly property bool target: root._candidate === slot
            readonly property bool free: {
                for (const part of root.parts) {
                    if (part.kind !== root.dragged && Decorations.at(part.kind).shown && root._resolved(part.kind) === slot) return false
                }
                return true
            }

            objectName: "slotMarker"
            width: Math.max(16, root._cell * 0.24)
            height: width
            radius: width / 2
            x: center.x - width / 2
            y: center.y - height / 2
            scale: target ? 1.25 : 1
            visible: opacity > 0
            opacity: root.dragged < 0 ? 0 : target ? 1 : free ? 0.9 : 0.35
            color: Qt.alpha(Kirigami.Theme.highlightColor, target ? 0.6 : free ? 0.3 : 0.1)
            // Dark outside, light inside: readable on any wallpaper.
            border.width: 1
            border.color: Qt.rgba(0, 0, 0, 0.5)
            Accessible.ignored: true

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
            Behavior on scale {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }

            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: width / 2
                color: "transparent"
                border.width: 1.5
                border.color: Qt.rgba(1, 1, 1, 0.9)
            }
        }
    }

    Rectangle {
        id: autoTarget

        readonly property bool offered: root.dragged >= 0 && Decorations.at(root.dragged).allowsSlot(Decoration.Auto)
        readonly property bool target: offered && root._candidate === Decoration.Auto
        readonly property color ink: target ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor

        objectName: "autoTarget"
        width: autoLabel.implicitWidth + height
        height: Math.round(Kirigami.Units.gridUnit * 1.6)
        radius: height / 2
        // On the small stage there is no room above or below the icon.
        readonly property real across: root.icon.edge === 0 ? root._cellY + root._cell + root._autoGap : root._cellY - root._autoGap - height
        readonly property bool beside: root.icon.edge < 2 && root.dragged >= 0
            && (across < root._visibleArea.y || across + height > root._visibleArea.y + root._visibleArea.height)

        x: beside ? root._cellX - root._autoGap - width
            : root.icon.edge === 2 ? root._cellX + root._cell + root._autoGap
            : root.icon.edge === 3 ? root._cellX - root._autoGap - width
            : root._cellX + (root._cell - width) / 2
        y: root.icon.edge < 2 && !beside ? across
            : root._cellY + (root._cell - height) / 2
        visible: opacity > 0
        opacity: offered ? 1 : 0
        color: target ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.backgroundColor, 0.9)
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.3)
        Accessible.ignored: true

        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }

        QQC2.Label {
            id: autoLabel
            anchors.centerIn: parent
            text: root._slotNames[0]
            color: autoTarget.ink
            Accessible.ignored: true
        }
    }

    // --- The decorations ---
    Repeater {
        model: root.parts

        Item {
            id: handle

            required property var modelData
            readonly property int kind: modelData.kind
            readonly property var decoration: Decorations.at(kind)
            readonly property bool current: root.selected === kind
            /// For SettingsPage.highlightSetting().
            readonly property string settingName: modelData.name
            readonly property var bounds: root.icon.decorationRect(kind)
            readonly property real reach: Kirigami.Units.smallSpacing * 1.5

            objectName: "decorationHandle"
            // Holds the pointer until the end of a drag, also while hidden.
            visible: root.dragged === kind || (bounds !== null && root.dragged < 0)
            x: bounds ? root.icon.x + bounds.x * root._scale - reach : 0
            y: bounds ? root.icon.y + bounds.y * root._scale - reach : 0
            width: bounds ? bounds.width * root._scale + 2 * reach : 0
            height: bounds ? bounds.height * root._scale + 2 * reach : 0
            // A small one stays reachable next to a large one.
            z: 1 / Math.max(1, width * height)
            activeFocusOnTab: true

            Accessible.role: Accessible.RadioButton
            Accessible.name: settingName
            Accessible.description: i18nc("@info:whatsthis %1 is a place around the icon", "%1. Arrow keys move it, Delete hides it.",
                                          root._slotNames[decoration.slot])
            Accessible.checkable: true
            Accessible.checked: current
            Accessible.focusable: true
            Accessible.onPressAction: root.picked(kind)
            Accessible.onToggleAction: root.picked(kind)

            Keys.onShortcutOverride: event => {
                event.accepted = root.dragged === kind && event.key === Qt.Key_Escape
            }
            Keys.onPressed: event => {
                event.accepted = true
                switch (event.key) {
                case Qt.Key_Left: root._step(kind, -1, 0); break
                case Qt.Key_Right: root._step(kind, 1, 0); break
                case Qt.Key_Up: root._step(kind, 0, -1); break
                case Qt.Key_Down: root._step(kind, 0, 1); break
                case Qt.Key_Home:
                    if (decoration.allowsSlot(Decoration.Auto)) decoration.slot = Decoration.Auto
                    break
                case Qt.Key_Delete:
                case Qt.Key_Backspace:
                    nextItemInFocusChain()?.forceActiveFocus(Qt.TabFocusReason)
                    root.hide(kind)
                    break
                case Qt.Key_Space:
                case Qt.Key_Return:
                case Qt.Key_Enter: root.picked(kind); break
                case Qt.Key_Escape:
                    event.accepted = root.dragged === kind
                    if (event.accepted) {
                        area.armed = false
                        root._end(false)
                    }
                    break
                default: event.accepted = false
                }
            }

            // Selection, hover and keyboard focus.
            Rectangle {
                anchors.fill: parent
                visible: root.dragged < 0 && (handle.current || area.containsMouse || handle.activeFocus)
                radius: Math.min(height / 2, Kirigami.Units.gridUnit)
                color: "transparent"
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.45)

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 1
                    radius: parent.radius - 1
                    color: "transparent"
                    border.width: handle.current || handle.activeFocus ? 2 : 1.5
                    border.color: handle.current || handle.activeFocus ? Kirigami.Theme.focusColor : Qt.rgba(1, 1, 1, 0.8)
                }
            }

            QQC2.ToolTip.text: settingName
            QQC2.ToolTip.visible: area.containsMouse && !area.pressed
            QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

            MouseArea {
                id: area

                // The press may still become or continue a drag.
                property bool armed: false
                property point pressPos: Qt.point(0, 0)

                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: root.dragged === handle.kind ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                onPressed: mouse => {
                    handle.forceActiveFocus(Qt.MouseFocusReason)
                    pressPos = mapToItem(root, mouse.x, mouse.y)
                    armed = true
                    root.picked(handle.kind)
                }
                onPositionChanged: mouse => {
                    if (!armed) return
                    const pos = mapToItem(root, mouse.x, mouse.y)
                    if (root.dragged < 0) {
                        if (Math.hypot(pos.x - pressPos.x, pos.y - pressPos.y) < Application.styleHints.startDragDistance) return
                        root._begin(handle.kind)
                    }
                    root._drag(pos)
                }
                onReleased: {
                    armed = false
                    root._end(true)
                }
                onCanceled: {
                    armed = false
                    root._end(false)
                }
            }
        }
    }

    // The dragged decoration under the pointer; the one on the icon already
    // shows where it would stay.
    Item {
        id: ghost

        visible: root.dragged >= 0

        Rectangle {
            readonly property var part: root.parts.find(entry => entry.kind === root.dragged) ?? null
            readonly property real margin: Kirigami.Units.smallSpacing

            objectName: "dragLabel"
            // Below the pointer, inside what the stage shows.
            x: Math.max(root._visibleArea.x + margin,
                Math.min(root._visibleArea.x + root._visibleArea.width - margin - width, root._pointer.x - width / 2))
            y: Math.max(root._visibleArea.y + margin,
                Math.min(root._visibleArea.y + root._visibleArea.height - margin - height, root._pointer.y + Kirigami.Units.gridUnit))
            width: ghostRow.implicitWidth + height
            height: Math.round(Kirigami.Units.gridUnit * 1.6)
            radius: height / 2
            color: root.leaving ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)

            Row {
                id: ghostRow

                readonly property color ink: root.leaving
                    ? Layout.ink(parent.color, Kirigami.ColorUtils.brightnessForColor(parent.color) === Kirigami.ColorUtils.Light)
                    : Kirigami.Theme.textColor

                anchors.centerIn: parent
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Kirigami.Units.iconSizes.small
                    height: width
                    isMask: true
                    color: ghostRow.ink
                    source: root.leaving ? "view-hidden-symbolic" : ghostRow.parent.part?.icon ?? ""
                }
                QQC2.Label {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.leaving ? i18nc("@info:status while dragging", "Release to hide") : ghostRow.parent.part?.name ?? ""
                    color: ghostRow.ink
                    Accessible.ignored: true
                }
            }
        }
    }
}
