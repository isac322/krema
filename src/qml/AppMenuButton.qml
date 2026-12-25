// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// The dock's app menu button: looks and zooms like a DockItem, but is no task.
// It stays out of the task model, so task indices, shortcuts, reordering and
// drops never see it. main.qml does its hover and click handling.
Item {
    id: button

    property bool isKeyboardFocused: false
    property int iconSize: 48
    property real maxZoomFactor: 1.6
    /// Zoom and shift along the dock from the shared zoom layout.
    property real currentScale: 1.0
    property real currentOffset: 0.0
    /// Fixed shift past the pinned/running separator slot.
    property real restOffset: 0
    /// Rest centre along the dock, in dockPanel coordinates.
    property real itemCenterX: 0

    readonly property string displayName: i18n("App Menu")
    // Same cell as DockItem: the icon plus the indicator strip at the screen edge.
    readonly property int _indicatorSpace: 4 + Kirigami.Units.smallSpacing
    readonly property int _dotSize: 4
    readonly property real _dotInset: Math.round((_indicatorSpace - _dotSize) / 2)

    signal activated()

    width: DockView.isVertical ? iconSize + _indicatorSpace : iconSize
    height: DockView.isVertical ? iconSize : iconSize + _indicatorSpace

    Accessible.role: Accessible.Button
    Accessible.name: displayName
    Accessible.description: AppMenu.open ? i18n("Open") : ""
    Accessible.focusable: true
    Accessible.focused: isKeyboardFocused
    Accessible.onPressAction: button.activated()

    transform: [
        Scale {
            origin.x: DockView.edge === 2 ? 0 : DockView.edge === 3 ? button.width : button.width / 2
            origin.y: DockView.edge === 0 ? 0 : DockView.edge === 1 ? button.height : button.height / 2
            xScale: button.currentScale
            yScale: button.currentScale
        },
        Translate {
            x: DockView.isVertical ? 0 : button.currentOffset + button.restOffset
            y: DockView.isVertical ? button.currentOffset + button.restOffset : 0
        }
    ]

    Rectangle {
        anchors.centerIn: icon
        width: icon.width + Kirigami.Units.smallSpacing * 2
        height: width
        radius: width / 2
        color: "transparent"
        border.color: Kirigami.Theme.focusColor
        border.width: 2
        visible: button.isKeyboardFocused
        Accessible.ignored: true
    }

    Image {
        id: icon
        x: DockView.edge === 2 ? button._indicatorSpace : 0
        y: DockView.edge === 0 ? button._indicatorSpace : 0
        width: button.iconSize
        height: button.iconSize
        source: "image://icon/" + AppMenu.iconName + "?v=" + DockView.iconCacheVersion
        sourceSize: Qt.size(Math.ceil(button.iconSize * button.maxZoomFactor),
                            Math.ceil(button.iconSize * button.maxZoomFactor))
        smooth: true
        opacity: AppMenu.open ? DockSettings.iconOpacityActive : DockSettings.iconOpacityInactive
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }
        Accessible.ignored: true
    }

    // Marks the open menu like the active window's dot.
    Rectangle {
        width: button._dotSize
        height: width
        radius: width / 2
        x: DockView.edge === 2 ? button._dotInset
            : DockView.edge === 3 ? button.width - width - button._dotInset
            : (button.width - width) / 2
        y: DockView.edge === 0 ? button._dotInset
            : DockView.edge === 1 ? button.height - height - button._dotInset
            : (button.height - height) / 2
        color: Kirigami.Theme.textColor
        opacity: AppMenu.open ? 0.8 : 0.0
        visible: opacity > 0
        Behavior on opacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }
        Accessible.ignored: true
    }
}
