// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * Face of a minimized window's dock item: a still picture of the window with
 * the icon of its application, or a large icon on a plate without a picture.
 */
Item {
    id: tile

    property Item dockItem: null

    readonly property var _model: dockItem?.model ?? null
    readonly property string picture: _model?.Picture ?? ""
    /// For the shadow, see DockIcon.
    readonly property string outlineSource: "image://window/plate/" + (_model?.Aspect ?? 0).toFixed(2) + "?"
    readonly property bool leaving: _model?.Leaving ?? false
    readonly property int _pixels: dockItem?.iconPixels ?? 0
    readonly property string _iconSource: {
        const name = _model?.AppIcon ?? ""
        return name.length > 0 ? "image://icon/" + name + "?v=" + DockView.iconCacheVersion : ""
    }
    readonly property bool _pictured: still.status === Image.Ready

    // It fills while the window flies in, and empties while it flies out.
    property real _presence: 0
    opacity: _presence
    states: State {
        when: tile.dockItem !== null && !tile.leaving
        PropertyChanges { tile._presence: 1 }
    }
    transitions: Transition {
        NumberAnimation {
            property: "_presence"
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
    }

    Item {
        id: frame

        readonly property rect place: DockModel.minimizedWindows.frame(Qt.rect(0, 0, tile.width, tile.height),
                                                                       tile._model?.Aspect ?? 0)
        readonly property real radius: DockModel.minimizedWindows.cornerRadius(Math.max(width, height))

        x: place.x
        y: place.y
        width: place.width
        height: place.height

        Rectangle {
            id: plate

            anchors.fill: parent
            radius: frame.radius
            color: Kirigami.Theme.backgroundColor
            Kirigami.Theme.colorSet: Kirigami.Theme.Button
            Kirigami.Theme.inherit: false
            visible: still.opacity < 1

            Image {
                anchors.centerIn: parent
                width: Math.min(parent.width, parent.height) * 0.72
                height: width
                source: tile._iconSource
                sourceSize: Qt.size(tile._pixels * 0.7, tile._pixels * 0.7)
                mipmap: true
            }
        }

        Image {
            id: still

            anchors.fill: parent
            source: tile.picture
            cache: false
            retainWhileLoading: true
            mipmap: true
            fillMode: Image.PreserveAspectCrop
            opacity: tile._pictured ? 1 : 0
            visible: opacity > 0

            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
        }

        // Keeps a window apart from a dock of the same colour.
        Rectangle {
            anchors.fill: parent
            radius: frame.radius
            color: "transparent"
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
        }
    }

    Image {
        readonly property real size: Math.round(tile.width * 0.42)

        // Over the picture's corner, inside the icon square.
        x: Math.min(tile.width - width, frame.x + frame.width - width * 0.75)
        y: Math.min(tile.height - height, frame.y + frame.height - height * 0.6)
        width: size
        height: size
        source: tile._iconSource
        sourceSize: Qt.size(tile._pixels * 0.42, tile._pixels * 0.42)
        mipmap: true
        opacity: still.opacity
        visible: opacity > 0
    }
}
