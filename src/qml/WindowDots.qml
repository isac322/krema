// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "decorationlayout.js" as Layout

// Open-window indicator: one dot per window, up to three.
Item {
    id: dots

    /// The Decoration whose size and colors the dots have.
    required property var look
    property int count: 1
    property bool upright: false
    property bool active: false
    property bool minimized: false
    /// "Dot color" attention: the theme's negative color, pulsing with
    /// `blinkOpacity` (0.3..1).
    property bool attention: false
    property real blinkOpacity: 1.0
    /// Dots over the icon instead of the panel carry an outline.
    property bool outlined: false

    /// For miniatures: automatic color, opacity and lower limit of the size.
    property color ink: Kirigami.Theme.textColor
    property real restingOpacity: minimized ? 0.4 : 0.8
    property real minimumDot: 0
    property color halo: "transparent"
    /// Longest the row may get before it shrinks.
    property real room: Infinity

    readonly property bool _pill: look.background === Decoration.Pill
    /// { dot, gap, along, across } as drawn.
    readonly property var row: Layout.dotRow(count, Math.max(minimumDot, 2.5, (active ? 4 : 3) * look.size),
                                             Kirigami.Units.smallSpacing * look.size, _pill, room)

    width: upright ? row.across : row.along
    height: upright ? row.along : row.across
    Accessible.ignored: true

    Rectangle {
        visible: dots._pill
        anchors.fill: parent
        radius: Math.min(width, height) / 2
        color: dots.look.backgroundColor.length > 0 ? dots.look.backgroundColor : Qt.alpha(Kirigami.Theme.backgroundColor, 0.85)
    }

    Flow {
        objectName: "windowDots"
        x: !dots._pill ? 0 : dots.upright ? dots.row.gap / 2 : dots.row.gap
        y: !dots._pill ? 0 : dots.upright ? dots.row.gap : dots.row.gap / 2
        flow: dots.upright ? Flow.TopToBottom : Flow.LeftToRight
        spacing: dots.row.gap

        Repeater {
            model: dots.count

            Rectangle {
                id: dot

                objectName: "windowDot"
                width: dots.row.dot
                height: width
                radius: width / 2
                color: dots.attention ? Kirigami.Theme.negativeTextColor
                    : dots.look.contentColor.length > 0 ? dots.look.contentColor : dots.ink
                opacity: dots.attention ? dots.blinkOpacity : dots.restingOpacity

                Behavior on color {
                    ColorAnimation { duration: Kirigami.Units.longDuration }
                }
                Behavior on opacity {
                    enabled: !dots.attention
                    NumberAnimation { duration: Kirigami.Units.shortDuration }
                }

                Loader {
                    active: dots.outlined || dots.halo.a > 0
                    z: -1
                    anchors.fill: parent
                    anchors.margins: dots.outlined ? -1 : -Math.max(0.5, parent.width * 0.15)
                    sourceComponent: Rectangle {
                        radius: width / 2
                        color: dots.outlined ? Kirigami.Theme.backgroundColor : dots.halo
                    }
                }
            }
        }
    }
}
