// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * A folder as a fan: its first entries rise from the folder's icon in a slight
 * arc, each with its name beside it. The last place leads to the file manager.
 * For docks at the top and the bottom; at the sides names would cover icons.
 */
Item {
    id: fan

    /// StackPopup.qml's root.
    required property Item popup
    /// Centre of the folder's icon in this item.
    property real anchor: width / 2
    /// Names stand on the right and the fan bends to the left.
    property bool mirrored: false
    /// 0 at the folder's icon, 1 open.
    property real progress: 1

    readonly property real iconSize: Kirigami.Units.iconSizes.large
    readonly property real pitch: iconSize + Kirigami.Units.largeSpacing
    readonly property real nameWidth: Kirigami.Units.gridUnit * 13
    readonly property real gap: Kirigami.Units.largeSpacing
    /// Entries that fit, with the last place left to the file manager.
    readonly property int capacity: Math.max(1, Math.min(10, Math.floor(popup.room.height / pitch) - 1))
    readonly property int shown: Math.min(popup.contents.count, capacity)
    readonly property bool downwards: DockView.edge === 0

    function drift(place) { return place * place * 0.6 }

    // As wide to both sides of the icon as the names need, so that it can be
    // centred there.
    readonly property real _reach: nameWidth + gap + iconSize / 2
    implicitWidth: 2 * _reach
    implicitHeight: (shown + 1) * pitch

    /// What takes input: the names and icons, not the empty half beside them.
    readonly property rect area: {
        const bend = drift(shown) + iconSize / 2
        const start = mirrored ? anchor - bend : anchor - _reach
        return Qt.rect(start, 0, _reach + bend, height)
    }

    component Place: Item {
        id: place

        property int row
        property string name
        property bool current: fan.popup.current === row && !fan.popup.managerSelected
        /// How far along the way out of the folder's icon.
        readonly property real eased: fan.progress
        default property alias picture: holder.data
        property alias dragPicture: holder

        readonly property real _restX: fan.anchor + (fan.mirrored ? -1 : 1) * fan.drift(row)
        readonly property real _fromDock: (row + 0.5) * fan.pitch * eased - (1 - eased) * fan.iconSize / 2
        x: fan.anchor + (_restX - fan.anchor) * eased - width / 2
        y: (fan.downwards ? _fromDock : fan.height - _fromDock) - height / 2
        z: -row
        width: fan.iconSize
        height: fan.iconSize
        opacity: Math.min(1, eased * 1.6)

        Accessible.role: Accessible.ListItem
        Accessible.name: name
        Accessible.selectable: true
        Accessible.selected: current
        Accessible.focusable: true
        Accessible.focused: current && fan.popup.activeFocus
        Accessible.onPressAction: row === fan.shown ? DockStack.openInFileManager() : fan.popup.activate(row)

        Item {
            id: holder
            anchors.fill: parent
            scale: (0.5 + 0.5 * place.eased) * (place.current ? 1.08 : 1)
            Behavior on scale {
                enabled: fan.progress === 1
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }
        }
        Kirigami.ShadowedRectangle {
            id: plate
            anchors.verticalCenter: parent.verticalCenter
            x: fan.mirrored ? parent.width + fan.gap : -fan.gap - width
            width: Math.min(fan.nameWidth, Math.ceil(label.implicitWidth) + height)
            height: label.implicitHeight + Kirigami.Units.smallSpacing * 2
            radius: height / 2
            opacity: Math.max(0, place.eased * 2 - 1)
            Kirigami.Theme.colorSet: place.current ? Kirigami.Theme.Selection : Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
            shadow.size: Kirigami.Units.largeSpacing
            shadow.yOffset: 1
            shadow.color: Qt.alpha("black", 0.3)

            QQC2.Label {
                id: label
                anchors.centerIn: parent
                width: Math.min(implicitWidth, fan.nameWidth - parent.height)
                text: place.name
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: Kirigami.Theme.textColor
                Accessible.ignored: true
            }
        }
    }

    Repeater {
        model: fan.visible ? fan.shown : 0

        Place {
            id: slot
            required property int index
            // Follows every change of the folder.
            readonly property var entry: fan.popup.contents.revision, fan.popup.contents.entry(index)

            row: index
            name: entry.display ?? ""

            StackIcon {
                id: icon
                size: fan.iconSize
                iconName: slot.entry.iconName ?? ""
                preview: slot.entry.preview ?? ""
            }
            StackMouse {
                parent: slot
                // The name counts as well.
                anchors.leftMargin: fan.mirrored ? 0 : -fan.gap - fan.nameWidth
                anchors.rightMargin: fan.mirrored ? -fan.gap - fan.nameWidth : 0
                popup: fan.popup
                row: slot.index
                picture: icon
            }
        }
    }
    Place {
        id: rest
        readonly property int hidden: fan.popup.contents.count - fan.shown

        row: fan.shown
        current: fan.popup.managerSelected
        name: fan.popup.contents.cut ? i18nc("@action:button", "More in File Manager")
            : hidden > 0 ? i18ncp("@action:button files that do not fit", "%1 More in File Manager", "%1 More in File Manager", hidden)
                         : i18nc("@action:button", "Open in File Manager")

        Rectangle {
            anchors.centerIn: parent
            width: Math.round(fan.iconSize * 0.75)
            height: width
            radius: width / 2
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)

            Kirigami.Icon {
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.smallMedium
                height: width
                source: "system-file-manager"
                fallback: "folder-open-symbolic"
                Accessible.ignored: true
            }
        }
        MouseArea {
            parent: rest
            anchors.fill: parent
            anchors.leftMargin: fan.mirrored ? 0 : -fan.gap - fan.nameWidth
            anchors.rightMargin: fan.mirrored ? -fan.gap - fan.nameWidth : 0
            hoverEnabled: true
            onPositionChanged: mouse => fan.popup.hover(rest.row, mapToItem(fan.popup, mouse.x, mouse.y))
            onClicked: if (DockStack.open) DockStack.openInFileManager()
        }
    }
}
