// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The dock panel while its style is Liquid Glass: its corners, and that the
// panel's own fill and border stay away. The glass itself needs a GPU; see
// tests/kwin/test_material.cpp.

import QtQuick
import QtTest
import com.bhyoo.krema 1.0
import "../../src/qml" as Krema
import "../../src/qml/panelshape.js" as PanelShape

Item {
    id: root

    width: 200
    height: 100

    Rectangle {
        anchors.fill: parent
        color: "#000000"
    }

    Component {
        id: panelComponent

        // As chosen for another style before: orange fill, blue border.
        Krema.PanelBackground {
            x: 10
            y: 10
            width: 100
            height: 60
            cornerRadius: 20
            fillColor: "#ff8000"
            borderColor: "#0000ff"
            borderWidth: 4
        }
    }

    TestCase {
        name: "LiquidGlass"
        when: windowShown

        function init() {
            KremaMocks.resetAll()
            DockSettings.borderEnabled = true
        }

        // Continuous radius on captures of the macOS Dock, at each step.
        function test_cornersMatchTheDock_data() {
            return [
                { tag: "43 px high", thickness: 43, radius: 12 },
                { tag: "44 px high", thickness: 44, radius: 15 },
                { tag: "59 px high", thickness: 59, radius: 15 },
                { tag: "60 px high", thickness: 60, radius: 22 },
                { tag: "79 px high", thickness: 79, radius: 22 },
                { tag: "80 px high", thickness: 80, radius: 28 },
                { tag: "116 px high", thickness: 116, radius: 28 }
            ]
        }
        // Whatever radius the user chose for the other styles.
        function test_cornersMatchTheDock(data) {
            for (const radius of [3, 24]) {
                DockSettings.cornerRadius = radius
                fuzzyCompare(PanelShape.panelRadius(DockSettings, 4, data.thickness), data.radius, 0.01)
            }
        }

        // At every size, from square corners to ends that are half circles.
        function test_chosenCornersReplaceThoseOfTheDock() {
            for (const [thickness, largest] of [[43, 22], [64, 32], [112, 56]]) {
                for (const radius of [0, 9, 56]) {
                    DockSettings.glassCornerRadius = radius
                    compare(PanelShape.panelRadius(DockSettings, 4, thickness), Math.min(radius, largest))
                    DockSettings.cornerRadius = radius
                    compare(PanelShape.panelRadius(DockSettings, 0, thickness), Math.min(radius, largest))
                }
            }
        }

        // A square icon 8 px from the long sides keeps its corners on the panel,
        // to half a pixel. Up to the radius of the macOS Dock nothing moves.
        function test_roundEndsKeepSquareIconsOnThePanel() {
            for (let radius = 0; radius <= 56; ++radius) {
                const end = PanelShape.endPadding(radius, 8)
                if (radius <= 28) {
                    compare(end, 8)
                }
                const past = Math.hypot(Math.max(0, radius - end), Math.max(0, radius - 8)) - radius
                verify(past <= 0.5, "radius " + radius + ": " + past + " px past the edge")
            }
        }

        // Liquid Glass has the corners of macOS, the other styles round ones, until
        // the user chooses. Neither choice touches the other.
        function test_cornerShapeIsChosenApartFromTheOtherStyles() {
            const shapes = () => [0, 1, 2, 3, 4].map(style => PanelShape.smoothCorners(DockSettings, style))
            compare(shapes(), [false, false, false, false, true])
            DockSettings.cornerShape = 1
            compare(shapes(), [true, true, true, true, true])
            DockSettings.glassCornerShape = 0
            compare(shapes(), [true, true, true, true, false])
        }

        function test_otherStylesKeepTheChosenRadius() {
            for (let style = 0; style < 4; ++style) {
                DockSettings.cornerRadius = 7
                DockSettings.glassCornerRadius = 20
                compare(PanelShape.panelRadius(DockSettings, style, 84), 7, "style " + style)
            }
        }

        // KWin draws the glass under the surface: any pixel here would cover it.
        function test_panelIsEmptyWhileKWinDrawsTheGlass() {
            const panel = createTemporaryObject(panelComponent, root, { glassMode: Krema.PanelBackground.Below })
            verify(panel)
            const image = grabImage(root)
            for (const [x, y] of [[60, 40], [60, 11], [11, 40], [108, 40], [60, 68]]) {
                compare(image.pixel(x, y), Qt.color("#000000"), "at " + x + "," + y)
            }
        }

        // Glass over black is grey; the software renderer leaves it out.
        function test_overlayHasNoFillAndNoBorder() {
            const panel = createTemporaryObject(panelComponent, root, { glassMode: Krema.PanelBackground.Overlay })
            verify(panel)
            const image = grabImage(root)
            for (const [x, y] of [[60, 40], [60, 11], [11, 40], [108, 40], [60, 68]]) {
                fuzzyCompare(image.red(x, y), image.blue(x, y), 3, "at " + x + "," + y)
            }
        }

        function test_leavingGlassBringsFillAndBorderBack() {
            const panel = createTemporaryObject(panelComponent, root, { glassMode: Krema.PanelBackground.Below })
            verify(panel)
            compare(grabImage(root).pixel(60, 40), Qt.color("#000000"))
            panel.glassMode = Krema.PanelBackground.NoGlass
            const image = grabImage(root)
            compare(image.pixel(60, 40), Qt.color("#ff8000"))
            compare(image.pixel(11, 40), Qt.color("#0000ff"))
        }
    }
}
