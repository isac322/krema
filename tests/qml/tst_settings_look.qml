// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtTest
import com.bhyoo.krema 1.0
import "TestUtils.js" as T

// The corner handle on the stage of the Look page.
Item {
    id: root
    width: 900
    height: 760

    TestCase {
        name: "SettingsLook"
        when: windowShown

        function init() {
            KremaMocks.resetAll()
        }

        function test_escapeBringsTheStoredCornerBack_data() {
            return [
                { tag: "corner of the macOS Dock", style: 4, key: "glassCornerRadius", stored: -1 },
                { tag: "chosen for the glass", style: 4, key: "glassCornerRadius", stored: 9 },
                { tag: "rounder than the panel is thick", style: 0, key: "cornerRadius", stored: 56 },
                { tag: "chosen for the other styles", style: 0, key: "cornerRadius", stored: 9 }
            ]
        }
        function test_escapeBringsTheStoredCornerBack(data) {
            DockSettings.backgroundStyle = data.style
            DockSettings[data.key] = data.stored
            const component = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/PanelStylePage.qml"))
            compare(component.status, Component.Ready, component.errorString())
            const page = createTemporaryObject(component, root, { width: 900, height: 760 })
            verify(page)
            let handle = null
            tryVerify(() => (handle = T.findFirst(page, o => o.settingName === "Corner radius" && o.pixelsPerUnit !== undefined)) !== null)
            tryVerify(() => !waitForRendering(page, 200))

            const from = handle.mapToItem(root, handle.width / 2, handle.height / 2)
            const to = data.stored > 20 ? 24 : -12 // outwards from the roundest
            mousePress(root, from.x, from.y)
            mouseMove(root, from.x + to / 2, from.y - to / 2, -1, Qt.LeftButton)
            mouseMove(root, from.x + to, from.y - to, -1, Qt.LeftButton)
            verify(DockSettings[data.key] !== data.stored, "the drag changed nothing")
            keyClick(Qt.Key_Escape)
            compare(DockSettings[data.key], data.stored)
            mouseRelease(root, from.x + to, from.y - to)
            compare(DockSettings[data.key], data.stored)
        }
    }
}
