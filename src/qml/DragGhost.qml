// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * The icon picked up from the dock: it lifts out of its slot, follows the
 * pointer at the point where it was grabbed, and flies into a slot (land())
 * or disappears (vanish()).
 *
 * Coordinates are those of the parent, the dock surface. That surface ends
 * right above the dock, so the icon moves to `overlay` once `overlayShown`,
 * leaving the dock surface when it is `overlayPainted` there.
 */
Item {
    id: ghost

    /// Content item of a screen-sized surface, or null.
    property Item overlay: null
    property bool overlayShown: false
    property bool overlayPainted: false
    /// Position of this item's parent on the overlay.
    property point overlayOffset: Qt.point(0, 0)

    /// IconShadowLayer of the dock; null while icons cast no shadow.
    property IconShadowLayer shadowLayer: null
    /// Its place in this item's parent.
    property point shadowOrigin: Qt.point(0, 0)
    /// Icon size at rest.
    property real iconSize: 48
    property point pointer: Qt.point(0, 0)
    /// Show that letting go removes the app from the dock.
    property bool removing: false

    /// In use, from lift() until the icon is back in the dock or gone.
    property bool shown: false
    /// Dock item whose slot the icon flies into; it stays hidden until then.
    readonly property Item hiddenItem: _landed ? null : _landingItem
    /// Where the icon's centre is headed, whatever the animations are doing.
    readonly property point restCentre: Qt.point(pointer.x - _grab.x, pointer.y - _grab.y)

    /// The icon arrived in its slot, or the slot went away before that.
    signal landed()

    /// Pick up @p item, pressed at @p grab from its icon's centre, in rest size.
    function lift(item, grab) {
        finish()
        _source = item.iconSource
        _pixels = item.iconPixels
        _face = item.face
        _faceOwner = item
        _name = item.displayName
        _fromScale = item.currentScale
        _fromOpacity = item.iconOpacity
        _fromDarkness = item.iconDarkness
        _grab = grab
        let centre = _iconCentre(item)
        _lag = Qt.point(centre.x - (pointer.x - grab.x * _fromScale), centre.y - (pointer.y - grab.y * _fromScale))
        shown = true
        liftAnimation.restart()
    }

    /// Fly into @p item's slot, following it if it moves or zooms meanwhile.
    function land(item) {
        _landFrom = centre
        _landFromScale = iconScale
        _landFromOpacity = iconOpacity
        liftAnimation.stop()
        _landing = 0
        _landed = false
        _landingItem = item
        landAnimation.restart()
    }

    function vanish() {
        liftAnimation.stop()
        vanishAnimation.restart()
    }

    /// End at once; an icon still in flight counts as landed.
    function finish() {
        let landing = !_landed
        liftAnimation.stop()
        landAnimation.stop()
        vanishAnimation.stop()
        shown = false
        _landed = true
        _landingItem = null
        _lift = 0
        _vanish = 0
        _fade = 1
        if (landing) landed()
    }

    // Lift: 0 = in its slot, 1 = at the pointer in rest size
    property real _lift: 0
    property url _source
    property int _pixels: 0
    property url _face
    property Item _faceOwner: null
    property string _name: ""
    property real _fromScale: 1
    property real _fromOpacity: 1
    property real _fromDarkness: 0
    property point _grab: Qt.point(0, 0)
    property point _lag: Qt.point(0, 0)

    // Landing: 0 = where it was let go, 1 = in the slot
    property real _landing: 0
    property bool _landed: true
    property Item _landingItem: null
    property point _landFrom: Qt.point(0, 0)
    property real _landFromScale: 1
    property real _landFromOpacity: 1

    property real _vanish: 0
    property real _fade: 1

    // Its slot went away (the app closed): nowhere left to land.
    on_LandingItemChanged: if (!_landingItem && landAnimation.running) finish()

    readonly property point centre: {
        if (_landingItem) {
            // Read every frame: the slot may still be sliding or zooming.
            let progress = _landing
            let target = _iconCentre(_landingItem)
            return Qt.point(_mix(_landFrom.x, target.x, progress), _mix(_landFrom.y, target.y, progress))
        }
        return Qt.point(pointer.x - _grab.x * iconScale + _lag.x * (1 - _lift),
                        pointer.y - _grab.y * iconScale + _lag.y * (1 - _lift))
    }
    readonly property real iconScale: _landingItem
        ? _mix(_landFromScale, _landingItem.currentScale, _landing)
        : _mix(_fromScale, 1, _lift)
    readonly property real iconOpacity: _landingItem
        ? _mix(_landFromOpacity, _landingItem.iconOpacity, _landing)
        : _mix(_fromOpacity, 1, _lift)

    function _mix(from, to, progress) {
        return from + (to - from) * progress
    }

    function _iconCentre(item) {
        return item.mapToItem(parent, item.iconCentre.x, item.iconCentre.y)
    }

    NumberAnimation {
        id: liftAnimation
        target: ghost
        property: "_lift"
        from: 0
        to: 1
        duration: Kirigami.Units.longDuration
        easing.type: Easing.OutCubic
    }

    SequentialAnimation {
        id: landAnimation
        NumberAnimation {
            target: ghost
            property: "_landing"
            from: 0
            to: 1
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
        ScriptAction {
            script: {
                ghost._landed = true
                ghost.landed()
            }
        }
        // The dock item shows on another surface, maybe a frame later.
        NumberAnimation {
            target: ghost
            property: "_fade"
            to: 0
            duration: Kirigami.Units.shortDuration
        }
        ScriptAction { script: ghost.finish() }
    }

    SequentialAnimation {
        id: vanishAnimation
        NumberAnimation {
            target: ghost
            property: "_vanish"
            from: 0
            to: 1
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
        ScriptAction { script: ghost.finish() }
    }

    component Picture: Item {
        id: picture
        // Inline components cannot name the enclosing type.
        property var drag

        x: drag.centre.x - width / 2
        y: drag.centre.y - height / 2
        width: drag.iconSize
        height: drag.iconSize
        opacity: drag._fade * (1 - drag._vanish)

        DockIcon {
            anchors.fill: parent
            source: picture.drag._source
            pixels: picture.drag._pixels
            face: picture.drag._face
            faceOwner: picture.drag._faceOwner
            name: picture.drag._name
            darkness: picture.drag._fromDarkness * (1 - picture.drag._lift)
            opacity: picture.drag.iconOpacity
            scale: picture.drag.iconScale * (1 - 0.5 * picture.drag._vanish)
            Accessible.ignored: true
        }

        Rectangle {
            objectName: "dragRemoveLabel"
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.top
            anchors.bottomMargin: Kirigami.Units.largeSpacing
            width: removeText.implicitWidth + Kirigami.Units.largeSpacing * 2
            height: removeText.implicitHeight + Kirigami.Units.largeSpacing
            radius: Kirigami.Units.smallSpacing
            Kirigami.Theme.colorSet: Kirigami.Theme.Tooltip
            Kirigami.Theme.inherit: false
            color: Kirigami.Theme.backgroundColor
            opacity: picture.drag.removing ? 1 : 0
            visible: opacity > 0
            Accessible.ignored: true
            Behavior on opacity { NumberAnimation { duration: Kirigami.Units.shortDuration } }

            QQC2.Label {
                id: removeText
                anchors.centerIn: parent
                text: i18nc("@info:tooltip letting go of the dragged icon removes the app from the dock", "Remove")
                Accessible.ignored: true
            }
        }
    }

    // The slot casts the shadow from the moment the icon has landed in it.
    readonly property bool _castsShadow: shown && shadowLayer !== null && !(_landingItem && _landed)

    component PictureShadow: IconShadow {
        property var drag

        icon: Qt.vector4d(drag.centre.x - drag.shadowOrigin.x, drag.centre.y - drag.shadowOrigin.y,
                          drag.iconSize * drag.iconScale * (1 - 0.5 * drag._vanish), 0)
        source: drag._source
        pixels: drag._pixels
        iconOpacity: drag.iconOpacity * (1 - drag._vanish)
    }

    // With the shadows of the other icons, under all of them.
    Loader {
        parent: ghost.shadowLayer
        active: ghost._castsShadow
        sourceComponent: PictureShadow {
            lighting: ghost.shadowLayer
            drag: ghost
        }
    }

    Picture {
        objectName: "dragGhostInDock"
        drag: ghost
        visible: ghost.shown && !ghost.overlayPainted
    }

    Item {
        parent: ghost.overlay
        x: ghost.overlayOffset.x
        y: ghost.overlayOffset.y

        Picture {
            drag: ghost
            visible: ghost.shown && ghost.overlayShown
        }
    }

    // The part of the shadow past the dock surface, which draws the rest.
    Loader {
        id: outerShadow

        // Under the picture and its label, which share the overlay.
        z: -1

        readonly property int _edge: DockView.edge

        parent: ghost.overlay
        active: ghost._castsShadow && ghost.overlayShown && ghost.overlay !== null
        clip: true
        x: _edge === 2 ? ghost.parent.width : 0
        y: _edge === 0 ? ghost.parent.height : 0
        width: (ghost.overlay?.width ?? 0) - (DockView.isVertical ? ghost.parent.width : 0)
        height: (ghost.overlay?.height ?? 0) - (DockView.isVertical ? 0 : ghost.parent.height)
        sourceComponent: Item {
            PictureShadow {
                // The coordinates of the shadow layer.
                x: ghost.overlayOffset.x + ghost.shadowOrigin.x - outerShadow.x
                y: ghost.overlayOffset.y + ghost.shadowOrigin.y - outerShadow.y
                lighting: ghost.shadowLayer
                drag: ghost
            }
        }
    }
}
