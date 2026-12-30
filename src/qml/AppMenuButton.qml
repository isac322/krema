// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// The dock's app menu button: looks and zooms like a DockItem, but is no task.
// It stays out of the task model, so task indices, shortcuts, reordering and
// drops never see it. main.qml does its hover and click handling.
DockCell {
    id: button

    property bool isKeyboardFocused: false
    /// Shift along the dock from the shared zoom layout.
    property real currentOffset: 0.0
    /// Fixed shift past the pinned/running separator slot.
    property real restOffset: 0
    /// Rest centre along the dock, in dockPanel coordinates.
    property real itemCenterX: 0

    readonly property string displayName: i18n("App Menu")
    readonly property int _dotSize: 4
    readonly property real _dotInset: Math.round((_indicatorSpace - _dotSize) / 2)

    signal activated()

    primaryTranslate: currentOffset + restOffset
    shadowedIcon: icon
    shadowOpacity: shadowLayer ? opacity * icon.opacity : 1

    Accessible.role: Accessible.Button
    Accessible.name: displayName
    Accessible.description: AppMenu.open ? i18nc("@action:button the app launcher", "Open") : ""
    Accessible.focusable: true
    Accessible.focused: isKeyboardFocused
    Accessible.onPressAction: button.activated()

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

    DockIcon {
        id: icon
        name: button.displayName
        x: DockView.edge === 2 ? button._indicatorSpace : 0
        y: DockView.edge === 0 ? button._indicatorSpace : 0
        width: button.iconSize
        height: button.iconSize
        source: "image://icon/" + AppMenu.iconName + "?v=" + DockView.iconCacheVersion
        pixels: button.iconPixels
        opacity: button.opaqueWhenLarge(stateOpacity)
        property real stateOpacity: AppMenu.open ? DockSettings.iconOpacityActive : DockSettings.iconOpacityInactive
        Behavior on stateOpacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }
        Accessible.ignored: true
    }

    // Marks the open menu like the active window's dot.
    Rectangle {
        id: dot
        // Fills no more than the indicator space, measured from the icon.
        transform: Scale {
            origin.x: DockView.edge === 2 ? icon.x - dot.x
                : DockView.edge === 3 ? icon.width - dot.x : dot.width / 2
            origin.y: DockView.edge === 0 ? icon.y - dot.y
                : DockView.edge === 1 ? icon.height - dot.y : dot.height / 2
            xScale: button.indicatorScale
            yScale: xScale
        }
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
