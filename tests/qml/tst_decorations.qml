// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The slots around a dock icon: what DecorationLayer draws where, and the hands
// on it in the settings.

import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "TestUtils.js" as T
import "../../src/qml" as Krema
import "../../src/qml/decorationlayout.js" as Layout
import "../../src/qml/settings" as Settings

Item {
    id: root
    width: 900
    height: 760

    Item {
        id: stage
        anchors.fill: parent
    }

    // Shows nothing. A layer that draws it is not arranged again for each of
    // the changes that prepare the next case.
    DecorationSet {
        id: nothing
        Component.onCompleted: { for (let kind = 0; kind < 5; ++kind) at(kind).shown = false }
    }

    TestCase {
        id: tc
        name: "Decorations"
        when: windowShown

        readonly property var kinds: [Decoration.Windows, Decoration.Badge, Decoration.Status, Decoration.Progress, Decoration.Audio]
        readonly property var kindNames: ["windows", "badge", "status", "progress", "audio"]

        // An icon with something to say about everything.
        Component {
            id: layerComponent
            Krema.DecorationLayer {
                x: 200
                y: 200
                width: iconSize + (vertical ? indicatorSpace : 0)
                height: iconSize + (vertical ? 0 : indicatorSpace)
                windows: 3
                active: true
                badgeCount: 128
                statusIcon: "mail-unread"
                progressVisible: true
                progress: 42
                audio: 1
            }
        }

        Component {
            id: pageComponent
            Settings.AnimationsPage {
                width: 860
                height: 740
            }
        }

        Component {
            id: previewPageComponent
            Settings.PreviewPage {
                width: 860
                height: 740
            }
        }
        Component {
            id: miniDockComponent
            Settings.MiniDock {}
        }
        Component {
            id: spyComponent
            SignalSpy {}
        }

        function init() {
            failOnWarning(/Binding loop|TypeError|Unable to assign/)
            KremaMocks.resetAll()
            DockSettings.attentionAnimation = 0
        }

        function makeLayer(properties) {
            const layer = createTemporaryObject(layerComponent, stage, properties)
            verify(layer)
            tryVerify(() => layer.decorationRect(Decoration.Audio) !== null)
            return layer
        }

        // verify() with a message that is made only for a failure: the strings
        // of thousands of checks keep the garbage collector busy.
        function check(ok, message) {
            if (!ok) verify(false, message())
        }
        function overlap(a, b) {
            return Math.min(Math.min(a.x + a.width, b.x + b.width) - Math.max(a.x, b.x),
                            Math.min(a.y + a.height, b.y + b.height) - Math.max(a.y, b.y))
        }

        function verifyApart(layer, message) {
            const rects = kinds.map(kind => layer.decorationRect(kind))
            for (let a = 0; a < rects.length; ++a) {
                verify(rects[a] && rects[a].width > 0 && rects[a].height > 0, message + ": " + kindNames[a] + " has no size")
                for (let b = 0; b < a; ++b) {
                    const depth = overlap(rects[a], rects[b])
                    // Below a visible pixel.
                    verify(depth <= 0.5, message + ": " + kindNames[a] + " " + rects[a] + " covers " + kindNames[b] + " " + rects[b])
                }
            }
        }

        // --- Usual places ---

        // The look before decorations could be moved; positions in the item.
        function test_defaultPlaces_data() {
            return [
                { tag: "top", edge: 0, icon: [0, 8], dots: [16, 2, 18, 4] },
                { tag: "bottom", edge: 1, icon: [0, 0], dots: [16, 50, 18, 4] },
                { tag: "left", edge: 2, icon: [8, 0], dots: [2, 16, 4, 18] },
                { tag: "right", edge: 3, icon: [0, 0], dots: [50, 16, 4, 18] },
            ]
        }

        function test_defaultPlaces(data) {
            const layer = makeLayer({ edge: data.edge, windows: 3 })
            const at = (kind, x, y, width, height) => {
                const r = layer.decorationRect(kind)
                const wanted = [x, y, width, height]
                const actual = [r.x, r.y, r.width, r.height]
                wanted.forEach((value, i) => fuzzyCompare(actual[i], value, 0.001, kindNames[kind] + " " + actual))
            }
            const [x, y] = data.icon
            at(Decoration.Badge, x + 48 - 18 * 0.8, y - 18 * 0.2, 18, 18)
            at(Decoration.Audio, x, y, 18, 18)
            at(Decoration.Status, x + 48 - 13 * 0.8, y + 48 - 13 * 0.8, 13, 13)
            // Ends before the tray icon; alone it has its whole length.
            at(Decoration.Progress, x + 5, y + 43, 30.8, 3)
            layer.statusIcon = ""
            at(Decoration.Progress, x + 5, y + 43, 48 * 0.8, 3)
            // Three dots of 4 px, 4 px apart: 20 px along the edge.
            const [dx, dy, dw, dh] = data.dots
            if (data.edge < 2) at(Decoration.Windows, 14, dy, 20, dh)
            else at(Decoration.Windows, dx, 14, dw, 20)
        }

        function test_nothingToShowCostsNothing() {
            const layer = makeLayer({})
            Object.assign(layer, { windows: 0, badgeCount: 0, statusIcon: "", progressVisible: false, audio: 0 })
            tryVerify(() => layer.decorationRect(Decoration.Audio) === null, T.hangLimit)
            compare(T.findAll(layer, o => o.look !== undefined).length, 0)
            verify(!layer.overhanging)

            Object.assign(layer, { windows: 1, badgeCount: 1 })
            compare(T.findAll(layer, o => o.look !== undefined).length, 2)
            for (const kind of kinds) Decorations.at(kind).shown = false
            Object.assign(layer, { statusIcon: "mail-unread", progressVisible: true, audio: 1, urgent: true })
            compare(T.findAll(layer, o => o.look !== undefined).length, 0)
        }

        // --- Slots ---

        function test_everySlot_data() {
            const rows = []
            for (const edge of [0, 1, 2, 3]) {
                for (const size of [24, 48, 96]) rows.push({ tag: ["top", "bottom", "left", "right"][edge] + "-" + size, edge: edge, size: size })
            }
            return rows
        }

        // Each decoration alone in each slot, among the others in theirs.
        function test_everySlot(data) {
            const layer = makeLayer({ edge: data.edge, iconSize: data.size })
            const center = [0.5, 0, 0.5, 1, 0, 1, 0, 0.5, 1]
            const middle = [0.5, 0, 0, 0, 0.5, 0.5, 1, 1, 1]
            for (const kind of kinds) {
                for (let slot = Decoration.TopLeft; slot <= Decoration.BottomRight; ++slot) {
                    layer.look = nothing
                    KremaMocks.resetAll()
                    // The defaults have always touched on small icons.
                    kinds.forEach(other => { if (other !== kind) Decorations.at(other).shown = false })
                    layer.look = Decorations
                    Decorations.at(kind).slot = slot
                    const r = layer.decorationRect(kind)
                    const message = kindNames[kind] + " in slot " + slot + ": " + r
                    verify(r !== null, message)
                    const x = (r.x + r.width / 2 - layer.cellX) / data.size
                    const y = (r.y + r.height / 2 - layer.cellY) / data.size
                    const near = (value, wanted) => wanted === 0.5 ? Math.abs(value - 0.5) < 0.05
                        : wanted === 0 ? value < 0.45 : value > 0.55
                    verify(near(x, center[slot]) && near(y, middle[slot]), message)
                }
            }
        }

        // One decoration in every slot next to four default ones.
        function test_movedDecorationStaysApart(data) {
            const layer = makeLayer({ edge: data.edge, iconSize: data.size })
            for (const kind of kinds) {
                for (let slot = Decoration.TopLeft; slot <= Decoration.BottomRight; ++slot) {
                    KremaMocks.resetAll()
                    Decorations.at(kind).slot = slot
                    if (!layer._arrangement.places.some(place => !place.usual)) continue
                    const moved = layer.decorationRect(kind)
                    for (const other of kinds) {
                        if (other === kind) continue
                        const rect = layer.decorationRect(other)
                        verify(overlap(moved, rect) <= 0.5,
                               kindNames[kind] + " in slot " + slot + " " + moved + " covers " + kindNames[other] + " " + rect)
                    }
                }
            }
        }
        function test_movedDecorationStaysApart_data() { return test_everySlot_data() }

        function test_allInOneSlot_data() { return test_everySlot_data() }

        function test_allInOneSlot(data) {
            const layer = makeLayer({ edge: data.edge, iconSize: data.size, spacing: 4, maxZoom: 1.6 })
            for (const style of [Decoration.Dots, Decoration.Number]) {
                for (let slot = Decoration.TopLeft; slot <= Decoration.BottomRight; ++slot) {
                    layer.look = nothing
                    Decorations.windows.style = style
                    for (const kind of kinds) Decorations.at(kind).slot = slot
                    layer.look = Decorations
                    const message = "slot " + slot + " style " + style
                    verifyApart(layer, message)
                    for (const kind of kinds) {
                        const r = layer.decorationRect(kind)
                        // Never over the neighbouring icon, 4 px away at the largest zoom.
                        const start = data.edge < 2 ? r.x - layer.cellX : r.y - layer.cellY
                        const length = data.edge < 2 ? r.width : r.height
                        verify(start >= -2.5 && start + length <= data.size + 2.5, message + " " + kindNames[kind] + " leaves the cell: " + r)
                    }
                }
            }
        }

        // Neighbours have the same slots: their facing sides share the gap.
        function test_facingSidesOfNeighboursStayApart() {
            const pitch = 48 + 4
            const layer = makeLayer({ spacing: 4, maxZoom: 2.0 })
            for (const pair of [[Decoration.TopLeft, Decoration.TopRight], [Decoration.Left, Decoration.Right], [Decoration.BottomLeft, Decoration.BottomRight]]) {
                Decorations.audio.shown = false
                Decorations.badge.slot = pair[0]
                Decorations.status.slot = pair[1]
                Decorations.windows.slot = pair[1]
                const right = Math.max(...[Decoration.Status, Decoration.Windows].map(kind => { const r = layer.decorationRect(kind); return r.x + r.width }))
                const left = layer.decorationRect(Decoration.Badge).x + pitch
                verify(right <= left, pair + ": " + right + " > " + left)
            }
        }

        // What decorations may never do, whatever the user combines. The sizes
        // are what the smallest form of each may have on the screen.
        function test_anyCombinationStaysReadableAndApart() {
            let seed = 20261225
            // mulberry32
            const random = () => {
                seed = (seed + 0x6D2B79F5) | 0
                let t = Math.imul(seed ^ (seed >>> 15), 1 | seed)
                t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t
                return ((t ^ (t >>> 14)) >>> 0) / 4294967296
            }
            const pick = list => list[Math.floor(random() * list.length)]
            const styles = [[Decoration.Dots, Decoration.Number], [Decoration.Number, Decoration.Dot, Decoration.Urgent],
                [Decoration.Icon, Decoration.Urgent], [Decoration.Bar, Decoration.Number], [Decoration.Icon]]
            const backgrounds = [Decoration.NoBackground, Decoration.Pill, Decoration.Circle]
            const layer = makeLayer({ statusUrgent: true, urgent: true })
            for (let n = 0; n < 250; ++n) {
                // Every eleventh from the look before it, one change at a time.
                if (n % 11 > 0) layer.look = nothing
                // Every fifth: dots on small icons that grow over their neighbours.
                const smallDots = n % 5 === 0
                const cell = smallDots ? 24 : pick([24, 28, 32, 40, 48, 64, 96, 128])
                const spacing = smallDots ? pick([0, 2, 4, 8]) : pick([0, 2, 4, 8, 16, 64])
                const zoom = smallDots ? pick([1.8, 2, 2.5, 8]) : pick([1, 1.3, 1.8, 2.5, 5, 8])
                const inPlace = smallDots || random() < 0.5
                const edge = pick([0, 1, 2, 3])
                const side = edge > 1
                for (const kind of kinds) {
                    const look = Decorations.at(kind)
                    look.spec = ""
                    look.slot = pick([0, 1, 2, 3, 4, 5, 6, 7, 8])
                    look.style = pick(styles[kind])
                    look.background = pick(backgrounds)
                    look.size = 0.6 + Math.round(random() * 20) / 20
                }
                if (smallDots) {
                    Object.assign(Decorations.windows, { slot: Decoration.Auto, style: Decoration.Dots,
                        background: pick([Decoration.NoBackground, Decoration.Pill]) })
                }
                Object.assign(layer, { edge: edge, iconSize: cell, spacing: spacing, maxZoom: zoom,
                    borderReach: pick([0, 0, 0, 2, 4, 7]), dotRoom: cell + spacing - 4, windows: pick([1, 2, 3, 12, 128]), badgeCount: pick([1, 23, 128]),
                    progress: pick([4, 42, 100]), active: random() < 0.5 })
                // The surface ends at the panel, or a floating gap farther out.
                const room = [(pick([0, 8]) + 8 * Math.min(zoom, 2)) / zoom, pick([0, 2, 30, Infinity])]
                layer.edgeRoom = room[0]
                layer.awayRoom = room[1]
                layer.look = Decorations
                for (const current of zoom > 2.5 ? [1, 2.5, zoom] : [1, zoom]) {
                    // As DockItem: only in place the neighbours stay where they are.
                    const drawn = Math.min(current, 2)
                    layer.indicatorScale = drawn / current
                    layer.pitch = inPlace ? (cell + spacing) / drawn - 1 : cell + spacing - 1
                    const context = () => "case " + n + ": edge " + edge + " icon " + cell + " spacing " + spacing + " zoom " + current
                        + (inPlace ? " in place" : "") + " " + kinds.map(kind => kindNames[kind] + "[" + Decorations.at(kind).spec + "]").join(" ")
                    const beside = 1 + (current - 1) * Math.exp(-Math.pow((cell + spacing) / (cell * 1.2), 2))
                    const distance = inPlace ? cell + spacing : cell * (current + beside) / 2 + spacing
                    const rects = kinds.map(kind => layer.decorationRect(kind))
                    // Indicators of neighbours, both at this zoom at most.
                    if (inPlace && layer._place(Decoration.Windows).atEdge) {
                        const length = side ? rects[0].height : rects[0].width
                        check(length * current <= cell + spacing, () => context() + ": windows " + length * current + " of " + (cell + spacing))
                    }
                    for (const kind of kinds) {
                        const rect = rects[kind]
                        check(rect !== null, () => context() + ": no " + kindNames[kind])
                        // On the surface; the open windows inside the panel.
                        const start = side ? rect.x - layer.cellX : rect.y - layer.cellY
                        const end = start + (side ? rect.width : rect.height)
                        const outer = kind === Decoration.Windows && layer._place(kind).atEdge ? layer.indicatorSpace : room[0]
                        const [before, behind] = edge === 0 || edge === 2 ? [outer, room[1]] : [room[1], outer]
                        check(start >= -before - 0.01 && end <= cell + behind + 0.01,
                              () => context() + ": " + kindNames[kind] + " " + rect + " leaves the surface: " + before + ", " + behind)
                        // Only the icon takes clicks beyond the panel.
                        if (kind === Decoration.Audio)
                            check(rect.x >= layer.cellX - 0.01 && rect.y >= layer.cellY - 0.01 && rect.x + rect.width <= layer.cellX + cell + 0.01
                                  && rect.y + rect.height <= layer.cellY + cell + 0.01, () => context() + ": the speaker " + rect + " leaves the icon")
                        const item = layer.decorationItem(kind)
                        // A lone digit is narrow; its height tells.
                        const thin = (item.naturalWidth !== undefined && !(item.simpleSize > 0) ? rect.height : Math.min(rect.width, rect.height)) * current
                        const least = kind === Decoration.Windows ? (item.row ? 2.4 : 10.9)
                            : kind === Decoration.Badge ? (item.isDot || item.simpleSize > 0 ? 3.45 : Math.min(10.9, Math.round(cell * 0.38) - 0.1))
                            : kind === Decoration.Progress ? (item.thickness !== undefined ? 1.9 : Math.min(10.9, Math.round(cell * 0.3) - 0.1))
                            : 6.9
                        check(thin >= least, () => context() + ": " + kindNames[kind] + " only " + thin + " of " + least)
                        // The middle of either neighbour, seen from this icon,
                        // which grows from the screen edge. An icon in place
                        // may cover it all by itself; badge and tray icon have
                        // always hung over their usual corner by a fifth.
                        const usual = [Decoration.Badge, Decoration.Status].includes(kind) && Layout.isUsualSlot(kind, layer._slots[kind], edge)
                        if (cell / 2 * current < distance && !(inPlace && usual)) {
                            const depth = (cell / 2 + layer.indicatorSpace) / current
                            const across = edge % 2 ? cell + layer.indicatorSpace - depth : depth
                            for (const along of [cell / 2 - distance / current, cell / 2 + distance / current]) {
                                const x = side ? across : along
                                const y = side ? along : across
                                const offX = side ? 0 : layer.cellX
                                const offY = side ? layer.cellY : 0
                                check(!(x + offX > rect.x && x + offX < rect.x + rect.width && y + offY > rect.y && y + offY < rect.y + rect.height),
                                      () => context() + ": " + kindNames[kind] + " " + rect + " covers the next icon's middle")
                            }
                        }
                        for (const other of kinds) {
                            if (other < kind) check(overlap(rect, rects[other]) * Math.max(1, zoom / 2) <= 0.6,
                                                    () => context() + ": " + kindNames[kind] + " " + rect + " on " + kindNames[other] + " " + rects[other])
                        }
                    }
                    verifyAtTheEnds(layer, context)
                }
            }
        }

        // As the first and the last icon of a dock that fills the screen: the
        // surface ends beside the icon, or cuts off a part of it.
        function verifyAtTheEnds(layer, context) {
            const cell = layer.iconSize
            const side = layer.vertical
            for (const margin of [2, 0, -0.2 * cell]) {
                for (const atStart of [true, false]) {
                    const [start, end] = atStart ? [-margin, Infinity] : [-Infinity, cell + margin]
                    layer.visibleStart = start
                    layer.visibleEnd = end
                    const where = () => context() + (atStart ? ": first" : ": last") + ", margin " + margin + ": "
                    const moving = kinds.filter(kind => !layer._place(kind).atEdge)
                    const rects = moving.map(kind => layer.decorationRect(kind))
                    moving.forEach((kind, i) => {
                        const r = rects[i]
                        const [from, to] = side ? [r.y, r.y + r.height] : [r.x, r.x + r.width]
                        check(from >= start - 0.01 && to <= end + 0.01, () => where() + kindNames[kind] + " " + r + " leaves the surface")
                        if (kind === Decoration.Audio)
                            check(r.x >= layer.cellX - 0.01 && r.y >= layer.cellY - 0.01 && r.x + r.width <= layer.cellX + cell + 0.01
                                  && r.y + r.height <= layer.cellY + cell + 0.01, () => where() + "the speaker " + r + " leaves the icon")
                        for (let k = 0; k < i; ++k)
                            check(overlap(r, rects[k]) * Math.max(1, layer.maxZoom / 2) <= 0.6,
                                  () => where() + kindNames[kind] + " " + r + " on " + kindNames[moving[k]] + " " + rects[k])
                    })
                }
            }
            layer.visibleStart = -Infinity
            layer.visibleEnd = Infinity
        }

        // The last icon of a full dock: the badge in the other corner draws in,
        // instead of pushing the speaker off the icon that takes its clicks.
        function test_speakerStaysOnTheIconAtTheEndOfTheDock_data() { return test_defaultPlaces_data() }
        function test_speakerStaysOnTheIconAtTheEndOfTheDock(data) {
            const side = data.edge > 1
            Decorations.badge.slot = side ? Decoration.BottomLeft : Decoration.TopRight
            Decorations.audio.slot = Decoration.TopLeft
            const layer = makeLayer({ edge: data.edge, iconSize: 48, spacing: 4, maxZoom: 1.8, badgeCount: 8, progressVisible: false, statusIcon: "" })
            const end = r => side ? r.y + r.height : r.x + r.width
            const start = r => side ? r.y : r.x
            const cellEnd = 48
            const before = layer.decorationRect(Decoration.Badge)
            if (end(before) <= cellEnd) return
            layer.visibleEnd = cellEnd
            const badge = layer.decorationRect(Decoration.Badge)
            verify(end(badge) <= cellEnd + 0.01, "the badge " + badge + " leaves the surface")
            const speaker = layer.decorationRect(Decoration.Audio)
            verify(start(speaker) >= -0.01, "the speaker " + speaker + " leaves the icon")
            verify(layer.audioAt(Qt.point(speaker.x + 1, speaker.y + speaker.height / 2)))
        }

        // The ready-made looks keep every number from a 40 px icon on.
        function test_looksKeepTheirNumbers() {
            const looks = [["style=number", "background=pill", "", "style=number;slot=top-left", "slot=bottom-left"],
                ["style=number;size=1.2", "background=pill;size=1.25", "background=circle;size=1.4", "size=1.6", "size=1.2"]]
            for (const edge of [0, 1, 2, 3]) {
                const layer = makeLayer({ edge: edge, maxZoom: 1.8, windows: 12, badgeCount: 128 })
                for (const look of looks) {
                    kinds.forEach(kind => Decorations.at(kind).spec = look[kind])
                    for (const size of [40, 48, 64, 96]) {
                        layer.iconSize = size
                        for (const kind of [Decoration.Windows, Decoration.Badge, Decoration.Progress]) {
                            if (Decorations.at(kind).style !== Decoration.Number) continue
                            const message = kindNames[kind] + " on edge " + edge + " at " + size
                            const item = layer.decorationItem(kind)
                            verify(item.naturalWidth !== undefined && !(item.simpleSize > 0), message)
                            verify(layer.decorationRect(kind).height >= 10.9, message)
                        }
                        verifyApart(layer, "edge " + edge + " at " + size)
                    }
                }
                layer.destroy()
            }
        }

        // Speaker and notification badge have the same size: also where only one
        // of them stands next to the dots at the screen edge.
        function test_cornersShrinkAlike() {
            for (const edge of [0, 1, 2, 3]) {
                const layer = makeLayer({ edge: edge, maxZoom: 1.8, badgeCount: 8 })
                Decorations.windows.spec = "size=1.6;background=pill"
                Decorations.badge.spec = "size=1.6"
                Decorations.audio.spec = "size=1.6"
                for (const size of [48, 64, 96]) {
                    layer.iconSize = size
                    const badge = layer.decorationRect(Decoration.Badge)
                    const speaker = layer.decorationRect(Decoration.Audio)
                    verify(Math.abs(badge.width - speaker.width) <= size * 0.04, "edge " + edge + " at " + size + ": " + badge + " and " + speaker)
                }
                layer.destroy()
            }
        }

        // Styles and places change under a running dock; init() fails on loops.
        function test_looksChangeLive() {
            const specs = [
                ["", "", "", "", ""],
                ["style=number", "background=pill", "", "style=number;slot=top-left", "slot=bottom-left"],
                ["", "style=dot", "style=urgent", "", "background=none;size=0.8"],
                ["style=number;size=1.2", "background=pill;size=1.25", "background=circle;size=1.4", "size=1.6", "size=1.2"],
                ["style=number;slot=left", "slot=left", "slot=left", "slot=left", "slot=left"],
            ]
            for (const edge of [0, 1, 2, 3]) {
                const layer = makeLayer({ edge: edge, statusUrgent: true })
                for (let from = 0; from < specs.length; ++from) {
                    for (let to = 0; to < specs.length; ++to) {
                        kinds.forEach((kind, i) => Decorations.at(kind).spec = specs[from][i])
                        // One at a time, in both orders, as undo and a look do.
                        const order = to % 2 ? kinds : kinds.slice().reverse()
                        for (const kind of order) Decorations.at(kind).spec = specs[to][kind]
                        for (const kind of kinds) verify(layer.decorationRect(kind) !== null)
                    }
                }
                layer.destroy()
            }
        }

        function test_groupStaysInsideTheSurface() {
            const layer = makeLayer({})
            // The speaker keeps everything next to it inside the icon.
            Decorations.audio.shown = false
            const kinds = [Decoration.Windows, Decoration.Badge, Decoration.Status, Decoration.Progress]
            for (const kind of kinds) Decorations.at(kind).slot = Decoration.TopLeft
            const before = kinds.map(kind => layer.decorationRect(kind))
            layer.visibleStart = 1
            layer.awayRoom = 0
            kinds.forEach(kind => {
                const r = layer.decorationRect(kind)
                verify(r.x >= 0.999 && r.y >= -0.001, kindNames[kind] + " " + r)
                // Together, so the group does not collapse.
                fuzzyCompare(r.x - before[kind].x, layer.decorationRect(0).x - before[0].x, 0.001)
            })
        }

        function test_speakerIsHitWhereItIsDrawn() {
            const layer = makeLayer({})
            for (let slot = Decoration.TopLeft; slot <= Decoration.BottomRight; ++slot) {
                Decorations.audio.slot = slot
                const r = layer.decorationRect(Decoration.Audio)
                verify(layer.audioAt(Qt.point(r.x + r.width / 2, r.y + r.height / 2)))
                verify(!layer.audioAt(Qt.point(r.x - 1, r.y - 1)))
            }
        }

        // --- Colors ---

        function contrast(a, b) {
            const level = color => {
                const c = Qt.color(color)
                const linear = v => v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
                return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b)
            }
            const [x, y] = [level(a), level(b)]
            return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05)
        }

        function test_textStaysReadable() {
            const layer = makeLayer({ badgeCount: 8 })
            Decorations.windows.style = Decoration.Number
            Decorations.progress.style = Decoration.Number
            const labels = () => T.findAll(layer, o => o.objectName === "badgeLabel" || o.objectName === "windowCountLabel")
            compare(labels().length, 3)
            for (let hue = 0; hue < 12; ++hue) {
                for (const lightness of [0.05, 0.25, 0.4, 0.5, 0.6, 0.8, 0.98]) {
                    const fill = Qt.hsla(hue / 12, 1, lightness, 1).toString()
                    for (const kind of [Decoration.Windows, Decoration.Badge, Decoration.Progress]) Decorations.at(kind).backgroundColor = fill
                    for (const label of labels()) {
                        verify(contrast(label.color, label.parent.color) >= 3, label.color + " on " + label.parent.color)
                    }
                }
            }
            // The user's own color stands.
            Decorations.badge.backgroundColor = "#ffffff"
            Decorations.badge.contentColor = "#fefefe"
            const badge = T.named(layer, "badge")
            verify(Qt.colorEqual(T.badgeLabel(badge).color, "#fefefe"))
            // Without a background an outline separates it from the icon.
            Decorations.badge.contentColor = ""
            Decorations.badge.background = Decoration.NoBackground
            const label = T.badgeLabel(badge).item
            compare(label.style, Text.Outline)
            verify(contrast(label.color, label.styleColor) >= 3, label.color + " outlined " + label.styleColor)
        }

        function test_automaticPercentageIsReadable() {
            Decorations.progress.style = Decoration.Number
            const layer = makeLayer({})
            const label = T.findFirst(layer.decorationItem(Decoration.Progress), o => o.objectName === "badgeLabel")
            verify(contrast(label.color, label.parent.color) >= 3, label.color + " on " + label.parent.color)
            // The theme's own color where it can be read.
            verify(Qt.colorEqual(Layout.themeInk(Qt.color("#fcfcfc"), Qt.color("#1d5a8a"), false), "#fcfcfc"))
            verify(Qt.colorEqual(Layout.themeInk(Qt.color("#fcfcfc"), Qt.color("#3daee9"), true), "#000000"))
        }

        // --- Settings ---

        function test_hiddenWindowsMakeDotColorUseless() {
            DockSettings.attentionAnimation = 5
            const page = makePage()
            const notice = T.named(page, "attentionUnseen")
            verify(!page.attentionUnseen)
            compare(page.attentionType, 5)
            Decorations.windows.shown = false
            verify(page.attentionUnseen)
            tryVerify(() => notice.visible)
            compare(page.attentionType, 0)
            verify(!page.calling)
            notice.actions[0].trigger()
            verify(Decorations.windows.shown)
            verify(!page.attentionUnseen)
        }

        function test_editedIconStaysLargeOnTheSmallStage_data() {
            return [{ tag: "bottom", edge: 1 }, { tag: "top", edge: 0 }, { tag: "left", edge: 2 }, { tag: "right", edge: 3 }]
        }
        function test_editedIconStaysLargeOnTheSmallStage(data) {
            DockSettings.edge = data.edge
            const page = makePage()
            const overlay = handles(page)
            const flick = T.findFirst(page, o => o.contentY !== undefined && o.contentHeight > o.height)
            flick.contentY = page.fullStageHeight
            let frame = overlay
            while (!frame.clip) frame = frame.parent
            tryVerify(() => frame.height <= page._compactStageHeight + 1)
            verify(overlay._cell > frame.height * 0.4, overlay._cell + " of " + frame.height)
            // Whole, and in reach of a drag.
            const box = overlay.mapToItem(frame, overlay._cellX, overlay._cellY, overlay._cell, overlay._cell)
            verify(box.x >= 0 && box.y >= 0 && box.x + box.width <= frame.width && box.y + box.height <= frame.height, "icon at " + box)
            const to = dragTo(page, Decoration.Audio, overlay.slotCenter(Decoration.Left))
            mouseRelease(stage, to.x, to.y)
            compare(Decorations.audio.slot, Decoration.Left)
            const target = T.named(page, "autoTarget")
            dragTo(page, Decoration.Audio, overlay.slotCenter(Decoration.Right))
            const auto = target.mapToItem(frame, 0, 0, target.width, target.height)
            verify(auto.x >= 0 && auto.y >= 0 && auto.x + auto.width <= frame.width && auto.y + auto.height <= frame.height, "auto at " + auto)
            keyClick(Qt.Key_Escape)
            mouseRelease(stage, to.x, to.y)
        }

        function makePage() {
            const page = createTemporaryObject(pageComponent, stage)
            verify(page)
            tryVerify(() => handle(page, Decoration.Badge)?.visible === true)
            // The speaker badge fades in.
            tryVerify(() => handle(page, Decoration.Audio).visible)
            return page
        }

        function handle(page, kind) {
            return T.findFirst(page, o => o.objectName === "decorationHandle" && o.kind === kind)
        }

        function handles(page) {
            return T.findFirst(page, o => o.dragged !== undefined && o.parts !== undefined && o.slotCenter !== undefined)
        }

        function chips(page) {
            return T.findAll(page, o => o.objectName === "hiddenDecoration" && o.visible)
        }

        function centerOf(item) {
            return item.mapToItem(stage, item.width / 2, item.height / 2)
        }

        // Drags a decoration to a point of the overlay, without the release.
        function dragTo(page, kind, point) {
            const from = centerOf(handle(page, kind))
            const to = handles(page).mapToItem(stage, point.x, point.y)
            mousePress(stage, from.x, from.y)
            for (let i = 1; i <= 8; ++i) mouseMove(stage, from.x + (to.x - from.x) * i / 8, from.y + (to.y - from.y) * i / 8)
            return to
        }

        function test_dragToEverySlot() {
            const page = makePage()
            for (const kind of [Decoration.Badge, Decoration.Audio, Decoration.Status]) {
                for (let slot = Decoration.TopLeft; slot <= Decoration.BottomRight; ++slot) {
                    const to = dragTo(page, kind, handles(page).slotCenter(slot))
                    // Live, before the release.
                    compare(Decorations.at(kind).slot, slot, kindNames[kind])
                    mouseRelease(stage, to.x, to.y)
                    compare(Decorations.at(kind).slot, slot)
                    verify(Decorations.at(kind).shown)
                }
                compare(page.selected, kind)
            }
        }

        function test_dragToAuto() {
            Decorations.windows.slot = Decoration.Top
            const page = makePage()
            const target = T.named(page, "autoTarget")
            const to = dragTo(page, Decoration.Windows, Qt.point(target.x + target.width / 2, target.y + target.height / 2))
            mouseRelease(stage, to.x, to.y)
            compare(Decorations.windows.slot, Decoration.Auto)
            // The tray icon has no place that follows the edge.
            dragTo(page, Decoration.Status, Qt.point(target.x + target.width / 2, target.y + target.height / 2))
            verify(!target.offered)
            mouseRelease(stage, to.x, to.y)
            compare(Decorations.status.slot, Decoration.Top)
        }

        function test_dragOffHidesAndTheChipRestores() {
            Decorations.badge.slot = Decoration.Left
            const page = makePage()
            compare(chips(page).length, 0)
            const to = dragTo(page, Decoration.Badge, Qt.point(20, 20))
            verify(!Decorations.badge.shown)
            mouseRelease(stage, to.x, to.y)
            verify(!Decorations.badge.shown)
            tryVerify(() => chips(page).length === 1)
            waitForRendering(stage)
            const chip = centerOf(chips(page)[0])
            mouseClick(stage, chip.x, chip.y)
            verify(Decorations.badge.shown)
            compare(Decorations.badge.slot, Decoration.Left)
            tryVerify(() => handle(page, Decoration.Badge).visible)
            compare(chips(page).length, 0)
        }

        function test_dragLabelStaysOnTheStage() {
            const page = makePage()
            const overlay = handles(page)
            let frame = overlay
            while (!frame.clip) frame = frame.parent
            const label = T.named(page, "dragLabel")
            const seen = overlay.mapFromItem(frame, 0, 0, frame.width, frame.height)
            const corners = [Qt.point(seen.x + 2, seen.y + 2), Qt.point(seen.x + seen.width - 2, seen.y + 2),
                Qt.point(seen.x + 2, seen.y + seen.height - 2), Qt.point(seen.x + seen.width - 2, seen.y + seen.height - 2)]
            for (const corner of corners) {
                const to = dragTo(page, Decoration.Badge, corner)
                verify(label.visible)
                const box = label.mapToItem(frame, 0, 0, label.width, label.height)
                verify(box.x >= 0 && box.y >= 0 && box.x + box.width <= frame.width && box.y + box.height <= frame.height,
                       "label at " + box + " of " + frame.width + "x" + frame.height)
                keyClick(Qt.Key_Escape)
                mouseRelease(stage, to.x, to.y)
            }
        }

        function test_escapeTakesTheDragBack() {
            const page = makePage()
            Decorations.badge.spec = "slot=left;style=dot"
            const to = dragTo(page, Decoration.Badge, handles(page).slotCenter(Decoration.BottomRight))
            compare(Decorations.badge.slot, Decoration.BottomRight)
            keyClick(Qt.Key_Escape)
            compare(Decorations.badge.spec, "slot=left;style=dot")
            mouseMove(stage, to.x + 5, to.y)
            mouseRelease(stage, to.x + 5, to.y)
            compare(Decorations.badge.spec, "slot=left;style=dot")
        }

        function test_aClickOnlySelects() {
            const page = makePage()
            const at = centerOf(handle(page, Decoration.Status))
            mouseClick(stage, at.x, at.y)
            compare(page.selected, Decoration.Status)
            compare(Decorations.status.spec, "")
        }

        function test_keyboardMovesAndHides() {
            const page = makePage()
            handle(page, Decoration.Badge).forceActiveFocus(Qt.TabFocusReason)
            for (const [key, slot] of [[Qt.Key_Left, Decoration.Top], [Qt.Key_Down, Decoration.Bottom], [Qt.Key_Right, Decoration.BottomRight],
                                       [Qt.Key_Right, Decoration.BottomRight], [Qt.Key_Up, Decoration.Right], [Qt.Key_Left, Decoration.Left],
                                       [Qt.Key_Home, Decoration.Auto]]) {
                keyClick(key)
                compare(Decorations.badge.slot, slot)
            }
            keyClick(Qt.Key_Return)
            compare(page.selected, Decoration.Badge)
            keyClick(Qt.Key_Delete)
            verify(!Decorations.badge.shown)
            tryVerify(() => chips(page).length === 1)
            chips(page)[0].forceActiveFocus(Qt.TabFocusReason)
            keyClick(Qt.Key_Space)
            verify(Decorations.badge.shown)
        }

        function test_looksApplyCompletely() {
            Decorations.badge.spec = "slot=left;size=1.5;shown=false"
            const page = makePageWithHiddenBadge()
            const cards = T.findAll(page, o => o.look !== undefined && o.chosen !== undefined)
            compare(cards.length, 4)
            const specs = new Set()
            for (const card of cards) {
                card.activate()
                verify(Decorations.equals(card.look))
                specs.add(kinds.map(kind => Decorations.at(kind).spec).join("|"))
                for (const kind of kinds) verify(Decorations.at(kind).shown)
            }
            compare(specs.size, 4)
            cards[0].activate()
            for (const kind of kinds) compare(Decorations.at(kind).spec, "")
        }

        function makePageWithHiddenBadge() {
            const page = createTemporaryObject(pageComponent, stage)
            verify(page)
            tryVerify(() => handle(page, Decoration.Audio)?.visible === true)
            return page
        }

        function test_controlsFollowTheSelection_data() {
            return [
                { tag: "badge", kind: Decoration.Badge, styles: 3, backgrounds: 3 },
                { tag: "windows", kind: Decoration.Windows, styles: 2, backgrounds: 2 },
                { tag: "status", kind: Decoration.Status, styles: 2, backgrounds: 2 },
                { tag: "progress", kind: Decoration.Progress, styles: 2, backgrounds: 2 },
                { tag: "audio", kind: Decoration.Audio, styles: 0, backgrounds: 2 },
            ]
        }

        function test_controlsFollowTheSelection(data) {
            const page = makePage()
            page.selected = data.kind
            const cards = property => T.findAll(page, o => o.property === property && o.chosen !== undefined && o.visible)
            compare(cards("style").length, data.styles)
            compare(cards("background").length, data.backgrounds)
            for (const property of ["style", "background"]) {
                for (let i = 0; i < cards(property).length; ++i) {
                    const card = cards(property)[i]
                    const value = card.value
                    card.activate()
                    compare(Decorations.at(data.kind)[property], value)
                }
            }
        }

        // Three in one corner keep the number: only a speaker that would leave
        // the icon takes the overhang from the others.
        function test_speakerLeavesTheNumberInItsCorner_data() {
            // On a right dock the dots take up the middle of that side.
            return test_defaultPlaces_data().filter(row => row.edge !== 3)
        }
        function test_speakerLeavesTheNumberInItsCorner(data) {
            for (const kind of [Decoration.Badge, Decoration.Status, Decoration.Audio])
                Decorations.at(kind).slot = Decoration.BottomRight
            const layer = makeLayer({ edge: data.edge, iconSize: 64, spacing: 6, maxZoom: 1.8, badgeCount: 8 })
            verify(layer.decorationItem(Decoration.Badge).simpleSize === 0, "the number became a dot")
            const r = layer.decorationRect(Decoration.Audio)
            verify(r.x + r.width <= layer.cellX + 64.01 && r.y + r.height <= layer.cellY + 64.01, "the speaker " + r + " leaves the icon")
        }

        // A finished bar that gets shorter takes its fill along at once.
        function test_progressFillNeverLeavesItsBar() {
            const layer = makeLayer({ statusIcon: "", progress: 100 })
            const bar = T.named(layer, "progressBar")
            const fill = T.named(layer, "progressFill")
            tryCompare(fill, "width", bar.width)
            const before = bar.width
            layer.statusIcon = "mail-unread"
            verify(bar.width < before)
            verify(fill.width <= bar.width, fill.width + " of " + bar.width)
        }

        // As in the dock: the zoom only moves what the solver arranged.
        function test_miniatureZoomArrangesNothing() {
            Decorations.windows.spec = "style=number"
            const mini = createTemporaryObject(miniDockComponent, stage, { iconSize: 48, maxZoomFactor: 2, followsPointer: false, borderEnabled: true })
            verify(mini)
            const layers = T.findAll(mini, o => o.decorationRect !== undefined)
            verify(layers.length > 1)
            const spies = layers.map(layer => createTemporaryObject(spyComponent, stage, { target: layer, signalName: "_arrangementChanged" }))
            mini.hoveredIndex = 1
            tryVerify(() => layers.some(layer => layer.zoomScale > 1.95), T.hangLimit)
            mini.hoveredIndex = -1
            tryVerify(() => layers.every(layer => layer.zoomScale === 1), T.hangLimit)
            compare(spies.reduce((sum, spy) => sum + spy.count, 0), 0)
        }

        function test_previewStageShowsTheTrash() {
            const page = createTemporaryObject(previewPageComponent, stage)
            verify(page)
            const dock = T.findFirst(page, o => o.windowsPerApp === 1)
            verify(dock)
            verify(!dock.apps.some(app => app.isTrash))
            DockSettings.showTrash = true
            verify(dock.apps.some(app => app.isTrash))
        }

        // The cards stay the same objects, and with them the keyboard focus.
        function test_choosingABackgroundKeepsTheFocus() {
            const page = makePage()
            page.selected = Decoration.Badge
            const pill = () => T.findFirst(page, o => o.property === "background" && o.value === Decoration.Pill && o.visible)
            const card = pill()
            verify(card)
            card.forceActiveFocus(Qt.TabFocusReason)
            verify(card.activeFocus)
            keyClick(Qt.Key_Return)
            compare(Decorations.badge.background, Decoration.Pill)
            compare(pill(), card)
            verify(card.activeFocus)
        }

        // Everything follows a bouncing icon, except what stands at the edge.
        function test_everythingAroundTheIconIsLiftedOnce() {
            for (const atEdge of [true, false]) {
                Decorations.windows.slot = atEdge ? Decoration.Auto : Decoration.Left
                const layer = makeLayer({ edge: 1, iconSize: 64 })
                const before = kinds.map(kind => layer.decorationRect(kind))
                layer.liftY = -10
                for (const kind of kinds)
                    fuzzyCompare(layer.decorationRect(kind).y - before[kind].y, atEdge && kind === Decoration.Windows ? 0 : -10, 0.001, kindNames[kind])
                layer.destroy()
            }
        }

        function test_stageBadgesBounceWithTheIcon_data() { return test_defaultPlaces_data() }
        function test_stageBadgesBounceWithTheIcon(data) {
            DockSettings.edge = data.edge
            DockSettings.attentionAnimation = 1
            DockSettings.attentionAnimationDuration = 0 // or a slow machine may miss every bounce
            const page = makePage()
            const layer = handles(page).icon
            const sample = T.findFirst(layer.parent, o => o.bounceDistance !== undefined)
            verify(sample)
            const offset = () => {
                const r = layer.decorationRect(Decoration.Badge)
                const badge = layer.mapToItem(layer.parent, r.x, r.y)
                const icon = sample.mapToItem(layer.parent, 0, 0)
                return Qt.point(badge.x - icon.x, badge.y - icon.y)
            }
            const rest = offset()
            const from = sample.mapToItem(layer.parent, 0, 0)
            page.call()
            tryVerify(() => {
                const now = sample.mapToItem(layer.parent, 0, 0)
                return Math.hypot(now.x - from.x, now.y - from.y) > sample.bounceDistance / 2
            }, T.hangLimit, "the icon does not bounce")
            const now = offset()
            verify(Math.hypot(now.x - rest.x, now.y - rest.y) < 0.01, "the badge is " + now + " from the icon, at rest " + rest)
        }

        // A picture of a speaker badge is no button to assistive technology.
        function test_onlyTheDocksSpeakerBadgeIsAButton() {
            const layer = makeLayer({})
            verify(layer.decorationItem(Decoration.Audio).Accessible.ignored)
            layer.audioInteractive = true
            verify(!layer.decorationItem(Decoration.Audio).Accessible.ignored)
        }

        function test_hostileConfigDrawsTheDefault() {
            const layer = makeLayer({})
            const before = kinds.map(kind => layer.decorationRect(kind).toString())
            for (const spec of ["size=1e9;slot=99", "background-color=javascript:1", ";;;=;", "size=nan;style=", "slot=top-left\u0000;"]) {
                for (const kind of kinds) Decorations.at(kind).spec = spec
                compare(kinds.map(kind => layer.decorationRect(kind).toString()), before)
            }
        }

        function test_previewShadowsHaveTheOutlineOfTheirIcon() {
            DockSettings.shadowEnabled = true
            DockSettings.shadowIconElevation = 10
            const dock = createTemporaryObject(miniDockComponent, stage)
            const shadows = T.findAll(dock, item => item.lighting !== undefined && item.outline !== undefined)
            compare(shadows.length, dock.count)
            // An outline outside the window has no texture: a box would show.
            verify(shadows.every(shadow => shadow.outline.parent !== null && shadow.outline.sourceItem !== null))
        }
    }
}
