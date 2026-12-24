// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The panel surface shared by the dock and the settings miniature: how
// the border is drawn over the fill.
import QtQuick
import QtTest
import com.bhyoo.krema 1.0

Item {
    id: root
    width: 200
    height: 100

    Rectangle {
        id: stage
        anchors.fill: parent
        color: "#000000"
    }

    TestCase {
        name: "PanelBackground"
        when: windowShown

        function init() {
            KremaMocks.resetAll()
            DockSettings.borderEnabled = true
        }

        function makePanel(properties) {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/PanelBackground.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let panel = createTemporaryObject(comp, stage, Object.assign(
                { x: 10, y: 10, width: 100, height: 60 }, properties))
            verify(panel)
            return panel
        }

        function fuzzyColor(image, x, y, r, g, b) {
            for (const [channel, expected] of [["red", r], ["green", g], ["blue", b]])
                fuzzyCompare(image[channel](x, y), expected, 3, channel + " at " + x + "," + y)
        }

        // Half-transparent white over the opaque blue fill, not over the desktop.
        function test_translucentBorderShowsTheFillUnderneath() {
            makePanel({ fillColor: "#0000ff", borderWidth: 4, borderColor: "#80ffffff" })
            let image = grabImage(root)
            fuzzyColor(image, 12, 40, 128, 128, 255)
            fuzzyColor(image, 60, 40, 0, 0, 255)
            fuzzyColor(image, 8, 40, 0, 0, 0)
        }

        // Transparent style / 0% opacity: the outline alone, at full strength.
        function test_borderIgnoresTheBackgroundOpacity() {
            makePanel({ fillColor: "transparent", borderWidth: 2, borderColor: "#ff8000" })
            let image = grabImage(root)
            fuzzyColor(image, 11, 40, 255, 128, 0)
            fuzzyColor(image, 60, 40, 0, 0, 0)
        }

        // A large radius on a thin panel must not overshoot its half height.
        function test_radiusIsLimitedToThePanel() {
            let panel = makePanel({ cornerRadius: 24, height: 40 })
            compare(panel.radius, 20)
        }

        // Without a border the shaders get the configured radius, as before.
        function test_radiusIsUntouchedWithoutBorder() {
            DockSettings.borderEnabled = false
            let panel = makePanel({ cornerRadius: 24, height: 40 })
            compare(panel.radius, 24)
        }
    }
}
