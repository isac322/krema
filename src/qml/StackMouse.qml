// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import com.bhyoo.krema 1.0

/**
 * The pointer on an entry of a folder popup: hover, click, and dragging the
 * entry out.
 */
MouseArea {
    id: area

    /// StackPopup.qml's root.
    required property Item popup
    required property int row
    /// What follows the pointer in a drag.
    required property Item picture

    property point _pressPoint
    // The file under the pointer when it was pressed. Another one can have its
    // row by the time it moves or is released.
    property string _token
    property bool _draggable: false
    property bool _dragged: false

    anchors.fill: parent
    hoverEnabled: true

    onPositionChanged: mouse => {
        if (_draggable && Math.hypot(mouse.x - _pressPoint.x, mouse.y - _pressPoint.y) >= Application.styleHints.startDragDistance) {
            _draggable = false
            _dragged = true
            popup.dragOut(_token, picture, mapToItem(picture, _pressPoint.x, _pressPoint.y))
        } else if (!pressed) {
            popup.hover(row, mapToItem(popup, mouse.x, mouse.y))
        }
    }
    onPressed: mouse => {
        _token = popup.contents.token(row)
        // A finger scrolls instead.
        _draggable = mouse.source === Qt.MouseEventNotSynthesized
        _dragged = false
        preventStealing = _draggable
        _pressPoint = Qt.point(mouse.x, mouse.y)
        popup.current = row
    }
    onReleased: _draggable = false
    onCanceled: _draggable = false
    onClicked: if (!_dragged && DockStack.open) DockStack.activate(_token)
}
