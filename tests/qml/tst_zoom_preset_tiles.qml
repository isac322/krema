// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The zoom animation tiles of the Size & Zoom page
// (src/qml/settings/IconsPage.qml) at different Plasma animation speeds.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import krema.test
import "TestUtils.js" as T

Item {
    id: root
    width: 900
    height: 1400

    TestCase {
        id: tc
        name: "ZoomPresetTiles"
        when: windowShown

        property int shortDuration
        property int longDuration

        function init() {
            KremaMocks.resetAll()
            shortDuration = Kirigami.Units.shortDuration
            longDuration = Kirigami.Units.longDuration
        }

        function cleanup() {
            AnimationSpeed.set(shortDuration, longDuration)
            mouseMove(root, 0, 0)
        }

        function test_tilePlaysWholeFlickAtEverySpeed_data() {
            return [{ tag: "normal", speed: 1 }, { tag: "slow", speed: 3 }]
        }

        // At the longest delay the zoom still reaches the last icon after the
        // pointer, and is back on the first before the hold ends.
        function test_tilePlaysWholeFlickAtEverySpeed(data) {
            AnimationSpeed.set(100 * data.speed, 200 * data.speed)
            compare(Kirigami.Units.shortDuration, 100 * data.speed)
            DockSettings.zoomAnimationPreset = 4
            DockSettings.zoomFollowDelay = 1000
            const comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/settings/IconsPage.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            const page = createTemporaryObject(comp, root, { width: root.width, height: root.height })
            verify(page)
            const card = T.findAll(page, item => item.preset === 4 && item.timing !== undefined)[0]
            verify(card)
            const icons = T.findAll(card, item => item.waveSlot !== undefined)[0]
            const curve = T.findAll(card, item => item.holdDuration !== undefined)[0]
            const last = icons.count - 1

            const reached = {}
            const record = () => {
                for (const name of ["pointerSlot", "waveSlot"]) {
                    if (reached[name] === undefined && icons[name] >= last - 1e-6)
                        reached[name] = curve.held
                    else if (reached[name] !== undefined && reached[name + "Back"] === undefined && icons[name] <= 1e-6)
                        reached[name + "Back"] = curve.held
                }
            }
            const steps = T.followHold(curve)
            const at = card.mapToItem(root, card.width / 2, card.height / 3)
            mouseMove(root, at.x, at.y)
            tryVerify(() => curve.running, T.hangLimit, "the tile does not play")
            tryVerify(() => steps.length === 3, T.hangLimit)
            compare(steps, ["reached", "held", "left"])
            compare(T.holdDuration(curve), curve.holdDuration)

            T.playHold(curve, 2, record)
            verify(reached.waveSlot !== undefined, "the zoom never reached the last icon")
            verify(reached.waveSlotBack !== undefined, "the zoom was not back when the hold ended")
            fuzzyCompare(reached.waveSlot - reached.pointerSlot, 1000 * data.speed, 5)
            fuzzyCompare(reached.waveSlotBack - reached.pointerSlotBack, 1000 * data.speed, 5)
        }
    }
}
