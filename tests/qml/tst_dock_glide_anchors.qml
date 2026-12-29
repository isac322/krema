// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// What stands at the hovered icon during a glide in the real dock root
// (src/qml/main.qml): the tooltip, the preview and the way to it.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import krema.test
import "TestUtils.js" as T

Item {
    id: root
    width: 800
    height: 480

    Item {
        id: stage
        anchors.fill: parent
    }

    DockGlideCase {
        id: tc
        name: "DockGlideAnchors"
        when: windowShown
        window: root
        stage: stage

        // What is placed at the target stands still while the icon arrives.
        function test_tooltipAndPreviewWayWaitForTheIcon_data() { return moments().filter(row => row.settled) }
        function test_tooltipAndPreviewWayWaitForTheIcon(data) {
            const dock = dockAt(data)
            const panel = panelOf(dock)
            const tooltip = T.findFirst(dock, o => o.objectName === "dockTooltip")
            const start = slotPoint(dock, 1)
            mouseMove(stage, start.x, start.y)
            settle(dock)
            PreviewController.contentX = PreviewController.contentY = 300
            PreviewController.contentWidth = PreviewController.contentHeight = 100
            PreviewController.popupDistance = 400
            PreviewController.parentIndex = 5
            PreviewController.visible = true
            const p = slotPoint(dock, 5)
            mouseMove(stage, p.x, p.y)
            awaitMoment(dock, data)
            verify(Math.abs(panel.zoomCursor - panel.mouseX) > 1, "fixture: arrived already")
            compare(dock.hoveredIndex, 5)
            const place = () => {
                const way = dock._previewCorridor[0]
                return DockView.isVertical ? [tooltip.y, way.y, way.height] : [tooltip.x, way.x, way.width]
            }
            const before = place()
            settle(dock)
            const after = place()
            for (let i = 0; i < 3; ++i) fuzzyCompare(before[i], after[i], 0.5)
        }

        // Beyond the last icon as it comes to rest, but on it as it is drawn:
        // the tooltip, the way to its preview and the check for a bouncing icon
        // stay with the icon on screen, also while the zoom moves on.
        function test_endIconStaysWhereItIsDrawn_data() { return moments().filter(row => row.settled) }
        function test_endIconStaysWhereItIsDrawn(data) {
            const dock = dockAt(data)
            const panel = panelOf(dock)
            const last = items(dock)[7]
            const tooltip = T.findFirst(dock, o => o.objectName === "dockTooltip")
            const spot = slotPoint(dock, 7)
            // On the panel, clear of the far side of a resting icon.
            const at = i => DockView.isVertical ? Qt.point(spot.x, Math.round(spot.y) + i) : Qt.point(Math.round(spot.x) + i, spot.y)
            const goTo = p => mouseMove(stage, p.x, p.y)
            const start = data.preset === 0 ? at(0) : slotPoint(dock, 0)

            // The first place that is past the icon once it rests.
            let past = 0
            do {
                goTo(at(0))
                settle(dock)
                goTo(at(++past))
                settle(dock)
            } while (dock.hoveredIndex === 7 && past < 200)

            let tested = 0
            for (let i = past; i < past + 10 && !tested; i += 2) {
                goTo(start)
                settle(dock)
                PreviewController.visible = false
                goTo(at(i))
                awaitMoment(dock, data)
                if (dock.hoveredIndex !== 7 || dock._targetIn(panel.settledLayout, false)) continue
                ++tested

                PreviewController.popupDistance = 400
                PreviewController.parentIndex = 7
                PreviewController.visible = true
                const extent = () => DockSettings.iconSize * last.currentScale + DockSettings.iconSpacing
                const check = when => {
                    const p = centerOf(last)
                    const centre = DockView.isVertical ? p.y : p.x
                    PreviewController.contentX = PreviewController.contentY = centre
                    const way = dock._previewCorridor[0]
                    if (dock.hoveredIndex === 7)
                        fuzzyCompare(DockView.isVertical ? tooltip.y + tooltip.height / 2 : tooltip.x + tooltip.width / 2,
                                     centre, 0.5, "tooltip " + when)
                    fuzzyCompare(DockView.isVertical ? way.y + way.height / 2 : way.x + way.width / 2, centre, 0.5, "way " + when)
                    fuzzyCompare(DockView.isVertical ? way.height : way.width, extent(), 0.5, "width of the way " + when)
                }
                check("at once")
                const scale = last.currentScale
                // By the glide's clock: a late frame would end a short glide.
                glideOf(dock).currentTime += 10
                dock.updateHoveredItem()
                verify(last.currentScale !== scale, "fixture: the icon does not change")
                check("later")

                // Lifted off a pointer that is above the panel.
                if (data.zoom > 2) {
                    last.drawnReach = 14
                    const y = panel.mouseY
                    panel.mouseY = DockView.edge === 1 ? -6 : panel.width + 6
                    if (dock.hoveredIndex === 7) verify(dock._belowLiftedIcon(), "the icon on screen lost its pointer")
                    panel.mouseY = y
                    last.drawnReach = 0
                }

                settle(dock)
                settleDeferredCallbacks()
                compare(dock.hoveredIndex, -1)
                check("at rest")
                // The next icon is met where it comes to rest again.
                goTo(at(0))
                settle(dock)
                goTo(slotPoint(dock, 3))
                compare(dock._geometryOf(last).scale, data.preset === 0 ? panel.settledLayout.scales[7] : last.currentScale)
            }
            verify(tested, "fixture: no place beyond the icon at rest and on it as drawn")
        }

        // A popup opened during the glide is anchored where the icon settles.
        function test_previewDuringGlideAnchorsAtSettledIcon() {
            let dock = makeGlideDock(1, 0)
            let its = items(dock)
            let panel = panelOf(dock)
            let from = centerOf(its[1])
            let to = centerOf(its[4])
            mouseMove(stage, from.x, from.y)
            tryCompare(panel, "zoomAmount", 1)
            DockSettings.groupedWindowClickAction = 1
            DockModel.tasksModel.setTaskData(4, "IsGroupParent", true)
            DockModel.tasksModel.setTaskData(5, "IsGroupParent", true)
            DockModel.tasksModel.setTaskData(3, "IsGroupParent", true)
            mouseMove(stage, to.x, to.y)
            mouseClick(stage, to.x, to.y, Qt.LeftButton)
            let args = PreviewController.callsTo("showPreview")[0].args
            tryVerify(() => Math.abs(panel.zoomCursor - panel.mouseX) < 1e-6)
            let item = its[args[0]]
            fuzzyCompare(args[1] + args[2] / 2, item.mapToGlobal(item.width / 2, 0).x, 1e-3)
        }
    }
}
