// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The follow delay in the Custom zoom animation editor
// (src/qml/settings/ZoomCurveEditor.qml): the pointer's and the zoom's marks,
// and the icons that play them.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "TestUtils.js" as T

Item {
    id: root
    width: 800
    height: 400

    TestCase {
        id: tc
        name: "ZoomCurveEditor"
        when: windowShown

        property var editor

        function init() {
            KremaMocks.resetAll()
            const comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/ZoomCurveEditor.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            editor = createTemporaryObject(comp, root, { y: 60, width: 700, active: false, zoomFactor: 1.8 })
            verify(editor)
            editor.height = editor.implicitHeight
            for (const name of ["inDuration", "outDuration", "inEasing", "outEasing", "followDelay"]) {
                const setting = name === "followDelay" ? "zoomFollowDelay" : "zoom" + name[0].toUpperCase() + name.slice(1)
                editor[name] = Qt.binding(() => DockSettings[setting])
                editor[name + "Picked"].connect(value => DockSettings[setting] = value)
            }
        }

        function find(test) {
            const found = T.findAll(editor, test)
            compare(found.length, 1)
            return found[0]
        }

        function handle(name) {
            return find(item => item.settingName === name && item.centerX !== undefined)
        }

        function sample() {
            return find(item => item.waveSlot !== undefined)
        }

        function scenePoint(item) {
            return item.mapToItem(root, item.width / 2, item.height / 2)
        }

        // The short delays get most of the way, and the handle stays on the top
        // of the curve, clear of the duration handles.
        function test_delayHandleKeepsItsRoom() {
            const follow = handle("Follow delay")
            const feet = [handle("Zoom-in duration"), handle("Zoom-out duration")]
            const graph = find(item => item.held !== undefined && item.holdDuration !== undefined)
            const at = delay => {
                DockSettings.zoomFollowDelay = delay
                return follow.centerX
            }
            const pointerX = at(0)
            const reach = at(editor.maximumFollowDelay) - pointerX
            verify(at(200) - pointerX > reach / 2)
            verify(at(20) - pointerX > 6, "20 ms is only " + (at(20) - pointerX) + " px")
            DockSettings.zoomInDuration = 0
            DockSettings.zoomOutDuration = 0
            for (const delay of [0, 70, 200, 1000]) {
                at(delay)
                verify(follow.centerX >= graph.holdLeft && follow.centerX <= graph.holdRight)
                for (const foot of feet)
                    verify(Math.hypot(foot.centerX - follow.centerX, foot.centerY - follow.centerY) > follow.height,
                           "over a duration handle at " + delay)
            }
        }

        function test_dragSetsDelayAndSnapsToPointer() {
            const follow = handle("Follow delay")
            const icons = sample()
            const from = scenePoint(follow)
            const reachOf = delay => follow.path(delay).x - follow.path(70).x
            compare(DockSettings.zoomFollowDelay, 70)

            mousePress(root, from.x, from.y)
            mouseMove(root, from.x + reachOf(130), from.y)
            compare(DockSettings.zoomFollowDelay, 130)
            fuzzyCompare(scenePoint(follow).x, from.x + reachOf(130), 1)
            // The icons show how far the zoom is behind.
            compare(icons.pointerSlot, 1)
            verify(icons.waveSlot < 0.9)
            const shortLag = 1 - icons.waveSlot
            mouseMove(root, from.x + 500, from.y)
            compare(DockSettings.zoomFollowDelay, editor.maximumFollowDelay)
            verify(1 - icons.waveSlot > shortLag)

            mouseMove(root, from.x + reachOf(13), from.y)
            compare(DockSettings.zoomFollowDelay, 0)
            compare(follow.valueText, "With the pointer")
            compare(icons.waveSlot, 1)
            mouseMove(root, from.x - 300, from.y)
            compare(DockSettings.zoomFollowDelay, 0)

            keyClick(Qt.Key_Escape)
            compare(DockSettings.zoomFollowDelay, 70)
            mouseRelease(root, from.x - 300, from.y)
            compare(DockSettings.zoomFollowDelay, 70)
        }

        // Only a drag snaps: the keyboard reaches every step.
        function test_keyboard() {
            const follow = handle("Follow delay")
            const at = scenePoint(follow)
            mouseClick(root, at.x, at.y)
            compare(DockSettings.zoomFollowDelay, 70)
            keyClick(Qt.Key_Home)
            compare(DockSettings.zoomFollowDelay, 0)
            keyClick(Qt.Key_Right)
            compare(DockSettings.zoomFollowDelay, 10)
            keyClick(Qt.Key_End)
            compare(DockSettings.zoomFollowDelay, 1000)
        }

        function test_playedZoomArrivesAfterThePointer_data() {
            return [{ tag: "0", delay: 0 }, { tag: "70", delay: 70 }, { tag: "200", delay: 200 }, { tag: "1000", delay: 1000 }]
        }

        function test_playedZoomArrivesAfterThePointer(data) {
            if (Kirigami.Units.longDuration === 0)
                skip("Plasma Instant animation speed: nothing plays")
            DockSettings.zoomFollowDelay = data.delay
            const icons = sample()
            const graph = find(item => item.held !== undefined && item.holdDuration !== undefined)
            const arrivals = {}
            const record = () => {
                for (const name of ["pointerSlot", "waveSlot"]) {
                    if (icons[name] === 1 && arrivals[name] === undefined)
                        arrivals[name] = graph.held * 100 / Kirigami.Units.shortDuration
                }
            }
            const steps = T.followHold(graph)
            editor.active = true
            tryVerify(() => steps.length === 3, T.hangLimit)
            compare(steps, ["reached", "held", "left"])
            compare(T.holdDuration(graph), graph.holdDuration)
            T.playHold(graph, 2, record)
            verify(arrivals.pointerSlot !== undefined && arrivals.waveSlot !== undefined)
            fuzzyCompare(arrivals.waveSlot - arrivals.pointerSlot, data.delay, 5)
        }
    }
}
