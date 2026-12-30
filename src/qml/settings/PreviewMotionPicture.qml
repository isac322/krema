// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "../previewmotion.js" as Motion

// The motions of the window preview, acted out by a small dock with a popup:
// PreviewPopup.qml in the time it really takes, over and over while `playing`.
// At rest it shows the middle of the way, and outlines where the way leads.
Item {
    id: root

    enum Scene { Open, Switch, Window, Pick, All }
    property int scene: PreviewMotionPicture.All
    property int openMotion
    property int switchMotion
    property int windowMotion
    property int pickMotion
    /// Percent, as DockSettings.previewMotionSpeed.
    property int speed: DockSettings.previewMotionSpeed
    property bool floating: DockSettings.previewStyle === 1
    /// Icons of the dock; the popup is on the first and the last one's.
    property var icons: []
    property bool playing: false

    /// From one thing that happens to the next, in milliseconds: the longest
    /// motion and a moment to look at the result.
    readonly property real beat: 500 + Motion.pickTime * pace
    /// When something happens.
    readonly property var plot: [
        { opens: 0.4 * beat, closes: 1.4 * beat, length: 2.1 * beat },
        { moves: 0.6 * beat, returns: 1.6 * beat, length: 2.6 * beat },
        { leaves: 0.6 * beat, arrives: 1.6 * beat, length: 2.6 * beat },
        { picks: 0.6 * beat, reopens: 1.6 * beat, length: 2.6 * beat },
        { opens: 0.4 * beat, moves: 1.4 * beat, leaves: 2.4 * beat, picks: 3.4 * beat, length: 4.4 * beat }
    ][scene]
    // Another speed shows from the start.
    onBeatChanged: if (playing) play.restart()
    property real time: 0
    NumberAnimation on time {
        id: play
        running: root.playing
        from: 0
        to: root.plot.length
        duration: root.plot.length
        loops: Animation.Infinite
    }

    readonly property real pace: Kirigami.Units.shortDuration / Math.max(1, speed)
    /// How far a motion of \a length that starts at \a start is.
    function part(start, length, moving) {
        if (start === undefined || time < start) return 0
        const x = moving ? Math.min(1, (time - start) / Math.max(1, length * pace)) : 1
        return 1 - Math.pow(1 - x, 3)
    }
    // At rest the motion the picture is about is half done.
    readonly property bool resting: !playing
    function half(moving) { return moving ? 0.5 : 1 }

    readonly property bool picking: !resting ? plot.picks !== undefined && time >= plot.picks && !(time >= plot.reopens)
        : scene === PreviewMotionPicture.Pick
    readonly property real presence: {
        const opening = openMotion !== Motion.AT_ONCE
        if (resting) {
            if (scene === PreviewMotionPicture.Open || scene === PreviewMotionPicture.All) return half(opening)
            return scene === PreviewMotionPicture.Pick && pickMotion !== Motion.NONE ? 0.5 : 1
        }
        if (picking) return 1 - part(plot.picks, Motion.pickTime, pickMotion !== Motion.NONE)
        if (plot.reopens !== undefined && time >= plot.reopens) return part(plot.reopens, Motion.openTime, true)
        if (plot.closes !== undefined && time >= plot.closes) return 1 - part(plot.closes, Motion.closeTime, opening)
        return plot.opens === undefined ? 1 : part(plot.opens, Motion.openTime, opening)
    }
    readonly property int pose: picking || time >= plot.reopens ? Motion.FADE : openMotion

    /// 0 on the first app .. 1 on the last one.
    readonly property bool hasMoved: resting ? scene === PreviewMotionPicture.Switch : time >= plot.moves
    readonly property bool hasReturned: !resting && time >= plot.returns
    readonly property real travel: resting ? (hasMoved ? half(switchMotion !== Motion.NONE) : 0)
        : hasReturned ? part(plot.returns, Motion.switchTime, switchMotion !== Motion.NONE)
        : part(plot.moves, Motion.switchTime, switchMotion !== Motion.NONE)
    readonly property real place: {
        const way = switchMotion === Motion.MOVE ? travel : hasMoved ? 1 : 0
        return hasReturned ? 1 - way : way
    }
    /// The popup fades in at its new place.
    readonly property real arrival: switchMotion === Motion.DISSOLVE && hasMoved ? travel : 1

    /// The window in the middle, 1 there .. 0 gone, and the room it takes.
    readonly property bool leaving: resting ? scene === PreviewMotionPicture.Window : time >= plot.leaves
    readonly property bool arriving: !resting && time >= plot.arrives
    readonly property real middle: {
        const moving = windowMotion !== Motion.NONE
        if (!leaving) return 1
        return arriving ? part(plot.arrives, Motion.windowTime, moving)
            : resting ? 1 - half(moving) : 1 - part(plot.leaves, Motion.windowTime, moving)
    }
    readonly property real middleRoom: windowMotion === Motion.MOVE ? middle : leaving && !arriving ? 0 : 1

    // --- Picture ---

    readonly property real unit: Math.min(width / 122, height / 62)
    readonly property real iconSize: 15 * unit
    readonly property real dockTop: height - iconSize - 6 * unit
    function iconCentre(index) { return width / 2 + (index - 1) * (iconSize + 5 * unit) }

    component Outline: Rectangle {
        color: "transparent"
        radius: 4 * root.unit
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.35)
    }

    Rectangle {
        id: dock
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.dockTop - 3 * root.unit
        width: 3 * root.iconSize + 18 * root.unit
        height: root.iconSize + 6 * root.unit
        radius: 5 * root.unit
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.15)
    }
    Repeater {
        model: 3
        Kirigami.Icon {
            required property int index
            readonly property var app: root.icons[index] ?? {}
            x: root.iconCentre(index) - width / 2
            y: root.dockTop
            width: root.iconSize
            height: root.iconSize
            source: app.icon ?? "application-x-executable"
            fallback: app.fallback ?? "application-x-executable"
        }
    }

    // Where the popup is on its way to, and where it came from.
    Outline {
        visible: root.resting && root.presence < 1 && !root.picking
        x: popup.x
        y: popup.y
        width: popup.width
        height: popup.height
    }
    Repeater {
        model: root.resting && root.scene === PreviewMotionPicture.Switch && root.travel < 1 ? [0, 1] : []
        Outline {
            required property int modelData
            x: root.iconCentre(modelData * 2) - popup.width / 2
            y: popup.y
            width: popup.width
            height: popup.height
        }
    }

    Item {
        id: popup

        readonly property real cardWidth: 22 * root.unit
        readonly property real gap: 3 * root.unit
        readonly property real pad: root.floating ? 0 : 3 * root.unit
        // Three windows where one of them leaves; two are enough otherwise.
        readonly property int windows: root.plot.leaves !== undefined ? 3 : 2
        readonly property real zoom: Motion.size(root.pose, root.presence)

        readonly property real fullWidth: 2 * pad + windows * cardWidth + (windows - 1) * gap

        width: fullWidth - (cardWidth + gap) * (windows === 3 ? 1 - root.middleRoom : 0)
        height: 23 * root.unit + 2 * pad
        x: root.iconCentre(0) + (root.iconCentre(2) - root.iconCentre(0)) * root.place - width / 2
        y: root.dockTop - 8 * root.unit - height
        opacity: root.picking ? 1 : root.resting ? Math.max(0.55, root.presence * root.arrival) : root.presence * root.arrival
        /// Of everything but the chosen window.
        readonly property real rest: !root.picking || (root.resting && root.pickMotion === Motion.NONE) ? 1 : root.resting ? 0.35
            : Motion.restShare(root.pickMotion, root.presence)
        visible: opacity > 0
        transform: [
            Scale {
                origin.x: popup.width / 2
                origin.y: popup.height
                xScale: popup.zoom
                yScale: popup.zoom
            },
            Translate { y: Motion.way(root.pose, root.presence) * 12 * root.unit }
        ]

        Rectangle {
            anchors.fill: parent
            // Under a window that leaves, too.
            z: -2
            visible: !root.floating
            opacity: popup.rest
            radius: 4 * root.unit
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
        }
        Repeater {
            model: popup.windows
            Rectangle {
                id: card
                required property int index
                readonly property bool changing: popup.windows === 3 && index === 1
                readonly property bool chosen: root.picking && index === 0
                /// Cards before it, in rooms.
                readonly property real before: popup.windows === 3 && index === 2 ? 1 + root.middleRoom : index

                // The one that leaves stays where it was.
                x: popup.pad + before * (popup.cardWidth + popup.gap) + (changing ? (popup.width - popup.fullWidth) / 2 : 0)
                y: popup.pad
                z: chosen || (changing && root.windowMotion === Motion.DISSOLVE) ? 1 : changing ? -1 : 0
                width: popup.cardWidth
                height: popup.height - 2 * popup.pad
                radius: 2.5 * root.unit
                color: Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.highlightColor, [0.75, 0.45, 0.25][index])
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
                opacity: changing ? root.middle : !chosen ? popup.rest : root.resting && root.pickMotion === Motion.MOVE ? 1
                    : root.resting ? popup.rest : Motion.chosenShare(root.pickMotion, root.presence)
                visible: opacity > 0
                scale: changing ? Motion.windowSize(root.windowMotion, root.middle)
                    : chosen ? Motion.chosenSize(root.pickMotion, root.presence) : 1

                // Its title bar.
                Rectangle {
                    x: 1
                    y: 1
                    width: parent.width - 2
                    height: 5 * root.unit
                    radius: parent.radius - 1
                    color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
                }
            }
        }
    }
}
