// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The real dock root (src/qml/main.qml) with mocked backends: layout from
// settings, pointer-driven zoom, hover/tooltip/preview, clicks, wheel,
// keyboard navigation and drag reorder.
import QtQuick
import QtTest
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import krema.test
import "TestUtils.js" as T
import "../../src/qml/dividers.js" as Dividers
import "../../src/qml/externaldrop.js" as ExternalDrop

// TestCase is an invisible Item: visual fixtures live under `stage`, a visible
// sibling, so effective visibility, layout and pointer delivery are real.
Item {
    id: root
    width: 800
    height: 240

    Item {
        id: stage
        anchors.fill: parent
    }

    TestCase {
        id: tc
        name: "DockMain"
        when: windowShown
        property int shortDuration
        property int longDuration

        function init() {
            KremaMocks.resetAll()
            shortDuration = Kirigami.Units.shortDuration
            longDuration = Kirigami.Units.longDuration
            // Keep hover timers short so condition waits finish quickly.
            DockSettings.previewHoverDelay = 50
        }

        function cleanup() {
            AnimationSpeed.set(shortDuration, longDuration)
            // Park the pointer outside the stage so the next test starts un-hovered.
            root.width = 800
            root.height = 240
            mouseMove(stage, -1, -1)
        }

        function addTasks(names, extra) {
            for (let n of names)
                DockModel.tasksModel.addTask(Object.assign({ display: n, AppId: n.toLowerCase(), IsWindow: true,
                                                   WinIdList: extra?.IsWindow === false ? [] : ["w-" + n] }, extra))
        }

        function test_windowCountsStayApartWhileZooming_data() {
            return [
                { tag: "full-dock", count: 26, style: 0, zoom: 2, makesRoom: false },
                { tag: "room-to-grow", count: 10, style: 0, zoom: 2, makesRoom: true },
                { tag: "in-place", count: 10, style: 1, zoom: 2, makesRoom: false },
                { tag: "8x", count: 10, style: 0, zoom: 8, makesRoom: false },
                { tag: "8x-full-dock", count: 26, style: 0, zoom: 8, makesRoom: false },
                { tag: "8x-in-place", count: 10, style: 1, zoom: 8, makesRoom: false },
            ]
        }

        // A dock that already fills the output cannot make room for magnified
        // icons; their window counts must not cover each other.
        function test_windowCountsStayApartWhileZooming(data) {
            DockSettings.iconSize = 24
            DockSettings.iconSpacing = 0
            DockSettings.maxZoomFactor = data.zoom
            DockSettings.zoomStyle = data.style
            Decorations.windows.style = Decoration.Number
            DockSettings.previewEnabled = false
            root.width = 640
            for (let i = 0; i < data.count; ++i)
                DockModel.tasksModel.addTask({ display: "App" + i, AppId: "app" + i, IsWindow: true, ChildCount: 12 })
            let dock = makeDock(data.count)
            let all = items(dock)
            let middle = Math.floor(data.count / 2)
            hoverItem(all[middle])
            tryVerify(() => all[middle].currentScale > data.zoom * 0.95, T.hangLimit, "icon not magnified")
            let pills = all.map(item => T.findFirst(item, o => o.rimOverlap !== undefined))
            for (let i = 0; i + 1 < pills.length; ++i) {
                let a = pills[i].mapToItem(dock, 0, 0, pills[i].width, pills[i].height)
                let b = pills[i + 1].mapToItem(dock, 0, 0, pills[i + 1].width, pills[i + 1].height)
                verify(a.x + a.width <= b.x + 0.01, "counts " + i + " and " + (i + 1) + " overlap by " + (a.x + a.width - b.x))
            }
            // With room to grow, indicators must not follow the zoom.
            compare(all[0].parent.parent._zoomMakesRoom, data.makesRoom)
        }

        Component {
            id: spyComponent
            SignalSpy {}
        }

        Component {
            id: hiddenDecorations
            DecorationSet {
                Component.onCompleted: { for (let kind = 0; kind < 5; ++kind) at(kind).shown = false }
            }
        }

        function test_zoomOnlyMovesDecorations_data() {
            const looks = {
                default: ["", "", "", ""],
                numbers: ["style=number", "background=pill", "style=number;slot=top-left", "slot=bottom-left"],
                large: ["style=number;size=1.2", "background=pill;size=1.25", "size=1.6", "size=1.2"],
                crowded: ["slot=right;size=1.6;background=pill", "slot=right;size=1.6", "style=number;slot=left;size=1.6", "slot=right;size=1.6"],
            }
            const rows = []
            for (const zoomStyle of [0, 1])
                for (const icon of zoomStyle ? [24] : [24, 48])
                    for (const look in looks)
                        for (const zoom of look === "crowded" ? [2.5, 8] : [2.5])
                            rows.push({ tag: [zoomStyle ? "in-place" : "parabolic", icon, look, zoom + "x"].join("-"), zoomStyle: zoomStyle, icon: icon, zoom: zoom, look: looks[look] })
            return rows
        }

        // The arrangement of the decorations is solved for a change of what
        // there is to show or how, never for a frame of the zoom.
        function test_zoomOnlyMovesDecorations(data) {
            Object.assign(DockSettings, { iconSize: data.icon, iconSpacing: 4, maxZoomFactor: data.zoom, zoomStyle: data.zoomStyle, previewEnabled: false })
            const kinds = [Decoration.Windows, Decoration.Badge, Decoration.Progress, Decoration.Audio]
            const count = data.icon === 24 ? 27 : 13
            for (let i = 0; i < count; ++i) {
                const url = "applications:app" + i + ".desktop"
                DockModel.tasksModel.addTask({ display: "App" + i, AppId: "app" + i, LauncherUrl: url, LauncherUrlWithoutIcon: url,
                    IsWindow: true, IsActive: true, ChildCount: 12, WinIdList: ["w-" + i] })
                LauncherEntryTracker.setEntry(url, { count: 23, countVisible: true, progress: 60, progressVisible: true })
                DockModel.media.setIndicator(i, 1)
            }
            // A layer is arranged again for each decoration it creates, and for
            // each of its properties: draw them once everything is known.
            for (const kind of kinds) Decorations.at(kind).shown = false
            const dock = makeDock(count)
            const all = items(dock)
            const layers = all.map(item => T.findFirst(item, o => o.decorationRect !== undefined))
            const nothing = createTemporaryObject(hiddenDecorations, stage)
            for (const layer of layers) layer.look = nothing
            kinds.forEach((kind, i) => Decorations.at(kind).spec = data.look[i])
            for (const layer of layers) layer.look = Decorations
            for (const kind of kinds) tryVerify(() => layers.every(layer => layer.decorationRect(kind) !== null), T.hangLimit, "decoration " + kind)
            const panel = layers[0]._row?.parent ?? all[0].parent.parent
            verify(!panel._zoomMakesRoom, "the dock is not nearly full")
            wait(300)
            const styles = () => JSON.stringify(layers.map(layer => layer._arrangement.places.map(place => place?.simple)))
            const before = styles()
            const spies = layers.map(layer => createTemporaryObject(spyComponent, stage, { target: layer, signalName: "_arrangementChanged" }))

            let largest = 1
            let smallestPitch = Infinity
            const start = all[0].mapToItem(stage, all[0].width / 2, all[0].height / 2)
            const end = all[count - 1].mapToItem(stage, all[count - 1].width / 2, all[count - 1].height / 2)
            for (let step = 0; step <= 60; ++step) {
                mouseMove(stage, start.x + (end.x - start.x) * step / 60, start.y)
                wait(8)
                largest = Math.max(largest, ...all.map(item => item.currentScale))
                smallestPitch = Math.min(smallestPitch, ...all.map(item => item.indicatorPitch))
                compare(styles(), before)
            }
            mouseMove(stage, -1, -1)
            tryVerify(() => all.every(item => item.currentScale === 1))
            compare(styles(), before)
            verify(largest > 2, "zoomed to " + largest)
            verify(smallestPitch < data.icon + 3, "the indicators never followed the zoom")
            compare(spies.reduce((sum, spy) => sum + spy.count, 0), 0, "arrangements during the sweep")
        }

        function test_dotsStayApartWhileZooming_data() {
            const rows = []
            for (const zoomStyle of [0, 1])
                for (const spec of ["", "size=1.6", "size=1.6;background=pill"])
                    for (const spacing of [0, 4])
                        rows.push({ tag: (zoomStyle ? "in-place" : "parabolic") + "-" + spacing + "-" + spec, zoomStyle: zoomStyle, spacing: spacing, spec: spec })
            return rows
        }
        function test_dotsStayApartWhileZooming(data) {
            Object.assign(DockSettings, { iconSize: 24, iconSpacing: data.spacing, maxZoomFactor: 2.0, zoomStyle: data.zoomStyle, previewEnabled: false })
            Decorations.windows.spec = data.spec
            root.width = 640
            const count = data.spacing ? 21 : 25
            for (let i = 0; i < count; ++i)
                DockModel.tasksModel.addTask({ display: "App" + i, AppId: "app" + i, IsWindow: true, IsActive: true, ChildCount: 12 })
            const dock = makeDock(count)
            const all = items(dock)
            const middle = Math.floor(count / 2)
            hoverItem(all[middle])
            tryVerify(() => all[middle].currentScale > 1.95, T.hangLimit, "icon not magnified")
            const layers = all.map(item => T.findFirst(item, o => o.decorationRect !== undefined))
            const rects = layers.map(layer => {
                const r = layer.decorationRect(Decoration.Windows)
                return layer.mapToItem(dock, r.x, r.y, r.width, r.height)
            })
            for (let i = 0; i + 1 < rects.length; ++i)
                verify(rects[i].x + rects[i].width <= rects[i + 1].x + 0.01, "dots " + i + " and " + (i + 1) + " overlap by " + (rects[i].x + rects[i].width - rects[i + 1].x))
        }

        // What Qt 6.12.1 reports when the document portal does not answer in time.
        function keyDrop(text) {
            return {
                hasUrls: true,
                urls: ["X9vb-xvVI8xjnaIZ9UPt3g"],
                text: text,
                getDataAsString: function(format) { return "X9vb-xvVI8xjnaIZ9UPt3g" },
            }
        }

        function test_externalDrop_replaces_a_transfer_key_with_the_listed_files() {
            compare(ExternalDrop.normalizedUrls(keyDrop("file:///tmp/text.txt"), () => ["file:///tmp/listed.txt"]).map(String),
                    ["file:///tmp/listed.txt"])
        }

        function test_externalDrop_replaces_a_transfer_key_with_the_plain_text() {
            compare(ExternalDrop.normalizedUrls(keyDrop("file:///tmp/registered.desktop\n"), () => []).map(String),
                    ["file:///tmp/registered.desktop"])
        }

        function test_externalDrop_never_returns_a_transfer_key() {
            compare(ExternalDrop.normalizedUrls(keyDrop("X9vb-xvVI8xjnaIZ9UPt3g"), () => []), [])
            compare(ExternalDrop.normalizedUrls(keyDrop(undefined), () => []), [])
        }

        function test_externalDrop_keeps_the_portal_answer_over_the_listed_files() {
            const drop = { hasUrls: true, urls: ["file:///run/user/1000/doc/1/a.txt"] }
            compare(ExternalDrop.normalizedUrls(drop, () => ["file:///app/a.txt"]).map(String), ["file:///run/user/1000/doc/1/a.txt"])
        }

        function test_externalDrop_keeps_remote_mime_with_unrelated_local_text_without_native_urls() {
            let drop = {
                hasUrls: false,
                getDataAsString: function(format) { return "https://example.org/document" },
                text: "file:///tmp/unrelated.txt",
            }
            compare(ExternalDrop.normalizedUrls(drop, () => []), ["https://example.org/document"])
        }

        function test_externalDrop_keeps_native_local_urls() {
            let drop = {
                hasUrls: true,
                urls: ["file:///tmp/native.txt"],
                text: "file:///tmp/text.txt",
            }
            compare(ExternalDrop.normalizedUrls(drop, () => []), ["file:///tmp/native.txt"])
        }

        function test_externalDrop_keeps_remote_urls() {
            let drop = { hasUrls: true, urls: ["https://example.org/document"], text: "A document" }
            compare(ExternalDrop.normalizedUrls(drop, () => []), ["https://example.org/document"])
        }

        function test_externalDrop_keeps_remote_url_with_unrelated_local_text() {
            let drop = {
                hasUrls: true,
                urls: ["https://example.org/document"],
                text: "file:///tmp/unrelated.txt",
            }
            compare(ExternalDrop.normalizedUrls(drop, () => []), ["https://example.org/document"])
        }

        function test_externalDrop_parses_uri_list_without_native_urls() {
            let drop = {
                hasUrls: false,
                getDataAsString: function(format) {
                    return "# comment\r\nfile:///tmp/a.txt\r\n\r\nfile:///tmp/b.txt\ninvalid"
                },
            }
            let urls = ExternalDrop.normalizedUrls(drop, () => [])
            compare(urls.map(String), ["file:///tmp/a.txt", "file:///tmp/b.txt"])
        }

        function test_dropDecision_data() {
const files = { copy: true, move: true, files: true, modifiers: 0, urls: 1, launcher: false }
            const dock = { settled: true, target: "trash", highlighted: true }
            const row = (tag, offer, state, expected) => ({
                tag: tag, offer: Object.assign({}, files, offer), dock: Object.assign({}, dock, state), expected: expected })
            return [
                row("files on Trash", {}, {}, "trash"),
                row("a .desktop file on Trash", { launcher: true }, {}, "trash"),
row("Move only, Trash", { copy: false }, {}, "reject"),
                row("Move only, app", { copy: false }, { target: "app" }, "reject"),
                row("Move only, launcher", { copy: false, launcher: true }, { target: "panel" }, "reject"),
                row("Shift asks for Move, Trash", { modifiers: Qt.ShiftModifier }, {}, "reject"),
                row("Shift asks for Move, app", { modifiers: Qt.ShiftModifier }, { target: "app" }, "reject"),
                row("Shift without Move, app", { modifiers: Qt.ShiftModifier, move: false }, { target: "app" }, "open"),
                row("Copy only, Trash", { move: false }, {}, "reject"),
                row("Copy only, app", { move: false }, { target: "app" }, "open"),
                row("no files, Trash", { files: false }, {}, "reject"),
                row("no files, app", { files: false }, { target: "app" }, "open"),
                row("Ctrl, Trash", { modifiers: Qt.ControlModifier }, {}, "reject"),
                row("Alt, Trash", { modifiers: Qt.AltModifier }, {}, "reject"),
                row("Ctrl, app", { modifiers: Qt.ControlModifier }, { target: "app" }, "open"),
                row("no data", { urls: 0 }, {}, "reject"),
                row("dock sliding in, Trash", {}, { settled: false }, "reject"),
                row("dock sliding in, app", {}, { settled: false, target: "app" }, "reject"),
                row("Trash slid under the pointer", {}, { highlighted: false }, "reject"),
                row("app slid under the pointer", {}, { target: "app", highlighted: false }, "reject"),
                row("files on an app", {}, { target: "app" }, "open"),
                row("files on the background", {}, { target: "panel" }, "reject"),
                row("launcher on the background", { launcher: true }, { target: "panel" }, "pin"),
                row("launcher on an app", { launcher: true }, { target: "app" }, "pin"),
                row("launcher outside the panel", { launcher: true }, { target: "" }, "reject"),
                row("files outside the panel", {}, { target: "" }, "reject"),
                row("files on a place for them", {}, { target: "panel", place: 0 }, "keep"),
                row("Shift, on a place", { modifiers: Qt.ShiftModifier }, { target: "panel", place: 0 }, "reject"),
                row("a web link on a place", { files: false }, { target: "panel", place: 0 }, "reject"),
                row("a launcher on a place", { launcher: true }, { target: "panel", place: 0 }, "pin"),
                row("files on a folder", {}, { target: "folder" }, "move"),
                row("Ctrl, folder", { modifiers: Qt.ControlModifier }, { target: "folder" }, "copy"),
                row("Copy only, folder", { move: false }, { target: "folder" }, "copy"),
                row("Shift asks for Move, folder", { modifiers: Qt.ShiftModifier }, { target: "folder" }, "reject"),
                row("Alt asks for a link, folder", { modifiers: Qt.AltModifier }, { target: "folder" }, "reject"),
                row("a web link on a folder", { files: false }, { target: "folder" }, "reject"),
                row("folder slid under the pointer", {}, { target: "folder", highlighted: false }, "reject"),
            ]
        }
        function test_dropDecision(data) {
            compare(ExternalDrop.decide(data.offer, data.dock), data.expected)
        }

        Component {
            id: dragFilesMock
            QtObject {
                property bool redeemable: true
                property var urls: []
                signal released(var urls)
                function release() { return redeemable }
                function discard() {}
                function awaitUrls() { return urls }
            }
        }

        function test_dropOnTrashIsTakenOnlyIfItsFilesCanBeTold() {
            addTasks(["A"])
            DockModel.showTrash(1)
            let dock = makeDock(2)
            let area = findChild(dock, "externalDropArea")
            let trash = items(dock)[1]
            let at = trash.mapToItem(area, trash.width / 2, trash.height / 2)
            for (const redeemable of [true, false]) {
                DockModel.trash.trashed = []
                area._offer = { copy: true, move: true, files: true }
                let files = dragFilesMock.createObject(area, { redeemable: redeemable })
                area._files = files
                tryVerify(() => area._aim(at.x, at.y) && area.dropTarget === trash)
                compare(area._dropFiles({ x: at.x, y: at.y }), redeemable)
                compare(DockModel.trash.trashed.length, 0, "nothing before the check")
                files.released(redeemable ? ["file:///tmp/a.txt"] : [])
                compare(DockModel.trash.trashed.map(String), redeemable ? ["file:///tmp/a.txt"] : [])
                area._finish()
            }
        }

        // --- The user's folders and files ---

        function addStack(name, isFolder = true) {
            DockModel.tasksModel.addTask({ display: name, IsWindow: false, ExtraKind: "stack", CanReorder: true, IsFolder: isFolder })
            DockModel.stacks.fill(DockModel.stacks.list().concat(["file:///" + name + (isFolder ? "" : " file")]))
        }

        function startFileDrag(area, files) {
            area._offer = { copy: true, move: true, files: true }
            area._files = dragFilesMock.createObject(area, { urls: files })
            return area._files
        }

        function test_filesGoIntoTheFolderTheyAreDroppedOn() {
            addTasks(["A"])
            addStack("folder")
            const dock = makeDock(2)
            const area = findChild(dock, "externalDropArea")
            const folder = items(dock)[1]
            const at = folder.mapToItem(area, folder.width / 2, folder.height / 2)
            for (const modifiers of [0, Qt.ControlModifier]) {
                DockModel.stacks.calls = []
                DockModel.trash.heldModifiers = modifiers
                const files = startFileDrag(area, ["file:///tmp/a.txt"])
                tryVerify(() => area._aim(at.x, at.y) && area.dropTarget === folder)
                compare(area.place, -1)
                verify(area._dropFiles({ x: at.x, y: at.y }))
                compare(DockModel.stacks.calls.length, 0, "nothing before the check")
                files.released(["file:///tmp/a.txt"])
                compare(DockModel.stacks.calls.length, 1)
                compare(DockModel.stacks.calls[0].name, "drop")
                compare(DockModel.stacks.calls[0].copy, modifiers !== 0)
                area._finish()
            }
            DockModel.trash.heldModifiers = 0
        }

        function test_filesGoBetweenFolders_data() {
            return [0, 1, 2, 3].map(edge => ({ tag: "edge-" + edge, edge: edge }))
        }
        function test_filesGoBetweenFolders(data) {
            DockView.edge = data.edge
            addTasks(["A", "B"])
            addStack("one")
            addStack("two")
            const dock = makeDock(4)
            const area = findChild(dock, "externalDropArea")
            const its = items(dock)
            // The edges of a folder's icon belong to the places beside it.
            const near = (item, share) => DockView.isVertical
                ? item.mapToItem(area, item.width / 2, item.height * share) : item.mapToItem(area, item.width * share, item.height / 2)
            const cases = [[its[2], 0.1, 0], [its[2], 0.9, 1], [its[3], 0.1, 1], [its[3], 0.95, 2]]
            for (const [item, share, place] of cases) {
                DockModel.stacks.calls = []
                startFileDrag(area, ["file:///tmp/new"])
                const at = near(item, share)
                tryVerify(() => area._aim(at.x, at.y) && area.place === place, 1000, item.displayName + " " + share)
                compare(area.dropTarget, null)
                verify(findChild(dock, "dockPlaceMark").visible || place >= 0)
                verify(area._dropFiles({ x: at.x, y: at.y, hasUrls: true, urls: ["file:///tmp/new"] }))
                compare(DockModel.stacks.calls[0].name, "add")
                compare(DockModel.stacks.calls[0].row, place)
                area._finish()
            }
            // An app away from the folders keeps its whole icon.
            startFileDrag(area, ["file:///tmp/new"])
            const app = near(its[0], 0.95)
            tryVerify(() => area._aim(app.x, app.y) && area.dropTarget === its[0])
            area._finish()
        }

        // On the last app a drop opens the files, as without this feature, until
        // they are held at its edge.
        function test_lastAppGivesItsEdgeOnlyToFilesHeldThere_data() {
            return [{ tag: "alone", trash: false }, { tag: "with trash", trash: true },
                    { tag: "with a divider", trash: true, divider: true }]
        }
        function test_lastAppGivesItsEdgeOnlyToFilesHeldThere(data) {
            if (data.divider) {
                DockSettings.separateRest = true
                DockSettings.dividerMargin = 100
            }
            addTasks(["A", "B"])
            if (data.trash) DockModel.showTrash(2)
            const dock = makeDock(data.trash ? 3 : 2)
            const area = findChild(dock, "externalDropArea")
            const app = items(dock)[1]
            const at = app.mapToItem(area, app.width * 0.95, app.height / 2)
            const aim = () => area.takesFiles ? area._accepted = area._aim(at.x, at.y) : area._aimAtApp(at.x, at.y)
            startFileDrag(area, ["file:///tmp/a.txt"])
            tryVerify(() => { aim(); return area.dropTarget === app })
            compare(area.place, -1)
            area._hold(at.x, at.y)
            compare(area.place, 0)
            compare(area.dropTarget, null)
            aim() // moving within the edge keeps it
            compare(area.place, 0)

            // The source would delete the files after a drop with Shift.
            DockModel.trash.heldModifiers = Qt.ShiftModifier
            if (!data.trash) {
                // No event follows the key: the app takes them again.
                area._recheckPlace(at.x, at.y)
                compare(area.place, -1)
                compare(area.dropTarget, app)
            }
            aim()
            compare(area.place, -1)
            area._finish()
            if (!data.trash) return
            const trash = items(dock)[2]
            const edge = trash.mapToItem(area, trash.width * 0.05, trash.height / 2)
            DockModel.trash.heldModifiers = 0
            startFileDrag(area, ["file:///tmp/a.txt"])
            tryVerify(() => area._aim(edge.x, edge.y) && area.dropTarget === trash)
            area._finish()
        }

        // Icons can move under a resting pointer before the source has told what
        // it drags.
        function test_lateUrlsNeverAimAtAFolder() {
            addTasks(["A"])
            addStack("folder")
            const dock = makeDock(2)
            const area = findChild(dock, "externalDropArea")
            const [app, folder] = items(dock)
            const centre = item => item.mapToItem(area, item.width / 2, item.height / 2)
            const beside = folder.mapToItem(area, folder.width * 0.1, folder.height / 2)
            for (const url of ["file:///tmp/a.txt", "file:///tmp/a.desktop"]) {
                DockModel.stacks.calls = []
                const files = startFileDrag(area, [])
                tryVerify(() => area._aim(beside.x, beside.y) && area.place === 0)
                files.urls = [url]
                const at = centre(folder)
                area._urlsKnown(at.x, at.y)
                verify(area.dropTarget !== folder)
                verify(!area._dropFiles({ x: at.x, y: at.y, hasUrls: true, urls: [url] }))
                compare(DockModel.stacks.calls.length, 0)
                area._finish()
            }
            // An application is pinned where it is.
            const files = startFileDrag(area, [])
            tryVerify(() => area._aim(beside.x, beside.y) && area.place === 0)
            files.urls = ["file:///tmp/a.desktop"]
            area.place = 0 // there is no real drag, which has a position
            const at = centre(app)
            area._urlsKnown(at.x, at.y)
            compare(area.dropTarget, app)
            area._finish()
        }

        function test_firstFolderGoesBehindTheAppsAndBeforeTrash() {
            addTasks(["A", "B"])
            DockModel.showTrash(2)
            const dock = makeDock(3)
            const its = items(dock)
            const edges = dock._stackEdges()
            compare(edges.length, 1)
            verify(edges[0] > its[1].itemCenterX && edges[0] < its[2].itemCenterX)
            // Never where Krema has no access to files.
            compare(dock.stackPlaceAt(edges[0]), 0)
            compare(dock.stackPlaceAt(its[0].itemCenterX), -1)
            compare(dock.stackPlaceAt(its[2].itemCenterX), -1)
        }

        // Folders stand in front of minimized windows, so that is where a new
        // one goes, also from over a window, which takes no files.
        function test_firstFolderGoesInFrontOfMinimizedWindows() {
            addTasks(["A"])
            addWindowTile("one")
            addWindowTile("two")
            DockModel.restCount = 2
            DockSettings.separateRest = true
            const dock = makeDock(3)
            const its = items(dock)
            const edges = dock._stackEdges()
            compare(edges.length, 1)
            verify(edges[0] > its[0].itemCenterX && edges[0] < its[1].itemCenterX)
            compare(dock.stackPlaceAt(its[2].itemCenterX, false), 0)
            compare(dock.stackPlaceAt(its[0].itemCenterX, true), -1)
        }

        function test_newFolderNeverGoesBetweenMinimizedWindows() {
            addTasks(["A"])
            addStack("folder")
            addWindowTile("one")
            addWindowTile("two")
            DockModel.restCount = 3
            const dock = makeDock(4)
            const its = items(dock)
            const edges = dock._stackEdges()
            compare(edges.length, 2)
            verify(edges[1] > its[1].itemCenterX && edges[1] < its[2].itemCenterX)
            compare(dock.stackPlaceAt(its[3].itemCenterX, false), 1)
            // A dragged folder has no place among them either.
            const at = i => its[i].mapToItem(null, its[i].width / 2, 0).x
            dock._dragItem = its[1]
            compare(dock.computeDropIndex(at(3)), 1)
            dock._dragItem = null
        }

        function test_ownFilesNeedNoTransfer() {
            addTasks(["A"])
            addStack("folder")
            const dock = makeDock(2)
            const area = findChild(dock, "externalDropArea")
            const folder = items(dock)[1]
            const at = folder.mapToItem(area, folder.width / 2, folder.height / 2)
            area._offer = { copy: true, move: true, files: true }
            area._own = DockStack.dragged = ["file:///tmp/own.txt"]
            tryVerify(() => area._aim(at.x, at.y))
            verify(area._dropFiles({ x: at.x, y: at.y }))
            compare(DockModel.stacks.calls[0].urls, ["file:///tmp/own.txt"])
            area._finish()
        }

        function test_ownFileReplacedDuringTheDragStays() {
            addTasks(["A"])
            addStack("folder")
            DockModel.showTrash(2)
            const dock = makeDock(3)
            const area = findChild(dock, "externalDropArea")
            DockStack.replaced = true
            for (const target of [items(dock)[1], items(dock)[2]]) {
                const at = target.mapToItem(area, target.width / 2, target.height / 2)
                area._offer = { copy: true, move: true, files: true }
                area._own = DockStack.dragged = ["file:///tmp/own.txt"]
                tryVerify(() => area._aim(at.x, at.y) && area.dropTarget === target)
                area._dropFiles({ x: at.x, y: at.y })
                area._finish()
            }
            compare(DockStack.callsTo("releaseDragged").length, 2)
            compare(DockModel.stacks.calls.length, 0)
            compare(DockModel.trash.trashed, [])
        }

        function test_clickOpensAFolderAndClosesItAgain() {
            addTasks(["A"])
            addStack("folder")
            const dock = makeDock(2)
            const folder = items(dock)[1]
            const p = hoverItem(folder)
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            compare(DockStack.callsTo("show").length, 1)
            compare(DockStack.itemId, DockModel.itemId(1))
            fuzzyCompare(DockStack.callsTo("show")[0].args[1], dock._restCentre(folder), 1)
            // The press closes the popup; the release must not open it again.
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            verify(!DockStack.open)
            compare(DockStack.callsTo("show").length, 1)
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            verify(DockStack.open)
        }

        function test_keyboardHandsOverToTheFolder() {
            addTasks(["A"])
            addStack("folder")
            const dock = makeDock(2)
            dock.startKeyboardNavigation()
            dock.navigateItem(1)
            keyClick(Qt.Key_Return)
            verify(DockStack.open)
            verify(!dock.keyboardNavigating)
        }

        function test_draggingAFolderOffTheDockRemovesOnlyTheEntry() {
            addTasks(["A"])
            addStack("folder")
            const dock = makeDock(2)
            const p = hoverItem(items(dock)[1])
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            for (let i = 1; i <= 10; ++i) mouseMove(stage, p.x, p.y - i * 20)
            const ghost = T.findFirst(dock, o => o.objectName === "dragGhostInDock")
            verify(ghost)
            const label = T.findFirst(ghost, o => o.objectName === "dragRemoveLabel")
            tryCompare(label, "visible", true, T.hangLimit)
            mouseRelease(stage, p.x, p.y - 200, Qt.LeftButton)
            compare(DockActions.callsTo("removeItem").length, 1)
            compare(DockActions.callsTo("removeLauncher").length, 0)
        }

        function addGroupTask(name = "Grouped") {
            let row = DockModel.tasksModel.addTask({
                display: name,
                AppId: name.toLowerCase(),
                IsWindow: true,
                IsGroupParent: true,
            })
            DockModel.tasksModel.addChildTask(row, {
                display: name + " child 1",
                AppId: (name + " child 1").toLowerCase(),
                IsWindow: true,
                IsActive: true,
            })
            DockModel.tasksModel.addChildTask(row, {
                display: name + " child 2",
                AppId: (name + " child 2").toLowerCase(),
                IsWindow: true,
                IsActive: false,
            })
            return row
        }

        function dockTooltip(dock) {
            return T.findFirst(dock, o => o.objectName === "dockTooltip")
        }

        function items(dock) {
            return T.findAll(dock, T.isDockItem).sort((a, b) => a.index - b.index)
        }

        property int settledTurns: 0

        // Lets deferred (Qt.callLater) post-layout delegate setup run.
        function settleDeferredCallbacks() {
            let next = settledTurns + 1
            Qt.callLater(function() {
                Qt.callLater(function() { tc.settledTurns = next })
            })
            tryCompare(tc, "settledTurns", next)
        }

        function makeDock(count) {
            let comp = Qt.createComponent(Qt.resolvedUrl("../../src/qml/main.qml"))
            compare(comp.status, Component.Ready, comp.errorString())
            let dock = createTemporaryObject(comp, stage)
            verify(dock)
            tryVerify(() => items(dock).length === count, T.hangLimit, "expected " + count + " dock items")
            for (let it of items(dock))
                tryVerify(() => it._delegateGeometryReady, T.hangLimit)
            settleDeferredCallbacks()
            tryVerify(() => DockVisibility.panelRect.width > 0)
            return dock
        }

        function test_borderedDotsClearNeighborBadges_data() {
            let rows = []
            for (let edge of [0, 1, 2, 3]) {
                for (let position of [0, 1]) {
                    rows.push({ tag: "edge-" + edge + "-position-" + position, edge: edge, position: position })
                }
            }
            return rows
        }
        function test_borderedDotsClearNeighborBadges(data) {
            DockView.edge = data.edge
            Decorations.badge.slot = T.badgeSlots[data.position]
            DockSettings.attentionAnimation = 0
            DockSettings.iconSize = 24
            DockSettings.iconSpacing = 0
            DockSettings.borderEnabled = true
            addTasks(["A", "B"], { IsActive: true, ChildCount: 3 })
            let dock = makeDock(2)
            let its = items(dock)
            NotificationTracker.setUnread("a", 5)
            NotificationTracker.setUnread("b", 5)
            let badges = its.map(item => T.badge(item))
            tryVerify(() => badges.every(badge => badge.visible))
            let box = item => item.mapToItem(dock, 0, 0, item.width, item.height)
            let apart = (a, b) => a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y || b.y + b.height <= a.y
            for (let width = 1; width <= 6; ++width) {
                DockSettings.borderWidth = width
                tryVerify(() => its.every(item => T.indicatorDots(item).length === 3
                    && T.indicatorDots(item).every(dot => badges.every(badge => apart(box(dot), box(badge))))),
                    T.hangLimit, "border " + width + ": a dot lies under a badge")
            }
        }

        // Item center in stage coordinates (valid while the item is at rest scale 1).
        function centerOf(item) {
            return item.mapToItem(stage, item.width / 2, item.height / 2)
        }

        function awaitRest(dock) {
            tryVerify(() => T.atRest(dock, DockView.isVertical), T.hangLimit)
        }

        function hoverItem(item) {
            let c = centerOf(item)
            mouseMove(stage, c.x, c.y)
            return c
        }

        // Zooms @p item with the pointer on its speaker @p badge and returns a
        // function that tells where the badge is. Without the glide: during one,
        // the dock takes a click by where the icon comes to rest, and the badge is
        // still drawn elsewhere (tst_dock_glide_targets.qml covers that).
        function hoverSpeakerBadge(item, badge) {
            DockSettings.zoomAnimationPreset = 3
            hoverItem(item)
            compare(item.currentScale, DockSettings.maxZoomFactor)
            const centre = () => badge.mapToItem(stage, badge.width / 2, badge.height / 2)
            // The badge moves against the pointer, less each time.
            for (let i = 0; i < 3; ++i) mouseMove(stage, centre().x, centre().y)
            return centre
        }

        // Stops the bounce of @p item once it has reached its top, and returns a
        // function that puts the icon at a height instead. The input region follows
        // a running bounce one turn of the event loop late, so the two cannot be
        // compared.
        function holdBounce(item) {
            let highest = 0
            const follow = () => { highest = Math.max(highest, item.drawnReach) }
            item.drawnReachChanged.connect(follow)
            // Several bounces: a late frame can skip the top of one.
            tryVerify(() => highest > item.animationReach * 0.9, T.hangLimit, "the icon does not bounce to its full height")
            item.drawnReachChanged.disconnect(follow)
            const bounce = Array.from(item.resources).find(o => o.running && o.loops !== undefined)
            verify(bounce, "no running animation")
            bounce.pause()
            const place = T.iconImage(item).transform[item.launching ? 0 : 1]
            const away = DockView.edge === 1 || DockView.edge === 3 ? -1 : 1
            return height => {
                place[DockView.isVertical ? "x" : "y"] = away * height
                compare(item.drawnReach, height, "fixture: the icon is where it was put")
                settleDeferredCallbacks()
            }
        }

        function dockEdges() {
            return [
                { tag: "top", edge: 0 },
                { tag: "bottom", edge: 1 },
                { tag: "left", edge: 2 },
                { tag: "right", edge: 3 },
            ]
        }

        // Painted delegate bounds include Scale/Translate, unlike Flow x/y.
        function drawnBounds(item, target = stage) {
            let near = item.mapToItem(target, 0, 0)
            let far = item.mapToItem(target, item.width, item.height)
            return { x: near.x, y: near.y, width: far.x - near.x, height: far.y - near.y }
        }

        function primaryNear(rect) {
            return DockView.isVertical ? rect.y : rect.x
        }

        function primaryExtent(rect) {
            return DockView.isVertical ? rect.height : rect.width
        }

        function secondaryCenter(rect) {
            return DockView.isVertical ? rect.x + rect.width / 2 : rect.y + rect.height / 2
        }

        function addSeparatedTasks() {
            addTasks(["Pinned A", "Pinned B"], { IsLauncher: true })
            addTasks(["Running A", "Running B"])
            DockModel.pinnedTaskCount = 2
        }

        function separatorOf(dock) {
            return T.findFirst(dock, o => o.objectName === "taskZonesSeparator")
        }

        function verifyRestProxies(dock, its, restBounds) {
            for (let i = 0; i < its.length; ++i) {
                let proxy = drawnBounds(its[i].delegateGeometryTarget, dock)
                fuzzyCompare(proxy.x, restBounds[i].x, 1e-6)
                fuzzyCompare(proxy.y, restBounds[i].y, 1e-6)
                fuzzyCompare(proxy.width, restBounds[i].width, 1e-6)
                fuzzyCompare(proxy.height, restBounds[i].height, 1e-6)
            }
            // A minimize/restore consumer receives the painted REST slot,
            // including separation, never the transient hover translation.
            tryVerify(() => {
                return its.every((it, index) => {
                    let requests = DockModel.delegateGeometryRequests.filter(r => r.index === index)
                    if (requests.length === 0) return false
                    let actual = requests[requests.length - 1].geometry
                    let expected = restBounds[index]
                    return Math.abs(actual.x - expected.x) < 1e-6
                        && Math.abs(actual.y - expected.y) < 1e-6
                        && Math.abs(actual.width - expected.width) < 1e-6
                        && Math.abs(actual.height - expected.height) < 1e-6
                })
            }, T.hangLimit, "published window targets did not match the allocated rest slots")
        }

        function verifySeparatorClearance(dock, its) {
            let before = drawnBounds(its[1])
            let after = drawnBounds(its[2])
            let separator = drawnBounds(separatorOf(dock))
            fuzzyCompare(primaryExtent(separator), 1, 1e-6)
            // The margins of the rest, whatever the zoom.
            const margin = Math.round(DockSettings.iconSize * 0.27)
            fuzzyCompare(primaryNear(separator) - primaryNear(before) - primaryExtent(before), margin, 0.51)
            fuzzyCompare(primaryNear(after) - primaryNear(separator) - primaryExtent(separator), margin, 0.51)
        }

        // --- Layout from settings ---

        function test_oneDelegatePerTask() {
            addTasks(["Dolphin", "Konsole", "Kate"])
            let dock = makeDock(3)
            let its = items(dock)
            compare(its.map(i => i.displayName), ["Dolphin", "Konsole", "Kate"])
            DockModel.tasksModel.addTask({ display: "Okular", IsWindow: true })
            tryVerify(() => items(dock).length === 4)
            DockModel.tasksModel.removeTask(0)
            tryVerify(() => items(dock).length === 3)
            compare(items(dock)[0].displayName, "Konsole")
        }

        function test_iconSizeAndSpacingDriveLayout_data() {
            return [
                { tag: "defaults", size: 48, spacing: 4 },
                { tag: "small-tight", size: 32, spacing: 0 },
                { tag: "large-wide", size: 72, spacing: 16 },
            ]
        }

        function test_iconSizeAndSpacingDriveLayout(data) {
            DockSettings.iconSize = data.size
            DockSettings.iconSpacing = data.spacing
            addTasks(["A", "B", "C"])
            let its = items(makeDock(3))
            for (let i = 0; i < 3; i++) compare(its[i].width, data.size)
            tryCompare(its[1], "x", its[0].x + data.size + data.spacing)
            tryCompare(its[2], "x", its[1].x + data.size + data.spacing)
            compare(its[0].y, its[1].y)
        }

        function test_spacingChangeRelayoutsLive() {
            addTasks(["A", "B"])
            let its = items(makeDock(2))
            tryCompare(its[1], "x", its[0].x + 48 + 4)
            DockSettings.iconSpacing = 12
            tryCompare(its[1], "x", its[0].x + 48 + 12)
            DockSettings.iconSize = 64
            tryCompare(its[1], "x", its[0].x + 64 + 12)
        }

        function test_panelHugsContent() {
            addTasks(["A", "B", "C", "D", "E"])
            makeDock(5)
            // Panel = content + large spacing on both sides (5*48 + 4*4 = 256).
            let expected = Math.max(5 * 48 + 4 * 4 + Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 6)
            tryVerify(() => DockVisibility.panelRect.width === expected, T.hangLimit,
                      "panel width " + DockVisibility.panelRect.width + " != " + expected)
            let before = DockVisibility.panelRect.width
            DockSettings.iconSize = 64
            tryVerify(() => DockVisibility.panelRect.width > before, T.hangLimit, "panel did not grow with icon size")
        }

        function test_panelIsCenteredOnBottomEdge() {
            addTasks(["A", "B", "C"])
            makeDock(3)
            tryVerify(() => Math.abs(DockVisibility.panelRect.x + DockVisibility.panelRect.width / 2 - stage.width / 2) < 1)
            verify(DockVisibility.panelRect.y + DockVisibility.panelRect.height <= stage.height)
            verify(DockVisibility.panelRect.y > stage.height / 2, "bottom dock panel must sit in the lower half")
        }

        function test_visibleGapUsesRequestedPaddingAndKeepsInwardShadowReserve_data() {
            return dockEdges()
        }

        function test_visibleGapUsesRequestedPaddingAndKeepsInwardShadowReserve(data) {
            DockView.edge = data.edge
            const requestedGap = 12
            const shadowReserve = 60
            DockView.floatingPadding = requestedGap
            DockView.shadowOverflow = shadowReserve
            addTasks(["A", "B"])

            // Match the secondary surface extent used by production:
            // visible panel depth + the larger inward reserve + floating gap.
            const panelDepth = DockSettings.iconSize + Kirigami.Units.largeSpacing * 2
            const surfaceDepth = panelDepth + Math.max(DockView.animationOverflowHeight(), shadowReserve)
                + requestedGap
            if (data.edge === 0 || data.edge === 1)
                root.height = surfaceDepth
            else
                root.width = surfaceDepth

            makeDock(2)
            const panel = DockVisibility.panelRect
            const outwardGap = data.edge === 0
                ? panel.y
                : data.edge === 1
                    ? stage.height - panel.y - panel.height
                    : data.edge === 2
                        ? panel.x
                        : stage.width - panel.x - panel.width
            const inwardGap = data.edge === 0
                ? stage.height - panel.y - panel.height
                : data.edge === 1
                    ? panel.y
                    : data.edge === 2
                        ? stage.width - panel.x - panel.width
                        : panel.x
            // The visible gap follows the requested padding. Only the
            // opposite side checks shadow reserve; an outward shadow may be
            // clipped by the physical output edge.
            compare(outwardGap, requestedGap,
                    data.tag + " visible outward gap was " + outwardGap)
            verify(panel.x >= 0 && panel.y >= 0
                   && panel.x + panel.width <= stage.width
                   && panel.y + panel.height <= stage.height,
                   data.tag + " panel escaped allocated surface")
            verify(inwardGap >= shadowReserve,
                   data.tag + " surface lost inward shadow reserve: " + inwardGap)
        }

        function test_verticalDockStacksItems() {
            DockView.edge = 2
            addTasks(["A", "B", "C"])
            let its = items(makeDock(3))
            compare(its[0].height, 48)
            compare(its[0].x, its[1].x)
            tryCompare(its[1], "y", its[0].y + 48 + 4)
            verify(DockVisibility.panelRect.x < stage.width / 2, "left dock panel must sit on the left")
        }

        function test_iconSymmetricalPaddingAllEdges_data() {
            let rows = []
            for (let edge of dockEdges()) {
                for (let size of [24, 32, 48, 64, 96])
                    rows.push({ tag: edge.tag + "-" + size, edge: edge.edge, size: size })
            }
            return rows
        }

        function test_iconSymmetricalPaddingAllEdges(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = data.size
            DockSettings.maxZoomFactor = 1
            addTasks(["A", "B", "C"])
            let its = items(makeDock(3))
            let panel = its[0].parent.parent
            verify(panel.restEdgePos !== undefined, "dock panel not found")
            for (let item of its) {
                let icon = T.iconImage(item)
                verify(icon)
                let bounds = drawnBounds(icon, panel)
                let near = DockView.isVertical ? bounds.x : bounds.y
                let extent = DockView.isVertical ? bounds.width : bounds.height
                let far = (DockView.isVertical ? panel.width : panel.height) - near - extent
                fuzzyCompare(near, Kirigami.Units.largeSpacing, 1e-6)
                fuzzyCompare(far, Kirigami.Units.largeSpacing, 1e-6)
                fuzzyCompare(extent, data.size, 1e-6)
            }
        }

        function test_zoomOnlySlidesTheSeparator_data() {
            return dockEdges()
        }

        function test_zoomOnlySlidesTheSeparator(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = 32
            DockSettings.iconSpacing = 7
            DockSettings.maxZoomFactor = 2.2
            DockSettings.separateLaunchers = true
            DockSettings.previewEnabled = false
            addSeparatedTasks()
            const dock = makeDock(4)
            const its = items(dock)
            const panel = its[0].parent.parent
            const separator = separatorOf(dock)
            verify(separator.visible)
            const rest = drawnBounds(separator, dock)
            const icon = drawnBounds(T.iconImage(its[1]), dock)
            // As long as the icons are at rest, beside them.
            const across = DockView.isVertical ? ["x", "width"] : ["y", "height"]
            for (const key of across) fuzzyCompare(rest[key], icon[key], 0.51)

            const point = centerOf(its[2])
            mouseMove(stage, point.x, point.y)
            tryCompare(panel, "zoomAmount", 1)
            verify(its[2].currentScale > 2)
            const zoomed = drawnBounds(separator, dock)
            verify(Math.abs(primaryNear(zoomed) - primaryNear(rest)) > 5)
            for (const key of ["width", "height", across[0]]) fuzzyCompare(zoomed[key], rest[key], 1e-6)
            compare(separator.opacity, 1)
            verifySeparatorClearance(dock, its)
        }

        function test_separatorColorFollowsThePanel_data() {
            return [
                { tag: "dark", background: "#99101010", white: true },
                { tag: "light", background: "#99f0f0f0", white: false },
            ]
        }
        function test_separatorColorFollowsThePanel(data) {
            DockView.backgroundColor = data.background
            DockSettings.separateLaunchers = true
            addSeparatedTasks()
            const color = separatorOf(makeDock(4)).color
            compare(color.r, data.white ? 1 : 0)
            fuzzyCompare(color.a, data.white ? 0.29 : 0.17, 0.01)
        }

        function test_hoveredIndexHitTestWithSymmetricPadding_data() {
            return dockEdges()
        }

        function test_hoveredIndexHitTestWithSymmetricPadding(data) {
            DockView.edge = data.edge
            DockSettings.maxZoomFactor = 1
            DockSettings.previewEnabled = false
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            for (let i = 0; i < its.length; ++i) {
                let icon = T.iconImage(its[i])
                verify(icon)
                let point = centerOf(icon)
                mouseMove(stage, point.x, point.y)
                tryCompare(dock, "hoveredIndex", i)
                compare(dock.hoveredName, ["A", "B", "C"][i])
            }
        }

        function test_crowdedDockZoomKeepsBadgeInsideSurface_data() {
            return [
                { tag: "19-icons-top-left-dot", edge: 0, count: 19, size: 96, spacing: 2, pos: 1, mode: 1 },
                { tag: "19-icons-top-left-number", edge: 0, count: 19, size: 96, spacing: 2, pos: 1, mode: 0 },
                { tag: "18-icons-bottom-left-number", edge: 1, count: 18, size: 96, spacing: 3, pos: 1, mode: 0 },
                { tag: "19-icons-bottom-right-number", edge: 1, count: 19, size: 96, spacing: 2, pos: 0, mode: 0 },
            ]
        }

        function test_crowdedDockZoomKeepsBadgeInsideSurface(data) {
            root.width = 1920
            root.height = 316
            DockView.edge = data.edge
            DockSettings.iconSize = data.size
            DockSettings.iconSpacing = data.spacing
            DockSettings.maxZoomFactor = 2.0
            Decorations.badge.slot = T.badgeSlots[data.pos]
            Decorations.badge.style = T.badgeStyles[data.mode]
            DockSettings.attentionAnimation = 0
            DockSettings.previewEnabled = false
            let names = []
            for (let i = 0; i < data.count; ++i)
                names.push("App" + i)
            addTasks(names, { AppId: "org.kde.dolphin" })
            NotificationTracker.setUnread("org.kde.dolphin", 12)
            let dock = makeDock(data.count)
            let its = items(dock)
            let targetIndex = data.pos === 1 ? 0 : data.count - 1
            let target = its[targetIndex]
            hoverItem(target)
            tryCompare(dock, "hoveredIndex", targetIndex)
            tryVerify(() => Math.abs(target.currentScale - 2.0) < 0.05, T.hangLimit)
            let badge = T.badge(target)
            verify(badge && badge.visible)
            let b = drawnBounds(badge, dock)
            verify(b.x >= -0.01, "badge left edge " + b.x + " < 0")
            verify(b.x + b.width <= dock.width + 0.01, "badge right edge " + (b.x + b.width) + " > " + dock.width)
            verify(b.y >= -0.01, "badge top edge " + b.y + " < 0")
            verify(b.y + b.height <= dock.height + 0.01, "badge bottom edge " + (b.y + b.height) + " > " + dock.height)
        }

        function test_overfullRowHoversTheVisibleEdgeIcon_data() {
            let rows = []
            for (const spread of [0.6, 1.2, 2.4]) {
                for (const style of [0, 1])
                    rows.push({ tag: "spread" + spread + "-style" + style, spread: spread, style: style })
            }
            return rows
        }

        // Icon 0 rests entirely off screen; hovering the visible icon next to
        // the edge must not bring it in and hand it the hover (and the click).
        function test_overfullRowHoversTheVisibleEdgeIcon(data) {
            root.width = 1280
            root.height = 316
            DockSettings.iconSize = 64
            DockSettings.iconSpacing = 0
            DockSettings.maxZoomFactor = 2.0
            DockSettings.zoomSpreadFactor = data.spread
            DockSettings.zoomStyle = data.style
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            let names = []
            for (let i = 0; i < 22; ++i)
                names.push("App" + i)
            addTasks(names)
            let dock = makeDock(22)
            let its = items(dock)
            verify(drawnBounds(its[0]).x + 64 <= 0.01, "fixture: icon 0 rests off screen")
            mouseMove(stage, 10, centerOf(its[1]).y)
            tryCompare(dock, "hoveredIndex", 1)
            settleDeferredCallbacks()
            compare(dock.hoveredIndex, 1)
        }

        // The end icon of a nearly full row is kept on screen and overlaps its
        // taller neighbour, which must stay hovered where only it is drawn.
        function test_crowdedRowHoversTheExposedEndOfATallerIcon_data() {
            return dockEdges()
        }

        function test_crowdedRowHoversTheExposedEndOfATallerIcon(data) {
            const vertical = data.edge >= 2
            root.width = vertical ? 316 : 1280
            root.height = vertical ? 1280 : 316
            DockView.edge = data.edge
            DockSettings.iconSize = 64
            DockSettings.iconSpacing = 0
            DockSettings.maxZoomFactor = 2.0
            DockSettings.zoomSpreadFactor = 0.8
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            let names = []
            for (let i = 0; i < 20; ++i)
                names.push("App" + i)
            addTasks(names)
            let dock = makeDock(20)
            let its = items(dock)

            const move = (along, across) => vertical ? mouseMove(stage, across, along) : mouseMove(stage, along, across)
            const rest = centerOf(its[1])
            move(71, vertical ? rest.x : rest.y)
            tryVerify(() => its[1].currentScale > 1.5, T.hangLimit)
            settleDeferredCallbacks()

            const first = drawnBounds(its[0])
            const second = drawnBounds(its[1])
            // Just inside the second icon's end away from the screen edge.
            const across = data.edge === 0 ? second.y + second.height - 3
                         : data.edge === 1 ? second.y + 3
                         : data.edge === 2 ? second.x + second.width - 3
                         : second.x + 3
            const centre = rect => primaryNear(rect) + primaryExtent(rect) / 2
            verify(Math.abs(centre(first) - 71) < Math.abs(centre(second) - 71), "fixture: the first icon is closer")
            verify(primaryNear(second) < 71, "fixture: the second icon is under the pointer")
            verify(vertical ? across < first.x || across > first.x + first.width
                            : across < first.y || across > first.y + first.height, "fixture: the first icon is shorter")

            move(71, across)
            tryCompare(dock, "hoveredIndex", 1)
        }

        function test_theIconAtRestUnderThePointerIsHovered_data() {
            const rows = []
            for (const e of dockEdges())
                for (const [zoom, full, icon, spread, spacing] of [[1.8, true, 48, 1.2, 4], [2.2, false, 48, 1.2, 4], [8, true, 48, 1.2, 4], [2, true, 96, 2.4, 4], [8, false, 96, 0.6, 0]])
                    rows.push({ tag: e.tag + "-" + icon + "px-" + zoom + "x" + (full ? "-full" : ""), edge: e.edge, zoom: zoom, icon: icon, set: icon, spread: spread, spacing: spacing, room: full ? 30 : 0 })
            // Too long for the screen with the set size: smaller icons, and 44 px
            // free at both ends.
            for (const e of dockEdges())
                rows.push({ tag: e.tag + "-shrunk", edge: e.edge, zoom: 2, icon: 80, set: 96, spread: 2.4, spacing: 4, room: 88 })
            return rows
        }

        // From one end of the dock to the other and back, with the app menu
        // button, the separator and the Trash in it.
        function test_theIconAtRestUnderThePointerIsHovered(data) {
            const vertical = data.edge >= 2
            const depth = DockView.surfaceHeight(data.icon, 8, data.zoom, vertical ? 278 : 36, 8)
            const count = 10
            // Icons, spacing, separator and padding of the panel, and some room.
            const length = data.room ? (count + 2) * (data.icon + data.spacing) + 1 + 16 + data.room : 1600
            root.width = vertical ? depth : length
            root.height = vertical ? length : depth
            DockView.edge = data.edge
            Object.assign(DockSettings, { iconSize: data.set, iconSpacing: data.spacing, maxZoomFactor: data.zoom, zoomSpreadFactor: data.spread, zoomAnimationPreset: 3,
                previewEnabled: false, separateLaunchers: true, appMenuEnabled: true, appMenuPosition: 0 })
            for (let i = 0; i < count; ++i)
                addTasks(["App" + i], { IsWindow: i >= 4, IsLauncher: i < 4 })
            DockModel.pinnedTaskCount = 4
            DockModel.showTrash(count)
            const dock = makeDock(count + 1)
            tryVerify(() => dock.appMenuButton !== null && !dock.appMenuButton.appearing, T.hangLimit)
            compare(dock.taskZoneBoundary, 4)
            DockView.fittedIconSize = data.icon
            awaitRest(dock)

            const entries = [dock.appMenuButton].concat(items(dock))
            const slots = entries.map(item => centerOf(item))
            const along = point => vertical ? point.y : point.x
            const reach = data.icon / 2 - 1
            const path = []
            for (let p = Math.ceil(along(slots[0])) - reach; p <= along(slots[slots.length - 1]) + reach; p += 7) path.push(p)
            // The first and the last pixel of every icon.
            for (const slot of slots) path.push(Math.ceil(along(slot) - data.icon / 2), Math.ceil(along(slot) + data.icon / 2) - 1)
            path.sort((a, b) => a - b)
            let steps = 0
            for (const position of path.concat(path.slice().reverse())) {
                const distances = slots.map(slot => Math.abs(along(slot) - position))
                const nearest = Math.min(...distances)
                const expected = distances.indexOf(nearest)
                mouseMove(stage, vertical ? slots[0].x : position, vertical ? position : slots[0].y)
                // Between two icons of a zone either will do; the divider is the dock's.
                if (nearest > data.icon / 2) {
                    const before = slots.filter(slot => along(slot) < position).length
                    verify(before === 5 || dock.hoveredItem, "nothing at " + position)
                    continue
                }
                compare(entries.indexOf(dock.hoveredItem), expected, "at " + position)
                // It stays while the pointer rests.
                if (++steps % 6) continue
                settleDeferredCallbacks()
                compare(entries.indexOf(dock.hoveredItem), expected, "at rest at " + position)
            }
        }

        // What DockView fits the icon size to: every icon with the app menu
        // button and the Trash, and the separator.
        function test_reportsTheRowThatHasToFit() {
            Object.assign(DockSettings, { iconSpacing: 4, separateLaunchers: true, appMenuEnabled: true, previewEnabled: false })
            addTasks(["A", "B"], { IsWindow: false, IsLauncher: true })
            addTasks(["C"])
            DockModel.pinnedTaskCount = 2
            DockModel.showTrash(3)
            makeDock(4)
            tryVerify(() => DockView.row?.slots === 5)
            compare(DockView.row, { slots: 5, spacing: 4, dividers: [27], endPadding: 8 })
            DockSettings.iconSpacing = 10
            compare(DockView.row, { slots: 5, spacing: 10, dividers: [27], endPadding: 8 })
        }

        // The icons change size at once, so the panel's thickness does too: on
        // the right and bottom edges they hang on its inner side.
        function test_thicknessFollowsTheIconsAtOnce_data() {
            return dockEdges()
        }

        function test_thicknessFollowsTheIconsAtOnce(data) {
            DockView.edge = data.edge
            Object.assign(DockSettings, { iconSize: 64, previewEnabled: false })
            addTasks(["A", "B", "C"])
            const dock = makeDock(3)
            const panel = items(dock)[1].parent.parent
            verify(panel.zoomAmount !== undefined)
            awaitRest(dock)
            const vertical = data.edge >= 2
            const thickness = () => vertical ? panel.width : panel.height
            const before = thickness()
            DockSettings.iconSize = 40
            compare(thickness(), before - 24)
        }

        // The whole magnified icon takes the pointer, out to its far end, and
        // a name past double size stands clear of it.
        function test_highestZoomKeepsTheIconInReachAndTheNameClear_data() {
            return dockEdges()
        }

        function test_highestZoomKeepsTheIconInReachAndTheNameClear(data) {
            const vertical = data.edge >= 2
            const depth = DockView.surfaceHeight(48, 8, 8.0, vertical ? 278 : 36, 8)
            root.width = vertical ? depth : 1280
            root.height = vertical ? 1280 : depth
            DockView.edge = data.edge
            DockSettings.iconSize = 48
            DockSettings.maxZoomFactor = 8.0
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            addTasks(["App0", "App1", "App2", "App3", "App4"], { IsWindow: false, IsLauncher: true })
            let dock = makeDock(5)
            let middle = items(dock)[2]

            const rest = centerOf(middle)
            mouseMove(stage, rest.x, rest.y)
            tryVerify(() => middle.currentScale > 7.9, T.hangLimit)
            const icon = drawnBounds(T.iconImage(middle))
            const farEnd = data.edge === 0 ? Qt.point(rest.x, icon.y + icon.height - 2)
                         : data.edge === 1 ? Qt.point(rest.x, icon.y + 2)
                         : data.edge === 2 ? Qt.point(icon.x + icon.width - 2, rest.y)
                         : Qt.point(icon.x + 2, rest.y)
            mouseMove(stage, farEnd.x, farEnd.y)
            settleDeferredCallbacks()
            compare(dock.hoveredIndex, 2)

            // Input follows the icons as they are drawn, not the zoom's reserve.
            for (const it of items(dock)) {
                const drawn = drawnBounds(T.iconImage(it))
                verify(takesInput(drawn.x + drawn.width / 2, drawn.y + drawn.height / 2), "icon " + it.index)
            }
            const end = drawnBounds(items(dock)[4])
            const beside = vertical ? Qt.point(farEnd.x, end.y + end.height + 3) : Qt.point(end.x + end.width + 3, farEnd.y)
            verify(!takesInput(beside.x, beside.y), "blank space beside the icons takes input")
            verify(middle.currentScale > 7.9)

            let tooltip = dockTooltip(dock)
            tryVerify(() => tooltip.visible, T.hangLimit)
            const label = drawnBounds(tooltip)
            verify(data.edge === 0 ? label.y >= icon.y + icon.height
                 : data.edge === 1 ? label.y + label.height <= icon.y
                 : data.edge === 2 ? label.x >= icon.x + icon.width
                 : label.x + label.width <= icon.x, "the name covers the icon")
            verify(label.x >= 0 && label.y >= 0 && label.x + label.width <= root.width && label.y + label.height <= root.height,
                   "the name leaves the surface")
        }

        function takesInput(x, y) {
            return DockVisibility.extraInputRects.some(r => x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height)
        }

        // What a magnified end icon (or the background around it) reaches past
        // the panel belongs to the dock, before the panel's start as well.
        function test_magnifiedEndsKeepThePointerPastThePanel_data() {
            const rows = []
            for (const e of dockEdges().filter(e => e.edge === 1 || e.edge === 2))
                for (const style of [0, 1])
                    for (const last of [false, true])
                        rows.push({ tag: e.tag + "-style" + style + (last ? "-last" : "-first"), edge: e.edge, style: style, last: last })
            return rows
        }
        function test_magnifiedEndsKeepThePointerPastThePanel(data) {
            const vertical = data.edge >= 2
            const depth = DockView.surfaceHeight(48, 8, 4.0, vertical ? 278 : 36, 8)
            root.width = vertical ? depth : 1280
            root.height = vertical ? 1280 : depth
            DockView.edge = data.edge
            DockSettings.iconSize = 48
            DockSettings.maxZoomFactor = 4.0
            DockSettings.zoomStyle = data.style
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            addTasks(["App0", "App1", "App2", "App3", "App4"], { IsWindow: false, IsLauncher: true })
            const dock = makeDock(5)
            const index = data.last ? 4 : 0
            const end = items(dock)[index]
            const panel = end.parent.parent
            const rest = centerOf(end)
            mouseMove(stage, rest.x, rest.y)
            tryVerify(() => end.currentScale > 3.9, T.hangLimit)
            const out = (data.last ? 1 : -1) * 38
            mouseMove(stage, rest.x + (vertical ? 0 : out), rest.y + (vertical ? out : 0))
            settleDeferredCallbacks()
            verify(data.last ? panel.mouseX > (vertical ? panel.height : panel.width) : panel.mouseX < 0, "fixture: past the panel")
            verify(dock._zoomActive, "the zoom collapsed")
            wait(50)
            verify(end.currentScale > 2.5, "scale " + end.currentScale)
            if (data.style === 1)
                compare(dock.hoveredIndex, index)
            mouseMove(stage, -1, -1)
            tryCompare(end, "currentScale", 1.0)
        }

        // A bouncing icon takes input where it is drawn. A pointer it rises
        // from stays on it, but clicks and the wheel there go to a neighbour
        // drawn behind it, on the panel to the icon, else to the window below.
        // In a dock at rest the region does not follow the icon.
        function test_bouncingIconTakesInputWhereItIsDrawn_data() {
            return dockEdges().map(e => {
                const alone = e.edge === 0 || e.edge === 3
                return { tag: e.tag + (alone ? "-alone" : "-over-neighbour"), edge: e.edge, style: alone ? 0 : 1 }
            })
        }
        function test_bouncingIconTakesInputWhereItIsDrawn(data) {
            const vertical = data.edge >= 2
            const zoom = 8
            const reach = 14
            const depth = DockView.surfaceHeight(48, 8, zoom, vertical ? 278 : 36, 8)
            root.width = vertical ? depth : 1600
            root.height = vertical ? 1600 : depth
            DockView.edge = data.edge
            DockSettings.iconSize = 48
            DockSettings.maxZoomFactor = zoom
            DockSettings.zoomStyle = data.style
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            DockSettings.attentionAnimation = 1
            DockSettings.attentionAnimationDuration = 0
            addTasks(["A", "B", "C"])
            const dock = makeDock(3)
            const item = items(dock)[1]
            const badge = T.findFirst(item, o => o.objectName === "audioBadge")
            DockModel.media.setIndicator(1, 1)
            const panel = item.parent.parent
            // Outside the item by @p out, on the side away from the screen edge.
            const past = out => {
                const icon = drawnBounds(item)
                return data.edge === 0 ? Qt.point(icon.x + icon.width / 2, icon.y + icon.height + out)
                    : data.edge === 1 ? Qt.point(icon.x + icon.width / 2, icon.y - out)
                    : data.edge === 2 ? Qt.point(icon.x + icon.width + out, icon.y + icon.height / 2)
                    : Qt.point(icon.x - out, icon.y + icon.height / 2)
            }
            // From the end of the item at the screen edge.
            const above = out => past(out - item.secondaryExtent(item.currentScale))
            settleDeferredCallbacks()

            const before = DockVisibility.panelReports
            NotificationTracker.setUnread("b", 1)
            const lift = holdBounce(item)
            lift(reach)
            compare(DockVisibility.extraInputRects.length, 0)
            compare(DockVisibility.panelReports, before, "region updates for a dock at rest")

            // On the end at the screen edge, which the icon rises from.
            const inside = past(3 - item.secondaryExtent(1))
            mouseMove(stage, inside.x, inside.y)
            tryVerify(() => item.currentScale > zoom - 0.1, T.hangLimit)
            for (const height of [reach, 6, 0, 6, reach, 0]) {
                lift(height)
                compare(dock.hoveredIndex, 1)
                const top = height * item.currentScale
                verify(!takesInput(past(top + 10).x, past(top + 10).y), "empty space above an icon at height " + height + " takes input")
                verify(height === 0 || takesInput(past(top - 10).x, past(top - 10).y), "the icon risen to " + height + " takes no input")
            }

            // Where the icon was, 30 px past the panel.
            const depthOf = p => vertical ? p.x - panel.x : p.y - panel.y
            const thickness = vertical ? panel.width : panel.height
            let out = 0
            const beyond = p => data.edge === 1 || data.edge === 3 ? -depthOf(p) : depthOf(p) - thickness
            while (beyond(above(out)) < 30) ++out
            lift(reach)
            // The speaker badge rises along, so it stays clickable.
            const speaker = badge.mapToItem(stage, badge.width / 2, badge.height / 2)
            verify(item.badgeAt(item.mapFromItem(stage, speaker.x, speaker.y)) && takesInput(speaker.x, speaker.y), "the badge was left behind")

            const left = above(out)
            dock.trackPointer(left.x, left.y)
            compare(dock.hoveredIndex, 1, "a pointer the icon rises from loses it")
            compare(takesInput(left.x, left.y), data.style === 1)
            mouseClick(stage, left.x, left.y)
            mouseWheel(stage, left.x, left.y, 0, 120)
            const neighbour = dock._pointerTarget()?.item.index ?? -1
            verify(data.style === 0 ? neighbour === -1 : neighbour === 0 || neighbour === 2, "target " + neighbour)
            compare(DockActions.callsTo("activate").map(c => c.args[0]), data.style === 0 ? [] : [neighbour])
            compare(DockActions.callsTo("cycleWindows").map(c => c.args[0]), data.style === 0 ? [] : [neighbour])

            // On the panel, a click on the resting place is one on the icon.
            if (data.style === 0) {
                mouseClick(stage, inside.x, inside.y)
                compare(DockActions.callsTo("activate").map(c => c.args[0]), [1])
            }

            // A click above the resting icon is not one on it either.
            lift(0)
            dock.trackPointer(past(30).x, past(30).y)
            compare(dock.hoveredIndex, -1)
        }

        // A launch bounce passes the pointer's place every few frames. That
        // must not keep the zoom of a pointer that has left.
        function test_leavingBelowABouncingIconEndsTheZoom() {
            root.width = 800
            root.height = DockView.surfaceHeight(24, 8, 8, 36, 8)
            DockSettings.iconSize = 24
            DockSettings.maxZoomFactor = 8
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            addTasks(["A", "B", "C"])
            const dock = makeDock(3)
            const item = items(dock)[1]
            const panel = item.parent.parent
            const x = centerOf(item).x
            const y = panel.mapToItem(stage, 0, panel.height - 46).y
            mouseMove(stage, x, centerOf(item).y)
            tryVerify(() => item.currentScale > 7.9, T.hangLimit)
            mouseMove(stage, x, y)
            // Driven here: the real duration depends on the desktop's settings.
            const lift = up => { item.drawnReach = up ? 8 : 0; wait(50) }
            item.animationReach = 8
            lift(true)
            verify(dock._belowLiftedIcon(), "fixture: the icon is off the pointer")
            mouseMove(stage, -1, -1)
            verify(dock._zoomActive, "the zoom does not wait for the icon")
            for (let i = 0; i < 6; ++i) lift(i % 2 === 1)
            verify(!dock._zoomActive, "the bounce holds the zoom")
        }

        // The pointer's target is the icon seen under it, in front of the
        // others; the spacing counts only where no icon is drawn.
        function test_targetIsTheFrontIconAsDrawn_data() {
            // The sweep runs along the dock: a vertical one differs in its axes only.
            const rows = []
            for (const e of dockEdges().filter(e => e.edge === 1 || e.edge === 2))
                for (const style of [0, 1])
                    for (const count of e.edge === 1 ? [6, 20] : [20])
                        for (const zoom of e.edge === 1 ? [1.8, 8] : [8])
                            rows.push({ tag: e.tag + "-style" + style + "-" + count + "icons-" + zoom + "x", edge: e.edge, style: style, count: count, zoom: zoom })
            return rows
        }
        function test_targetIsTheFrontIconAsDrawn(data) {
            const vertical = data.edge >= 2
            const depth = DockView.surfaceHeight(48, 8, data.zoom, vertical ? 278 : 36, 8)
            root.width = vertical ? depth : 1108
            root.height = vertical ? 1108 : depth
            DockView.edge = data.edge
            DockSettings.iconSize = 48
            DockSettings.iconSpacing = 4
            DockSettings.maxZoomFactor = data.zoom
            DockSettings.zoomStyle = data.style
            DockSettings.zoomAnimationPreset = 3
            DockSettings.previewEnabled = false
            const names = []
            for (let i = 0; i < data.count; ++i) names.push("App" + i)
            addTasks(names, { IsWindow: false, IsLauncher: true })
            const dock = makeDock(data.count)
            const its = items(dock)
            const panel = its[0].parent.parent
            const start = primaryNear(drawnBounds(its[0]))
            const length = data.count * 52 - 4
            const across = vertical ? centerOf(its[0]).x : centerOf(its[0]).y
            // Every 7 px, and halfway between any two icons.
            const cursors = []
            for (let x = start - 6; x <= start + length + 6; x += 7) cursors.push(x)
            for (let i = 1; i < data.count; ++i) cursors.push(start + i * 52 - 2)

            let onIcon = 0
            for (const cursor of cursors) {
                const x = vertical ? across : cursor
                const y = vertical ? cursor : across
                const last = dock.hoveredIndex
                mouseMove(stage, x, y)
                // Hover engages the zoom, which then moves the icons.
                dock.updateHoveredItem()
                dock.updateHoveredItem()
                const slots = its.map(it => {
                    const r = drawnBounds(it)
                    return { near: primaryNear(r), far: primaryNear(r) + primaryExtent(r), z: it.z }
                })
                let front = -1
                slots.forEach((slot, i) => {
                    if (cursor >= slot.near && cursor <= slot.far && (front < 0 || slot.z >= slots[front].z)) front = i
                })
                if (front < 0) continue
                ++onIcon
                compare(dock.hoveredIndex, front, "cursor " + cursor + " of " + start + " to " + (start + length))
                if (data.zoom > 2) continue

                // The choice of v0.14: closest slot, the spacing included.
                let old = -1
                let best = Infinity
                let second = Infinity
                slots.forEach((slot, i) => {
                    const half = (slot.far - slot.near) / 2
                    let dist = Math.abs(cursor - (slot.near + slot.far) / 2)
                    if (data.style === 0) {
                        if (dist > half + 2) return
                    } else {
                        dist /= half
                        if (dist >= (i === last ? 1.25 : 1)) return
                        if (i === last) dist *= 0.75
                    }
                    if (dist < best) { second = best; best = dist; old = i }
                    else second = Math.min(second, dist)
                })
                // Rounding decides between two icons that are equally close, or
                // rest equally close and moved for lack of room.
                if ((cursor - start + 2) % 52 === 0) continue
                if (old >= 0 && second - best > 1e-3 && cursor >= slots[old].near && cursor <= slots[old].far)
                    compare(dock.hoveredIndex, old, "differs from v0.14 at " + cursor)
            }
            verify(onIcon > cursors.length * 0.7, "fixture: " + onIcon + " of " + cursors.length + " on an icon")
        }

        function test_offscreenIconBadgeDoesNotIntrudeIntoVisibleNeighbor() {
            root.width = 1280
            root.height = 316
            DockView.edge = 1
            DockSettings.iconSize = 96
            DockSettings.iconSpacing = 2
            DockSettings.maxZoomFactor = 2.0
            Decorations.badge.slot = Decoration.TopRight
            Decorations.badge.style = Decoration.Number
            Decorations.status.style = Decoration.Icon
            DockSettings.attentionAnimation = 0
            DockSettings.previewEnabled = false
            let names = []
            for (let i = 0; i < 16; ++i)
                names.push("App" + i)
            addTasks(names)
            NotificationTracker.setUnread("app15", 5)
            let dock = makeDock(16)
            let its = items(dock)
            let offscreenItem = its[15]
            let neighborItem = its[14]
            let offscreenBadge = T.badge(offscreenItem)
            verify(offscreenBadge && offscreenBadge.visible)
            let badgeBounds = drawnBounds(offscreenBadge, dock)
            let neighborIconBounds = drawnBounds(T.iconImage(neighborItem), dock)
            verify(badgeBounds.x >= dock.width, "offscreen badge intruded into visible surface at x=" + badgeBounds.x)
            verify(badgeBounds.x >= neighborIconBounds.x + neighborIconBounds.width,
                   "offscreen badge overlapped neighbor icon")
        }

        function test_separatedLayoutToggleKeepsSpacingAndSecondaryCenter_data() {
            return dockEdges()
        }

        function test_separatedLayoutToggleKeepsSpacingAndSecondaryCenter(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = 32
            DockSettings.iconSpacing = 7
            DockSettings.maxZoomFactor = 1
            DockSettings.previewEnabled = false
            addSeparatedTasks()
            let dock = makeDock(4)
            let its = items(dock)
            let ordinary = its.map(it => drawnBounds(it))
            let ordinarySpan = primaryNear(ordinary[3]) + primaryExtent(ordinary[3]) - primaryNear(ordinary[0])
            compare(ordinarySpan, 4 * 32 + 3 * 7)
            verify(!separatorOf(dock).visible)

            DockSettings.separateLaunchers = true
            tryVerify(() => {
                let before = drawnBounds(its[1])
                let after = drawnBounds(its[2])
                let first = drawnBounds(its[0])
                let last = drawnBounds(its[3])
                return Math.abs(primaryNear(after) - primaryNear(before) - primaryExtent(before) - 19) < 1e-6
                    && Math.abs((primaryNear(first) + primaryNear(last) + primaryExtent(last)) / 2
                        - (DockView.isVertical ? stage.height : stage.width) / 2) < 1e-6
            }, T.hangLimit, "separated row did not settle into its centered stroke slot")
            verify(separatorOf(dock).visible)
            verifySeparatorClearance(dock, its)
            let resting = its.map(it => drawnBounds(it, dock))
            verifyRestProxies(dock, its, resting)
            for (let i = 0; i < its.length; ++i)
                fuzzyCompare(secondaryCenter(drawnBounds(its[i])), secondaryCenter(ordinary[i]), 1e-6)

            // The nearest-drop midpoint and trailing hit edge both move with
            // the running zone. Raw Flow coordinates select the wrong task.
            dock._dragItem = its[2]
            let a = drawnBounds(its[2], dock)
            let b = drawnBounds(its[3], dock)
            let midpoint = (primaryNear(a) + primaryExtent(a) / 2
                + primaryNear(b) + primaryExtent(b) / 2) / 2
            compare(dock.computeDropIndex(midpoint - 1), 2)
            compare(dock.computeDropIndex(midpoint + 1), 3)
            dock._dragItem = null
            let panelBounds = drawnBounds(its[2], its[2].parent.parent)
            compare(dock.computeExternalDropIndex(primaryNear(panelBounds) + primaryExtent(panelBounds) - 1), 2)
            compare(dock.computeExternalDropIndex(primaryNear(panelBounds) - 1), -1)
            let drawn = drawnBounds(its[2])
            let point = DockView.isVertical
                ? Qt.point(drawn.x + drawn.width / 2, drawn.y + drawn.height - 1)
                : Qt.point(drawn.x + drawn.width - 1, drawn.y + drawn.height / 2)
            mouseMove(stage, point.x, point.y)
            tryCompare(dock, "hoveredIndex", 2)
            mouseMove(stage, -1, -1)

            DockSettings.separateLaunchers = false
            tryVerify(() => {
                let first = drawnBounds(its[0])
                let last = drawnBounds(its[3])
                return Math.abs(primaryNear(last) + primaryExtent(last) - primaryNear(first) - ordinarySpan) < 1e-6
                    && Math.abs(primaryNear(first) - primaryNear(ordinary[0])) < 1e-6
            }, T.hangLimit, "ordinary row did not return after disabling separation")
            verify(!separatorOf(dock).visible)
            for (let i = 0; i < its.length; ++i)
                fuzzyCompare(secondaryCenter(drawnBounds(its[i])), secondaryCenter(ordinary[i]), 1e-6)
        }

        function test_singleZoneAndEmptyModelHaveNoSeparatorSlot_data() {
            return [
                { tag: "no-pinned", edge: 1, count: 4, pinned: 0 },
                { tag: "only-pinned-vertical", edge: 2, count: 4, pinned: 4 },
                { tag: "empty-model", edge: 1, count: 0, pinned: 0 },
            ]
        }

        function test_singleZoneAndEmptyModelHaveNoSeparatorSlot(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = 32
            DockSettings.iconSpacing = 7
            DockSettings.maxZoomFactor = 1
            for (let i = 0; i < data.count; ++i)
                addTasks(["Task " + i], { IsLauncher: i < data.pinned })
            DockModel.pinnedTaskCount = data.pinned
            let dock = makeDock(data.count)
            let its = items(dock)
            let ordinary = its.map(it => drawnBounds(it))
            DockSettings.separateLaunchers = true
            awaitRest(dock)
            verify(!separatorOf(dock).visible)
            for (let i = 0; i < its.length; ++i) {
                let actual = drawnBounds(its[i])
                fuzzyCompare(primaryNear(actual), primaryNear(ordinary[i]), 1e-6)
                fuzzyCompare(secondaryCenter(actual), secondaryCenter(ordinary[i]), 1e-6)
            }
            let expected = Math.max(data.count === 0 ? 0 : data.count * 32 + (data.count - 1) * 7,
                                    0) + Kirigami.Units.largeSpacing * 2
            expected = Math.max(expected, Kirigami.Units.gridUnit * 6)
            tryVerify(() => Math.abs(primaryExtent(DockVisibility.panelRect) - expected) <= 1)
        }

        function test_restingPlaceIgnoresSlideAndZoom_data() {
            let rows = []
            for (const e of dockEdges()) {
                for (const border of [false, true]) {
                    for (const scale of [1, 1.25, 1.5])
                        rows.push({ tag: e.tag + (border ? " border " : " plain ") + scale, edge: e.edge, border: border, scale: scale })
                }
            }
            return rows
        }

        function test_restingPlaceIgnoresSlideAndZoom(data) {
            // Dodge looks for overlapping windows at the reported resting place.
            const resting = () => { let r = DockVisibility.restExtent; return [r.start, r.length, r.thickness].join() }
            // An odd dock on an even surface starts at half a pixel.
            root.width = 800
            root.height = 600
            DockView.edge = data.edge
            DockView.displayScale = data.scale
            DockSettings.borderEnabled = data.border
            DockSettings.iconSize = 47
            DockSettings.iconSpacing = 5
            DockSettings.zoomStyle = 0
            DockSettings.previewEnabled = false
            addTasks(["Task 0", "Task 1", "Task 2", "Task 3"])
            let dock = makeDock(4)
            const panel = panelBackground(dock).parent
            tryCompare(panel, "restLength", 4 * 47 + 3 * 5 + 2 * Kirigami.Units.largeSpacing)
            verify(panel.restLength % 2 === 1)
            awaitRest(dock)
            const rect = DockVisibility.panelRect
            const extent = primaryExtent(rect)
            const rest = DockVisibility.restExtent
            verify(rest !== null, "no resting place reported")
            // Exactly the painted background on the sides a window can touch.
            compare(rest.start, DockView.isVertical ? rect.y : rect.x)
            compare(rest.length, extent)
            const near = DockView.floatingPadding
            compare(near + rest.thickness, [rect.y + rect.height, dock.height - rect.y, rect.x + rect.width, dock.width - rect.x][data.edge])
            const place = resting()

            let drawn = drawnBounds(items(dock)[1])
            mouseMove(stage, drawn.x + drawn.width / 2, drawn.y + drawn.height / 2)
            tryVerify(() => primaryExtent(DockVisibility.panelRect) > extent + 5, T.hangLimit, "panel did not grow")
            compare(resting(), place)
            mouseMove(stage, -1, -1)

            DockVisibility.dockVisible = false
            wait(Kirigami.Units.longDuration / 2)
            compare(resting(), place)
        }

        function test_glassAndAcrylicHideWithoutFading_data() {
            return [
                { tag: "Match Plasma", style: 0, fades: true },
                { tag: "Acrylic", style: 3, fades: false },
                { tag: "Liquid Glass", style: 4, fades: false }
            ]
        }

        // Half faded they would show what is behind them twice.
        function test_glassAndAcrylicHideWithoutFading(data) {
            DockView.backgroundStyleType = data.style
            addTasks(["A"])
            const panel = T.named(makeDock(1), "dockBackground").parent
            tryVerify(() => panel.animationsReady)
            // Slow, so that a late frame is not the end of the slide or the fade.
            AnimationSpeed.set(shortDuration, 2000)
            let changes = []
            panel.opacityChanged.connect(() => changes.push({ opacity: panel.opacity, reveal: panel.revealFraction }))

            DockVisibility.dockVisible = false
            tryCompare(panel, "revealFraction", 0)
            tryCompare(panel, "opacity", 0)
            compare(changes.some(c => c.opacity > 0 && c.opacity < 1), data.fades)
            if (!data.fades) {
                compare(changes.length, 1)
                compare(changes[0].reveal, 0, "gone before the slide ended")
            }

            changes = []
            DockVisibility.dockVisible = true
            tryCompare(panel, "revealFraction", 1)
            tryCompare(panel, "opacity", 1)
            compare(changes.some(c => c.opacity > 0 && c.opacity < 1), data.fades)
            if (!data.fades) {
                compare(changes.length, 1)
                verify(changes[0].reveal < 0.5, "missing while it slid in")
            }
        }

        function test_separatedParabolicHoverPreservesGapAndRestProxy_data() {
            return dockEdges()
        }

        function test_separatedParabolicHoverPreservesGapAndRestProxy(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = 32
            DockSettings.iconSpacing = 7
            DockSettings.separateLaunchers = true
            DockSettings.previewEnabled = false
            addSeparatedTasks()
            let dock = makeDock(4)
            let its = items(dock)
            let resting = its.map(it => drawnBounds(it, dock))
            verifyRestProxies(dock, its, resting)
            // Qt's synthetic pointer uses integer coordinates, while the
            // centered odd-width row has half-pixel rest centres. A rounded
            // cursor must follow the Gaussian, not be treated as its peak.
            let restCenter = centerOf(its[2])
            let cursor = Qt.point(Math.round(restCenter.x), Math.round(restCenter.y))
            mouseMove(stage, cursor.x, cursor.y)
            tryCompare(dock, "hoveredIndex", 2)
            let panel = its[2].parent.parent
            let distance = panel.zoomCursor - its[2].itemCenterX
            verify(Math.abs(distance) <= 0.5, "actual cursor left the rounded rest-centre pixel")
            let sigma = DockSettings.iconSize * 1.2
            let expectedScale = 1 + (DockSettings.maxZoomFactor - 1)
                * Math.exp(-distance * distance / (sigma * sigma))
            tryVerify(() => Math.abs(its[2].currentScale - expectedScale) < 1e-9,
                      T.hangLimit, "rounded pointer did not reach its expected Gaussian scale")
            verifySeparatorClearance(dock, its)
            verifyRestProxies(dock, its, resting)
            let drawn = drawnBounds(its[2])
            let point = Qt.point(drawn.x + drawn.width / 2, drawn.y + drawn.height / 2)
            mouseClick(stage, point.x, point.y, Qt.LeftButton)
            let activations = DockActions.callsTo("activate")
            compare(activations[activations.length - 1].args[0], 2)
            mouseMove(stage, -1, -1)
            for (let it of its)
                tryCompare(it, "currentOffset", 0)
            verifyRestProxies(dock, its, resting)
        }


        // --- Pointer-driven zoom through main.qml's hit testing ---

        function test_hoverZoomsItemUnderPointer() {
            addTasks(["A", "B", "C", "D", "E"])
            let dock = makeDock(5)
            let its = items(dock)
            hoverItem(its[2])
            tryCompare(dock, "hoveredIndex", 2)
            compare(dock.hoveredName, "C")
            tryCompare(its[2], "currentScale", DockSettings.maxZoomFactor)
            fuzzyCompare(its[1].zoomScale, its[3].zoomScale, 1e-6)
            verify(its[1].zoomScale > its[0].zoomScale && its[0].zoomScale > 1.0)
            verify(its[2].z > its[1].z, "the hovered icon is in front")
        }

        function panelEdges() {
            let r = DockVisibility.panelRect
            return { left: r.x, right: r.x + r.width }
        }

        // Parabolic (default): the magnified row pushes neighbours aside and the
        // reported dock background grows by the row's growth, evenly on both
        // sides for a middle icon, then returns to its rest extent.
        function panelBackground(dock) {
            return T.findFirst(dock, o => o.fillColor !== undefined)
        }

        // The border must not move or resize a dock that has none.
        function test_panelWithoutBorderKeepsItsGeometry() {
            root.width = 801
            DockView.displayScale = 1.25
            addTasks(["A", "B"])
            let background = panelBackground(makeDock(2))
            compare(background.border.width, 0)
            compare(background.x, 0)
            compare(background.y, 0)
            compare(background.width, background.parent.width)
            compare(background.height, background.parent.height)
        }

        function test_borderSitsOnDevicePixels_data() {
            let rows = []
            for (const scale of [1, 1.25, 1.5, 1.75, 2]) {
                for (const edge of [0, 1, 2, 3])
                    rows.push({ tag: scale + " edge " + edge, scale: scale, edge: edge })
            }
            return rows
        }

        function test_borderSitsOnDevicePixels(data) {
            root.width = 801
            root.height = 443
            DockView.edge = data.edge
            DockView.displayScale = data.scale
            DockSettings.borderEnabled = true
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let background = panelBackground(dock)
            function verifyAligned(when) {
                let p = background.mapToItem(dock, 0, 0)
                // The scene is stretched over a buffer of whole pixels.
                let sx = Math.round(dock.width * data.scale) / dock.width
                let sy = Math.round(dock.height * data.scale) / dock.height
                for (const device of [p.x * sx, (p.x + background.width) * sx, p.y * sy, (p.y + background.height) * sy,
                                      background.border.width * data.scale])
                    verify(Math.abs(device - Math.round(device)) < 1e-6, when + ": " + device + " device px")
                verify(background.border.width * data.scale >= 1)
            }
            verifyAligned("at rest")
            let c = centerOf(items(dock)[1])
            mouseMove(stage, c.x, c.y)
            tryVerify(() => items(dock)[1].zoomScale > 1.5)
            verifyAligned("zoomed")
        }

        // The compositor blurs exactly the fill as drawn: aligned edges minus
        // the rendered stroke, also after a live width change.
        function test_reportedFillExcludesTheRenderedBorder() {
            root.width = 801
            DockView.displayScale = 2
            DockSettings.borderEnabled = true
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let background = panelBackground(dock)
            for (const width of [1, 6]) {
                DockSettings.borderWidth = width
                let p = background.mapToItem(dock, 0, 0)
                tryVerify(() => DockView.fillRect.x === p.x + width, T.hangLimit)
                compare(DockView.fillRect.y, p.y + width)
                compare(DockView.fillRect.width, background.width - 2 * width)
                compare(DockView.fillRect.height, background.height - 2 * width)
                compare(DockView.fillRadius, background.radius - width)
            }
        }

        function test_parabolicHoverGrowsBackgroundAndPushesNeighbours() {
            addTasks(["A", "B", "C", "D", "E"])
            let dock = makeDock(5)
            let its = items(dock)
            let rest = panelEdges()
            hoverItem(its[2])
            tryCompare(its[2], "currentScale", DockSettings.maxZoomFactor)
            let growth = 0
            for (let it of its) growth += DockSettings.iconSize * (it.zoomScale - 1)
            let zoomed = panelEdges()
            // Integer rect, rounded outward: at most 1 px per side.
            verify(Math.abs((rest.left - zoomed.left) - growth / 2) <= 1, "left edge grew by " + (rest.left - zoomed.left) + ", expected " + growth / 2)
            verify(Math.abs((zoomed.right - rest.right) - growth / 2) <= 1, "right edge grew by " + (zoomed.right - rest.right) + ", expected " + growth / 2)
            for (let i = 0; i + 1 < its.length; i++) {
                let a = its[i], b = its[i + 1]
                let aRight = a.itemCenterX + a.currentOffset + a.width * a.currentScale / 2
                let bLeft = b.itemCenterX + b.currentOffset - b.width * b.currentScale / 2
                verify(Math.abs((bLeft - aRight) - DockSettings.iconSpacing) < 1e-6, "gap " + i + " is " + (bLeft - aRight))
            }
            verify(its[0].currentOffset < 0 && its[4].currentOffset > 0, "outer icons not pushed aside")

            mouseMove(stage, stage.width / 2, 2)
            for (let it of its) tryCompare(it, "currentOffset", 0)
            tryVerify(() => panelEdges().left === rest.left && panelEdges().right === rest.right, T.hangLimit, "background did not return to rest")
        }

        // In place: icons magnify over their neighbours; nothing moves and the
        // background keeps its rest extent.
        function test_inPlaceHoverKeepsBackgroundAndPositions() {
            DockSettings.zoomStyle = 1
            addTasks(["A", "B", "C", "D", "E"])
            let dock = makeDock(5)
            let its = items(dock)
            let rest = panelEdges()
            hoverItem(its[2])
            tryCompare(its[2], "currentScale", DockSettings.maxZoomFactor)
            for (let it of its) compare(it.currentOffset, 0)
            compare(panelEdges().left, rest.left)
            compare(panelEdges().right, rest.right)
            // Leaving eases zoomAmount out: every icon settles back at rest.
            mouseMove(stage, stage.width / 2, 2)
            for (let it of its) tryCompare(it, "currentScale", 1.0)
            for (let it of its) compare(it.currentOffset, 0)
        }

        function test_zoomSettlesWhenPointerLeavesPanel() {
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            hoverItem(its[1])
            tryCompare(its[1], "currentScale", DockSettings.maxZoomFactor)
            // Far above the panel's zoom zone.
            mouseMove(stage, stage.width / 2, 2)
            tryCompare(dock, "hoveredIndex", -1)
            for (let it of its) tryCompare(it, "currentScale", 1.0)
        }

        function test_zoomDisabledByUnitFactor() {
            DockSettings.maxZoomFactor = 1.0
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            hoverItem(its[1])
            tryCompare(dock, "hoveredIndex", 1)
            for (let it of its) compare(it.currentScale, 1.0)
        }

        // Easing curves of ZoomAnimationProfile's easing indices (Qt's formulas),
        // mirroring tst_dockitem_zoom.qml.
        function ease(index, t) {
            switch (index) {
            case 0: return t
            case 1: return t * t * t
            case 2: return 1.0 - Math.pow(1.0 - t, 3)
            case 4: return -(Math.cos(Math.PI * t) - 1.0) / 2.0
            default: return t < 0.5 ? 4.0 * t * t * t : 1.0 - Math.pow(-2.0 * t + 2.0, 3) / 2.0
            }
        }

        // Every intermediate zoomAmount sample must sit on the configured
        // curve and — where the two curves separate — closer to it than to the
        // other direction's easing.
        function verifyAmountTimeline(probe, from, to, easingIndex, otherEasingIndex) {
            verify(probe.samples.length >= 2,
                   "configured duration must produce intermediate zoomAmount frames")
            let discriminating = 0
            for (const sample of probe.samples) {
                let expected = from + (to - from) * ease(easingIndex, sample.progress)
                fuzzyCompare(sample.amount, expected, 1e-2,
                    "zoomAmount " + sample.amount + " off the configured curve (" + expected
                    + ") at timeline progress " + sample.progress)
                let wrong = from + (to - from) * ease(otherEasingIndex, sample.progress)
                if (Math.abs(wrong - expected) > 0.08) {
                    discriminating++
                    verify(Math.abs(sample.amount - wrong) > Math.abs(sample.amount - expected),
                           "zoomAmount " + sample.amount + " fits the wrong easing better at progress "
                           + sample.progress)
                }
            }
            verify(discriminating >= 1, "no sample landed where the two easing curves separate")
        }

        // The Custom preset must drive the PRODUCTION dockPanel Behavior
        // (src/qml/main.qml), not only the DockItemRow fixture: hover eases
        // zoomAmount in on the configured zoom-in duration/easing and back out
        // on the zoom-out ones.
        function test_customZoomTimingDrivesProductionDock() {
            // Keep the pointer exit a clean zoom-out: no preview popup.
            DockSettings.previewEnabled = false
            DockSettings.zoomAnimationPreset = 4
            DockSettings.zoomInDuration = 600
            DockSettings.zoomInEasing = 1   // Ease in (InCubic)
            DockSettings.zoomOutDuration = 400
            DockSettings.zoomOutEasing = 2  // Ease out (OutCubic)
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            // Delegates are dockRow (Flow) children; the Flow sits in
            // dockPanel — the same path
            // test_separatedParabolicHoverPreservesGapAndRestProxy uses for
            // zoomCursor.
            let panel = its[1].parent.parent
            verify(panel.zoomAmount !== undefined, "dockPanel not reachable through the delegate tree")
            compare(panel.zoomAmount, 0.0)

            // Effective durations honour Plasma's animation-speed scaling.
            let inMs = Math.round(DockSettings.zoomInDuration * Kirigami.Units.shortDuration / 100.0)
            let outMs = Math.round(DockSettings.zoomOutDuration * Kirigami.Units.shortDuration / 100.0)
            if (inMs === 0 && outMs === 0)
                skip("Plasma Instant animation speed: no zoom timeline to sample")

            // Zoom in: a linear probe started in the same turn reports the
            // timeline fraction; zoomAmount must trace InCubic, not OutCubic.
            let inProbe = createTemporaryObject(zoomProbeComponent, tc, { targetPanel: panel })
            let inStart = Date.now()
            hoverItem(its[1])
            inProbe.start(inMs)
            tryCompare(dock, "hoveredIndex", 1)
            tryCompare(inProbe, "finished", true, T.hangLimit)
            tryCompare(panel, "zoomAmount", 1.0)
            let inElapsed = Date.now() - inStart
            if (inMs > 0) {
                verifyAmountTimeline(inProbe, 0.0, 1.0, 1, 2)
                verify(inElapsed >= inMs * 0.8 && inElapsed <= inMs + 3000,
                       "zoom-in took " + inElapsed + " ms, expected ≈ " + inMs + " ms")
            } else {
                compare(panel.zoomAmount, 1.0, "0 ms zoom-in must snap synchronously")
            }

            // Zoom out: zoomAmount must trace the OutCubic decay, not InCubic.
            let outProbe = createTemporaryObject(zoomProbeComponent, tc, { targetPanel: panel })
            let outStart = Date.now()
            mouseMove(stage, stage.width / 2, 2)  // far above the panel's zoom zone
            outProbe.start(outMs)
            tryCompare(outProbe, "finished", true, T.hangLimit)
            tryCompare(panel, "zoomAmount", 0.0)
            let outElapsed = Date.now() - outStart
            if (outMs > 0) {
                verifyAmountTimeline(outProbe, 1.0, 0.0, 2, 1)
                verify(outElapsed >= outMs * 0.8 && outElapsed <= outMs + 3000,
                       "zoom-out took " + outElapsed + " ms, expected ≈ " + outMs + " ms")
            } else {
                compare(panel.zoomAmount, 0.0, "0 ms zoom-out must snap synchronously")
            }
            for (let it of its) tryCompare(it, "currentScale", 1.0)
        }

        function test_hoverReportsToVisibilityController() {
            addTasks(["A"])
            let dock = makeDock(1)
            hoverItem(items(dock)[0])
            tryCompare(DockVisibility, "hovered", true)
        }

        // --- Tooltip / preview trigger ---

        function test_launcherHoverShowsTooltipNotPreview() {
            DockModel.tasksModel.addTask({ display: "Krema Launcher Fixture", IsWindow: false, IsLauncher: true })
            let dock = makeDock(1)
            hoverItem(items(dock)[0])
            tryVerify(() => T.findFirst(dock, o => o.text === "Krema Launcher Fixture" && o.visible) !== null,
                      T.hangLimit, "tooltip with the app name never appeared")
            verify(!PreviewController.visible)
        }

        function test_windowHoverOpensPreview() {
            addTasks(["A", "B"])
            let dock = makeDock(2)
            hoverItem(items(dock)[1])
            tryCompare(PreviewController, "visible", true)
            compare(PreviewController.parentIndex, 1)
        }

        // The preview would cover what the keyboard user reaches next, and only
        // a hover closes it.
        function test_windowOpenedDuringKeyboardNavigationOpensNoPreview() {
            addTasks(["A"])
            const dock = makeDock(1)
            dock.startKeyboardNavigation()
            compare(dock.hoveredIndex, 0)
            addTasks(["B"])
            tryVerify(() => items(dock).length === 2)
            verify(!PreviewController.visible)
        }

        function test_windowOpenedUnderThePointerOpensPreview() {
            addTasks(["A"])
            const dock = makeDock(1)
            // Before the hover delay, so that only the new window opens it.
            DockSettings.previewHoverDelay = 60000
            hoverItem(items(dock)[0])
            verify(!PreviewController.visible)
            addTasks(["B"])
            tryCompare(PreviewController, "visible", true)
            compare(PreviewController.parentIndex, 0)
        }

        function test_tooltipShowsMarkupAsText() {
            const title = "<img src='x'><b>Bold</b>"
            DockSettings.previewEnabled = false
            addTasks([title])
            let dock = makeDock(1)
            hoverItem(items(dock)[0])
            tryVerify(() => T.findFirst(dock, o => o.text === title && o.visible) !== null)
            compare(T.findFirst(dock, o => o.text === title && o.visible).textFormat, Text.PlainText)
        }

        function test_tooltipIsOneLineWithinTheScreen_data() {
            return [{ tag: "line-breaks", title: "One\nTwo\u2028Three\r\nFour" }, { tag: "long", title: "Long ".repeat(500) }]
        }

        function test_tooltipIsOneLineWithinTheScreen(data) {
            DockSettings.previewEnabled = false
            addTasks([data.title])
            const dock = makeDock(1)
            hoverItem(items(dock)[0])
            tryVerify(() => T.findFirst(dock, o => o.text === data.title && o.visible) !== null)
            const label = T.findFirst(dock, o => o.text === data.title && o.visible)
            compare(label.lineCount, 1)
            verify(label.width <= dock.width, label.width + " in " + dock.width)
        }

        function test_previewDisabledFallsBackToTooltip() {
            DockSettings.previewEnabled = false
            addTasks(["Konsole"])
            let dock = makeDock(1)
            hoverItem(items(dock)[0])
            tryVerify(() => T.findFirst(dock, o => o.text === "Konsole" && o.visible) !== null)
            verify(!PreviewController.visible)
        }

        function test_groupPreviewClickShowsPopupAndSuppressesTooltip() {
            // Grouped explicit preview must work independently of hover preview.
            DockSettings.previewEnabled = false
            DockSettings.groupedWindowClickAction = 1
            addGroupTask()
            let dock = makeDock(1)
            let item = items(dock)[0]
            let c = hoverItem(item)
            let tooltip = dockTooltip(dock)
            tryVerify(() => tooltip && tooltip.visible, T.hangLimit,
                      "group tooltip never appeared before the click")
            verify(!PreviewController.visible)

            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            compare(PreviewController.parentIndex, 0)
            verify(!tooltip.visible, "explicit preview must hide the text tooltip")

            // Repeated clicks keep the same popup open rather than toggling it.
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            compare(PreviewController.parentIndex, 0)
            verify(!tooltip.visible)
        }

        function test_groupPreviewClickStopsDelayedTooltip() {
            DockSettings.previewEnabled = false
            DockSettings.previewHoverDelay = 500
            DockSettings.groupedWindowClickAction = 1
            addGroupTask()
            let dock = makeDock(1)
            let item = items(dock)[0]
            let c = hoverItem(item)
            let tooltip = dockTooltip(dock)

            // Click before the hover timer fires.
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            let deadline = Date.now() + DockSettings.previewHoverDelay + 100
            tryVerify(() => tooltip.visible || Date.now() >= deadline, T.hangLimit)
            verify(!tooltip.visible, "the delayed text tooltip reopened after explicit preview")
        }

        function test_groupPreviewClickReenterDuringHideKeepsTooltipHidden() {
            DockSettings.previewEnabled = false
            DockSettings.groupedWindowClickAction = 1
            addGroupTask()
            let dock = makeDock(1)
            let item = items(dock)[0]
            let c = hoverItem(item)
            let tooltip = dockTooltip(dock)
            tryVerify(() => tooltip && tooltip.visible, T.hangLimit)

            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            verify(!tooltip.visible)

            // The mock keeps the preview surface alive during its delayed hide.
            mouseMove(stage, -1, -1)
            mouseMove(stage, c.x, c.y)
            let deadline = Date.now() + DockSettings.previewHoverDelay + 100
            tryVerify(() => tooltip.visible || Date.now() >= deadline, T.hangLimit)
            verify(!tooltip.visible, "re-entering while preview hide is pending must not overlap text")
        }

        function test_previewTransferIsNotItemHover_data() { return dockEdges() }

        function test_previewTransferIsNotItemHover(data) {
            DockView.edge = data.edge
            DockSettings.maxZoomFactor = 1.6
            let depth = DockView.surfaceHeight(DockSettings.iconSize, 8, 1.6, 36, 8)
            PreviewController.popupDistance = depth
            root.width = DockView.isVertical ? depth : 800
            root.height = DockView.isVertical ? 800 : depth
            addTasks(["Window"])
            let dock = makeDock(1)
            let item = items(dock)[0]
            let c = hoverItem(item)
            tryCompare(PreviewController, "visible", true)
            tryVerify(() => item.currentScale > 1.5)
            PreviewController.contentX = c.x - 100
            PreviewController.contentY = c.y - 100
            PreviewController.contentWidth = 200
            PreviewController.contentHeight = 200
            let transfer = { x: c.x, y: c.y }
            if (data.edge === 0) transfer.y = root.height - 1
            if (data.edge === 1) transfer.y = 1
            if (data.edge === 2) transfer.x = root.width - 1
            if (data.edge === 3) transfer.x = 1
            mouseMove(stage, transfer.x, transfer.y)
            tryCompare(dock, "hoveredIndex", -1)
            verify(item.currentScale > 1.5, "transfer must keep the zoom anchor")

            let activations = DockActions.callsTo("activate").length
            let minimizes = DockActions.callsTo("activateOrMinimize").length
            mouseClick(stage, transfer.x, transfer.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, activations)
            compare(DockActions.callsTo("activateOrMinimize").length, minimizes)

            // Leave sideways within the dock surface, where hover is already -1.
            if (DockView.isVertical) transfer.y = root.height - 1
            else transfer.x = root.width - 1
            mouseMove(stage, transfer.x, transfer.y)
            tryCompare(item, "currentScale", 1.0)

            // A model/keyboard close while resting in the reserve also
            // releases mouse zoom without needing another motion event.
            mouseMove(stage, c.x, c.y)
            tryVerify(() => item.currentScale > 1.5)
            if (DockView.isVertical) transfer.y = c.y
            else transfer.x = c.x
            mouseMove(stage, transfer.x, transfer.y)
            compare(dock.hoveredIndex, -1)
            PreviewController.hidePreview()
            tryCompare(item, "currentScale", 1.0)
        }

        function test_previewCloseWhilePointerOverItemRestartsTextTooltip() {
            DockSettings.previewEnabled = false
            DockSettings.groupedWindowClickAction = 1
            addGroupTask()
            let dock = makeDock(1)
            let item = items(dock)[0]
            let c = hoverItem(item)
            let tooltip = dockTooltip(dock)
            tryVerify(() => tooltip && tooltip.visible, T.hangLimit)

            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            verify(!tooltip.visible)

            // Closing the preview while the pointer remains over the item must
            // resume the ordinary launcher/text tooltip path.
            PreviewController.hidePreview()
            tryCompare(tooltip, "visible", true, T.hangLimit)
        }

        // --- Speaker badge and media keys ---

        function test_speakerBadgeClickMutesInsteadOfActivating_data() {
            return dockEdges()
        }

        function test_speakerBadgeClickMutesInsteadOfActivating(data) {
            DockView.edge = data.edge
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let item = items(dock)[1]
            let badge = T.findFirst(item, o => o.objectName === "audioBadge")
            verify(!badge.visible)
            DockModel.media.setIndicator(1, 1)
            tryCompare(badge, "opacity", 1)

            // Zoomed: the badge moves with the icon.
            let p = hoverSpeakerBadge(item, badge)()
            compare(dock.hoveredIndex, 1)
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            compare(DockModel.media.muteToggles, ["w-B"])
            compare(DockActions.callsTo("activate").length, 0)

            // The rest of the icon still activates.
            let c = item.mapToItem(stage, item.width / 2, item.height / 2)
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, 1)
            compare(DockModel.media.muteToggles, ["w-B"])
        }

        // The selected task's neighbour quits or moves: keys and zoom stay with it.
        function test_keyboardSelectionFollowsItsTask() {
            addTasks(["A", "B", "C"])
            const dock = makeDock(3)
            for (let i = 0; i < 3; ++i) DockModel.media.setIndicator(i, 1)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            compare(dock.hoveredIndex, 1)
            keyClick(Qt.Key_Up)
            verify(PreviewController.previewKeyboardActive)
            PreviewController.followedIndex = 0
            DockModel.tasksModel.removeTask(0)
            compare(dock.hoveredIndex, 0)
            keyClick(Qt.Key_Escape)
            keyClick(Qt.Key_M)
            compare(DockModel.media.muteToggles, ["w-B"])
            const item = items(dock)[0]
            tryCompare(dock, "hoveredName", "B")
            tryCompare(item, "currentScale", DockSettings.maxZoomFactor)
        }

        // On a busy system the dock hears only after the shortcut that the
        // pointer had left it.
        function test_keyboardSelectionOutlivesALatePointerLeave() {
            addTasks(["A", "B"])
            const dock = makeDock(2)
            hoverItem(items(dock)[1])
            compare(dock.hoveredIndex, 1)
            dock.startKeyboardNavigation()
            mouseMove(stage, -1, -1)
            verify(!dock._pointerOnDock, "fixture: the leave arrived")
            compare(dock.hoveredIndex, 1)
            keyClick(Qt.Key_Left)
            compare(dock.hoveredIndex, 0)
            tryCompare(items(dock)[0], "currentScale", DockSettings.maxZoomFactor)
        }

        // The same with the preview of that item open. Nothing else closes it.
        function test_latePointerLeaveClosesThePreview() {
            addTasks(["A", "B"])
            const dock = makeDock(2)
            hoverItem(items(dock)[1])
            tryCompare(PreviewController, "visible", true)
            dock.startKeyboardNavigation()
            PreviewController.calls = []
            mouseMove(stage, -1, -1)
            verify(!dock._pointerOnDock, "fixture: the leave arrived")
            compare(PreviewController.callsTo("hidePreviewDelayed").length, 1)
            PreviewController.hidePreview()
            verify(!DockVisibility.hovered)
            compare(dock.hoveredIndex, 1)
            tryCompare(items(dock)[1], "currentScale", DockSettings.maxZoomFactor)
            verify(dock._zoomActive)
        }

        function test_keyboardSelectionEndsWithItsTask() {
            addTasks(["A", "B", "C"])
            const dock = makeDock(3)
            for (let i = 0; i < 3; ++i) DockModel.media.setIndicator(i, 1)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            DockModel.tasksModel.removeTask(1)
            compare(dock.hoveredIndex, -1)
            keyClick(Qt.Key_M)
            keyClick(Qt.Key_Return)
            compare(DockModel.media.muteToggles, [])
            compare(DockActions.callsTo("activate").length, 0)
        }

        // Closing the last window of a pinned application: its row goes, then
        // the launcher appears.
        function test_keyboardSelectionReturnsToTheLauncher() {
            const url = "applications:b.desktop"
            addTasks(["A"])
            addTasks(["B"], { LauncherUrl: url })
            addTasks(["C"])
            const dock = makeDock(3)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            DockModel.tasksModel.removeTask(1)
            compare(dock.hoveredIndex, -1)
            // Another window of the application is not the selected one.
            DockModel.tasksModel.addTask({ display: "B 2", IsWindow: true, WinIdList: ["w-B2"], LauncherUrl: url })
            compare(dock.hoveredIndex, -1)
            DockModel.tasksModel.addTask({ display: "B", IsWindow: false, LauncherUrl: url })
            compare(dock.hoveredIndex, 3)
            tryCompare(dock, "hoveredName", "B")
        }

        function test_volumeKeysLeaveAReadOnlyVolume() {
            addTasks(["A"])
            const dock = makeDock(1)
            Object.assign(PreviewController.media, { hasPlayer: true, hasAudio: true, volumeWritable: false })
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Up)
            keyClick(Qt.Key_Minus)
            compare(PreviewController.callsTo("media.adjustVolume").length, 0)
        }

        // The item under a held button can become another one before the release.
        function test_speakerBadgeClickBelongsToThePressedItem_data() {
            return [
                { tag: "same-item", press: "badge", replaced: false, toggles: ["w-B"] },
                { tag: "item-replaced", press: "badge", replaced: true, toggles: [] },
                { tag: "pressed-off-the-badge", press: "icon", replaced: false, toggles: [] },
            ]
        }

        function test_speakerBadgeClickBelongsToThePressedItem(data) {
            addTasks(["A", "B"])
            const dock = makeDock(2)
            const item = items(dock)[1]
            const badge = T.findFirst(item, o => o.objectName === "audioBadge")
            DockModel.media.setIndicator(1, 1)
            tryCompare(badge, "opacity", 1)
            const onBadge = hoverSpeakerBadge(item, badge)
            const from = data.press === "badge" ? onBadge() : item.mapToItem(stage, item.width / 2, item.height / 2)
            mousePress(stage, from.x, from.y, Qt.LeftButton)
            if (data.replaced)
                DockModel.tasksModel.setTaskData(1, "WinIdList", ["w-other"])
            mouseRelease(stage, onBadge().x, onBadge().y, Qt.LeftButton)
            compare(DockModel.media.muteToggles, data.toggles)
            compare(DockActions.callsTo("activate").length, 0)
        }

        function insideRegion(rect) {
            const rects = [DockVisibility.panelRect].concat(DockVisibility.extraInputRects)
            const inset = 0.5
            const corners = [[inset, inset], [rect.width - inset, inset], [inset, rect.height - inset], [rect.width - inset, rect.height - inset]]
            return corners.every(([x, y]) => rects.some(r => rect.x + x >= r.x && rect.x + x <= r.x + r.width
                                                          && rect.y + y >= r.y && rect.y + y <= r.y + r.height))
        }

        // Next to a badge that hangs over the icon, the speaker still gets
        // every click on it: the window below must not.
        function test_speakerBadgeIsInsideTheInputRegion_data() { return dockEdges() }
        function test_speakerBadgeIsInsideTheInputRegion(data) {
            DockView.edge = data.edge
            root.height = 800
            Object.assign(DockSettings, { iconSize: 96, iconSpacing: 6, maxZoomFactor: 2.0, previewEnabled: false })
            const slot = [Decoration.Bottom, Decoration.Top, Decoration.Right, Decoration.Left][data.edge]
            Decorations.badge.slot = slot
            Decorations.audio.slot = slot
            addTasks(["A", "B"])
            const dock = makeDock(2)
            const item = items(dock)[0]
            NotificationTracker.setUnread("a", 8)
            DockModel.media.setIndicator(0, 1)
            const badge = T.findFirst(item, o => o.objectName === "audioBadge")
            tryCompare(badge, "opacity", 1)
            const bounds = () => badge.mapToItem(dock, 0, 0, badge.width, badge.height)
            tryVerify(() => insideRegion(bounds()), T.hangLimit, "at rest " + bounds())
            hoverItem(item)
            tryCompare(item, "currentScale", 2.0)
            tryVerify(() => insideRegion(bounds()), T.hangLimit, "zoomed " + bounds())
            const r = badge.mapToItem(stage, 0, 0, badge.width, badge.height)
            const [x, y] = [[r.x + r.width / 2, r.y + r.height - 2], [r.x + r.width / 2, r.y + 2],
                            [r.x + r.width - 2, r.y + r.height / 2], [r.x + 2, r.y + r.height / 2]][data.edge]
            mouseClick(stage, x, y)
            compare(DockModel.media.muteToggles, ["w-A"])
        }

        // The indicator area stops growing at double size, the icon does not:
        // nothing around it may be cut off at the edge of the surface.
        function test_strongZoomKeepsDecorationsOnTheSurface_data() { return dockEdges() }
        function test_strongZoomKeepsDecorationsOnTheSurface(data) {
            DockView.edge = data.edge
            root.width = 1000
            root.height = 800
            Object.assign(DockSettings, { iconSize: 64, maxZoomFactor: 8.0, floating: false, previewEnabled: false })
            Decorations.progress.style = Decoration.Number
            Decorations.windows.spec = "background=pill;size=1.6"
            const url = "applications:a.desktop"
            addTasks(["A", "B", "C"], { LauncherUrl: url, LauncherUrlWithoutIcon: url, IsActive: true, ChildCount: 3 })
            const dock = makeDock(3)
            const item = items(dock)[1]
            LauncherEntryTracker.setEntry(url, { progress: 60, progressVisible: true })
            NotificationTracker.setSniMetadata("b", { overlayIconName: "mail-unread" })
            NotificationTracker.setUnread("b", 8)
            const layer = T.findFirst(item, o => o.decorationRect !== undefined)
            const kinds = [Decoration.Windows, Decoration.Badge, Decoration.Status, Decoration.Progress]
            for (const kind of kinds) tryVerify(() => layer.decorationRect(kind) !== null, T.hangLimit, "kind " + kind)
            for (const zoomed of [false, true]) {
                if (zoomed) {
                    hoverItem(item)
                    tryVerify(() => item.currentScale > 7.9, T.hangLimit, "not magnified")
                }
                for (const kind of kinds) {
                    const inner = layer.decorationRect(kind)
                    const r = layer.mapToItem(dock, inner.x, inner.y, inner.width, inner.height)
                    verify(r.x >= -0.5 && r.y >= -0.5 && r.x + r.width <= dock.width + 0.5 && r.y + r.height <= dock.height + 0.5,
                           "kind " + kind + (zoomed ? " zoomed " : " at rest ") + r + " of " + dock.width + "x" + dock.height)
                }
            }
        }

        // Without a shadow the surface ends where the icon's bounce does.
        function test_bounceKeepsDecorationsOnTheSurface_data() {
            return dockEdges().concat(dockEdges().map(row => ({ tag: row.tag + "-launch", edge: row.edge, launch: true })))
        }
        function test_bounceKeepsDecorationsOnTheSurface(data) {
            DockView.edge = data.edge
            DockView.floatingPadding = 0
            const zoom = 8
            const depth = DockView.surfaceHeight(96, 8, zoom, 36, 0)
            root.width = data.edge > 1 ? depth : 1200
            root.height = data.edge > 1 ? 1200 : depth
            Object.assign(DockSettings, { iconSize: 96, maxZoomFactor: zoom, floating: false, previewEnabled: false,
                attentionAnimation: data.launch ? 0 : 1, attentionAnimationDuration: 0 })
            // The corners away from the screen edge.
            const slots = [[Decoration.BottomLeft, Decoration.BottomRight], [Decoration.TopLeft, Decoration.TopRight],
                           [Decoration.TopRight, Decoration.BottomRight], [Decoration.TopLeft, Decoration.BottomLeft]][data.edge]
            Decorations.status.slot = slots[0]
            Decorations.badge.slot = slots[1]
            addTasks(["A"])
            const dock = makeDock(1)
            const item = items(dock)[0]
            NotificationTracker.setSniMetadata("a", { overlayIconName: "mail-unread" })
            NotificationTracker.setUnread("a", 8)
            const layer = T.findFirst(item, o => o.decorationRect !== undefined)
            const kinds = [Decoration.Badge, Decoration.Status]
            for (const kind of kinds) tryVerify(() => layer.decorationRect(kind) !== null, T.hangLimit, "kind " + kind)
            hoverItem(item)
            tryVerify(() => item.currentScale > zoom - 0.01, T.hangLimit, "not magnified")
            if (data.launch) item.manualLaunching = true
            else item._animationActive = true
            const lift = holdBounce(item)
            const reach = item.animationReach
            verify(reach > (data.launch ? 7 : 13), "bounces only by " + reach)
            for (const height of [0, reach / 2, reach]) {
                lift(height)
                compare(Math.abs(layer.liftX + layer.liftY), height)
                for (const kind of kinds) {
                    const inner = layer.decorationRect(kind)
                    const r = layer.mapToItem(dock, inner.x, inner.y, inner.width, inner.height)
                    verify(r.x >= -0.5 && r.y >= -0.5 && r.x + r.width <= dock.width + 0.5 && r.y + r.height <= dock.height + 0.5,
                           "kind " + kind + " at lift " + height + ": " + r + " of " + dock.width + "x" + dock.height)
                }
            }
            item.manualLaunching = false
            item._animationActive = false
        }

        function test_heldSpeakerBadgeDragsNothing() {
            addTasks(["A", "B", "C"])
            const dock = makeDock(3)
            const item = items(dock)[1]
            const badge = T.findFirst(item, o => o.objectName === "audioBadge")
            DockModel.media.setIndicator(1, 1)
            tryCompare(badge, "opacity", 1)
            const p = hoverSpeakerBadge(item, badge)()
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            wait(400)
            for (let i = 1; i <= 8; ++i) {
                mouseMove(stage, p.x + i * 10, p.y)
                wait(20)
            }
            verify(items(dock).every(it => !it.isDragSource))
            mouseRelease(stage, p.x + 80, p.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").length, 0)
        }

        // --- Dividers ---

        // Pinned A, B | running C, D | Trash
        function makeSectionedDock(count = 5) {
            DockSettings.previewEnabled = false
            DockSettings.separateLaunchers = true
            DockSettings.separateRest = true
            addSeparatedTasks()
            DockModel.showTrash(4)
            return makeDock(count)
        }
        function restSeparatorOf(dock) {
            return T.findFirst(dock, o => o.objectName === "restSeparator")
        }

        function test_twoDividers_data() {
            return dockEdges()
        }

        function test_twoDividers(data) {
            root.width = 800
            root.height = 600
            DockView.edge = data.edge
            const dock = makeSectionedDock()
            const its = items(dock)
            compare([dock.taskZoneBoundary, dock.restBoundary], [2, 4])
            tryCompare(its[4], "restOffset", 2 * dock.taskZoneGap)
            compare(its[2].restOffset, dock.taskZoneGap)
            compare(dock.restGap, dock.taskZoneGap)
            // Both lines stand in the middle of equal gaps.
            const lines = [[separatorOf(dock), 1], [restSeparatorOf(dock), 3]]
            for (const [line, before] of lines) {
                verify(line.visible)
                const gap = its[before + 1].itemCenterX - its[before].itemCenterX - DockSettings.iconSize
                fuzzyCompare(gap, DockSettings.iconSpacing + dock.taskZoneGap, 1e-6)
                fuzzyCompare(line.primaryCenter, (its[before].itemCenterX + its[before + 1].itemCenterX) / 2, 1e-6)
            }

            // Magnified neighbours push the lines along the dock, never across it.
            const across = lines.map(([line]) => line.secondaryCenter)
            hoverItem(its[4])
            tryVerify(() => its[4].currentScale > 1.4)
            compare(lines.map(([line]) => line.secondaryCenter), across)
            const rest = lines[1][0]
            for (const [line] of lines) {
                fuzzyCompare(line.primaryCenter - line._start, line._end - line.primaryCenter, 1e-6)
                fuzzyCompare(line._end - line._start, Dividers.space(DockSettings.iconSize, DockSettings.dividerMargin), 1e-6)
            }
        }

        // Liquid Glass reports no background color, which reads as black.
        function test_dividersOnGlass() {
            const dock = makeSectionedDock()
            DockView.backgroundStyleType = 4
            DockView.backgroundColor = "transparent"
            for (const light of [true, false]) {
                DockView.glassLight = light
                for (const line of [separatorOf(dock), restSeparatorOf(dock)]) {
                    verify(Qt.colorEqual(line.color, Dividers.ink(!light)), `light ${light}: ${line.color}`)
                }
            }
        }

        // Each divider can have a margin of its own.
        function test_marginsOfTheirOwn() {
            DockSettings.iconSize = 64
            const dock = makeSectionedDock()
            compare([dock.taskZoneGap, dock.restGap], [35 - 4, 35 - 4])
            Object.assign(DockSettings, { dividerMargin: 0, launchersDividerMargin: 50, restDividerMargin: 100 })
            compare([dock.taskZoneGap, dock.restGap], [1 - 4, 1 - 4])
            DockSettings.dividerMarginsSeparate = true
            compare([dock.taskZoneGap, dock.restGap], [65 - 4, 129 - 4])
            compare(DockView.row.dividers, [50, 100])
        }

        // The end divider does not need the other one, and an app menu button
        // at the end counts as being there.
        function test_endDividerAlone() {
            DockSettings.previewEnabled = false
            DockSettings.separateRest = true
            addSeparatedTasks()
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = 0
            const dock = makeDock(4)
            compare([dock.taskZoneBoundary, dock.restBoundary], [-1, -1])
            DockSettings.appMenuPosition = 1
            tryCompare(dock, "restBoundary", 4)
            const line = restSeparatorOf(dock)
            tryVerify(() => line.visible && line.itemBehind === menuButton(dock))
            tryVerify(() => Math.abs(line._end - line._start - Dividers.space(DockSettings.iconSize, DockSettings.dividerMargin)) < 1e-6)
        }

        // A row that moves in the model takes the divider's neighbors along.
        function test_separatorsFollowAMovedRow() {
            DockSettings.previewEnabled = false
            DockSettings.separateLaunchers = true
            DockSettings.separateRest = true
            addSeparatedTasks()
            DockModel.showTrash(1)
            const dock = makeDock(5)
            tryCompare(dock, "taskZoneBoundary", 3)
            compare(dock.restBoundary, -1)
            DockModel.trashIndex = 4
            DockModel.restCount = 1
            DockModel.items.move(1, 4, 1)
            tryVerify(() => items(dock)[4].isTrash)
            const its = items(dock)
            for (const [line, before] of [[separatorOf(dock), 1], [restSeparatorOf(dock), 3]]) {
                tryVerify(() => line.itemBefore === its[before] && line.itemBehind === its[before + 1], T.hangLimit)
                tryVerify(() => Math.abs(line.primaryCenter - (its[before].itemCenterX + its[before + 1].itemCenterX) / 2) < 0.01)
            }
        }

        function test_emptySectionsHaveNoSeparator() {
            DockSettings.separateLaunchers = true
            DockSettings.separateRest = true
            addTasks(["A", "B"], { IsLauncher: true })
            DockModel.pinnedTaskCount = 2
            DockModel.showTrash(2)
            DockModel.restCount = 1
            const dock = makeDock(3)
            compare([dock.taskZoneBoundary, dock.restBoundary], [-1, 2])
            DockModel.pinnedTaskCount = 0
            compare([dock.taskZoneBoundary, dock.restBoundary], [-1, 2])
            DockModel.restCount = 0
            compare([dock.taskZoneBoundary, dock.restBoundary], [-1, -1])
            compare(dock._zoneGaps, 0)
        }

        // Trash can leave the end, and its divider goes with it at once; apps
        // stay in front of the divider.
        function test_trashDragAcrossTheEndDivider() {
            const dock = makeSectionedDock()
            const its = items(dock)
            const at = i => its[i].mapToItem(dock, its[i].width / 2, 0).x
            dock._dragItem = its[3]
            compare([0, 2, 4].map(i => dock.computeDropIndex(at(i))), [2, 2, 3])
            dock._dragItem = null
            const to = startDrag(dock, its[4], its[1])
            tryCompare(dock, "restBoundary", -1)
            verify(!restSeparatorOf(dock).visible)
            verify(separatorOf(dock).visible)
            const back = centerOf(its[4])
            mouseMove(stage, back.x + 10, to.y, -1, Qt.LeftButton)
            tryCompare(dock, "restBoundary", 4)
            mouseRelease(stage, back.x + 10, to.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").length, 0)
            compare(dock._heldRestCount, -1)
        }

        function test_lineBelongsToNoIcon_data() {
            const rows = []
            for (const edge of dockEdges())
                for (const zoom of [1, 1.6])
                    for (const style of [0, 1]) rows.push({ tag: edge.tag + ", zoom " + zoom + ", style " + style, edge: edge.edge, zoom: zoom, style: style })
            return rows
        }

        // Without a margin the icons touch the line, and half their spacing
        // reaches past it.
        function test_lineBelongsToNoIcon(data) {
            Object.assign(DockSettings, { dividerMargin: 0, iconSpacing: 4, maxZoomFactor: data.zoom, zoomStyle: data.style, zoomAnimationPreset: 3 })
            root.width = 800
            root.height = 600
            DockView.edge = data.edge
            const dock = makeSectionedDock()
            for (const line of [separatorOf(dock), restSeparatorOf(dock)]) {
                const p = line.mapToItem(stage, 0, 0)
                const across = line.mapToItem(stage, line.width / 2, line.height / 2)
                const at = offset => DockView.isVertical ? Qt.point(across.x, Math.round(p.y) + offset) : Qt.point(Math.round(p.x) + offset, across.y)
                mouseMove(stage, at(0).x, at(0).y)
                compare(dock.hoveredIndex, -1)
                mouseClick(stage, at(0).x, at(0).y)
                compare(DockActions.calls, [])
                mouseClick(stage, at(0).x, at(0).y, Qt.RightButton)
                compare(DockContextMenu.callsTo("showForTask").length, 0)
                for (const [offset, index] of [[-1, line.boundary - 1], [1, line.boundary]]) {
                    // From outside: an icon magnified in place covers the line.
                    mouseMove(stage, 400, 300)
                    tryCompare(dock, "hoveredIndex", -1)
                    mouseMove(stage, at(offset).x, at(offset).y)
                    compare(dock.hoveredIndex, index, "beside the line")
                }
                mouseMove(stage, 400, 300)
                tryCompare(dock, "hoveredIndex", -1)
            }
        }

        FrameAnimation {
            id: dividerFrames
            property var sample: null
            property var seen: []
            onTriggered: seen.push(sample())
        }

        function test_endDividerFollowsTheClosingGap_data() {
            return [{ tag: "first app", index: 0 }, { tag: "app before the last", index: 2 }]
        }

        // An app is dragged off the dock, back, off again and let go, which
        // removes it: the line stays in the middle between the last app and the
        // app menu button in every frame.
        function test_endDividerFollowsTheClosingGap(data) {
            Object.assign(DockSettings, { previewEnabled: false, separateRest: true, appMenuEnabled: true, appMenuPosition: 1, maxZoomFactor: 1 })
            addSeparatedTasks()
            const dock = makeDock(4)
            tryCompare(dock, "restBoundary", 4)
            const line = restSeparatorOf(dock)
            let last = items(dock)[3]
            const button = menuButton(dock)
            const middle = item => { const b = drawnBounds(item, dock); return b.x + b.width / 2 }
            awaitRest(dock)
            dividerFrames.seen = []
            dividerFrames.sample = () => ({ off: middle(line) - (middle(last) + middle(button)) / 2, gap: middle(button) - middle(last) })
            const start = dividerFrames.sample()
            verify(Math.abs(start.off) <= 0.6, "at rest off by " + start.off)
            dock._dragItem = items(dock)[data.index]
            dividerFrames.start()
            // Slow, so that no late frame ends a move: it is seen on its way.
            AnimationSpeed.set(shortDuration, 5000)
            const panel = last.parent.parent
            dock._dragOutside = true
            tryVerify(() => panel.closedGap > dock._slotPitch * 0.5, T.hangLimit)
            dock._dragOutside = false
            tryVerify(() => panel.closedGap < dock._slotPitch * 0.1, T.hangLimit)
            AnimationSpeed.set(shortDuration, longDuration)
            dock._dragOutside = true
            tryVerify(() => panel.closedGap === panel._extent - Math.max(panel._extent - dock._slotPitch, Kirigami.Units.gridUnit * 6), T.hangLimit)
            // As _endDrag() does; the mock model keeps what is removed.
            dock._rearrange(() => {
                DockModel.tasksModel.removeTask(data.index)
                return true
            }, order => order.splice(data.index, 1))
            last = items(dock)[2]
            dividerFrames.sample()
            awaitRest(dock)
            const count = dividerFrames.seen.length
            tryVerify(() => dividerFrames.seen.length > count, T.hangLimit) // the frame at rest
            dividerFrames.stop()
            compare([items(dock).length, dock.restBoundary, dock._dragOutside], [3, 3, false])
            const worst = Math.max(...dividerFrames.seen.map(frame => Math.abs(frame.off)))
            verify(worst <= 0.6, "off by up to " + worst + " px")
        }

        // Like any other gap between two icons.
        function test_separatorIsOnlyALine() {
            const dock = makeSectionedDock()
            const line = separatorOf(dock)
            const p = line.mapToItem(stage, line.width / 2, line.height / 2)
            const area = T.findFirst(dock, o => o.givingUpPress !== undefined)
            mouseMove(stage, p.x, p.y)
            compare(dock.hoveredIndex, -1)
            compare(area.cursorShape, Qt.ArrowCursor)
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            mouseMove(stage, p.x, p.y - 40, -1, Qt.LeftButton)
            verify(!DockVisibility.dragActive)
            mouseRelease(stage, p.x, p.y - 40, Qt.LeftButton)
            compare(DockSettings.iconSize, 48)
            compare(DockActions.calls, [])
        }

        // --- Items that are no tasks (DockItemSource) ---

        function addExtra(name, extra) {
            DockModel.tasksModel.addTask(Object.assign({ display: name, IsWindow: false, ExtraKind: "thing", CanReorder: true }, extra))
        }

        function test_extraItemsAreOrderedAmongTheirKind() {
            addTasks(["A", "B"])
            addExtra("other", { ExtraKind: "other" })
            for (const name of ["x", "y", "z"]) addExtra(name)
            const dock = makeDock(6)
            const its = items(dock)
            const at = i => its[i].mapToItem(dock, its[i].width / 2, 0).x
            dock._dragItem = its[3]
            compare(dock.computeDropIndex(at(5)), 5)
            compare(dock.computeDropIndex(at(0)), 3)
            dock._dragItem = its[0]
            compare(dock.computeDropIndex(at(5)), 1)
            dock._dragItem = null

            const p = hoverItem(its[3])
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            for (let i = 1; i <= 10; ++i) mouseMove(stage, p.x + i * (at(4) - at(3)) / 10, p.y)
            verify(its[3].isDragSource)
            mouseRelease(stage, p.x + at(4) - at(3), p.y, Qt.LeftButton)
            const moves = DockActions.callsTo("moveTask")
            compare(moves.length, 1)
            compare(moves[0].args, [3, 4])
        }

        // --- Minimized windows (MinimizedWindows) ---

        function addWindowTile(name, extra) {
            addExtra(name, Object.assign({ ExtraKind: "window", CanReorder: false, Aspect: 1.5, AppIcon: "kwrite",
                                           Face: Qt.resolvedUrl("../../src/qml/WindowTile.qml") }, extra))
        }

        function test_windowsAimAtThePlaceTheirItemWillHave_data() {
            const rows = []
            for (const edge of [0, 1, 2, 3]) {
                rows.push({ tag: "edge " + edge, edge: edge })
                rows.push({ tag: "edge " + edge + ", first behind the divider", edge: edge, divided: true })
                rows.push({ tag: "edge " + edge + ", in front of the last item", edge: edge, divided: true, rest: 1 })
                rows.push({ tag: "edge " + edge + ", the dock shrinks", edge: edge, divided: true, shrinks: true })
            }
            rows.push({ tag: "app menu button", edge: 1, button: true, divided: true })
            return rows
        }
        function test_windowsAimAtThePlaceTheirItemWillHave(data) {
            DockSettings.edge = data.edge
            DockView.edge = data.edge
            DockSettings.appMenuEnabled = !!data.button
            DockSettings.separateLaunchers = DockSettings.separateRest = !!data.divided
            DockModel.pinnedTaskCount = 1
            const rest = data.rest ?? 0
            DockModel.restCount = rest
            addTasks(["A", "B"])
            if (rest > 0) addExtra("last")
            const place = 2
            DockModel.nextTileIndex = place
            if (data.shrinks) DockView.fittingSlots = 2
            const dock = makeDock(2 + rest)
            tryVerify(() => DockModel.tileGeometryRequests.some(r => r.index === 0))
            const aim = DockModel.tileGeometryRequests.filter(r => r.index === 0).pop().icon
            compare(aim.width, data.shrinks ? 32 : DockSettings.iconSize)

            // The mock can only append: the last item becomes the window's.
            DockModel.tileGeometryRequests = []
            DockModel.nextTileIndex = place + 1
            DockModel.restCount = rest + 1
            if (rest > 0) DockModel.tasksModel.removeTask(place)
            if (data.shrinks) DockView.fittedIconSize = 32
            addWindowTile("notes")
            if (rest > 0) addExtra("last")
            tryVerify(() => items(dock).length === 3 + rest)
            const tile = items(dock)[place]
            tryVerify(() => DockModel.tileGeometryRequests.some(r => r.index === place))
            tryVerify(() => {
                const icon = DockModel.tileGeometryRequests.filter(r => r.index === place).pop().icon
                return Math.abs(icon.x - aim.x) < 0.6 && Math.abs(icon.y - aim.y) < 0.6 && icon.width === aim.width
            }, T.hangLimit, "published where it was aimed")
            // Where the icon square is once everything has come to rest.
            const face = T.findFirst(tile, o => o.picture !== undefined && o.leaving !== undefined)
            verify(face)
            tryVerify(() => {
                const at = face.mapToItem(dock, 0, 0)
                return Math.abs(at.x - aim.x) < 0.6 && Math.abs(at.y - aim.y) < 0.6
            })
        }

        function test_itemsStayUnderThePointerWhenAWindowIsMinimized_data() {
            return [
                { tag: "no divider" },
                { tag: "one item", alone: true },
                { tag: "one item, without animations", alone: true, instant: true },
                { tag: "it brings the divider", divided: true },
                { tag: "the divider is there for the app menu", divided: true, button: true },
                { tag: "the divider is there for a folder", divided: true, folder: true },
                { tag: "a folder has just brought the divider", divided: true, folder: true, late: true },
            ]
        }
        function test_itemsStayUnderThePointerWhenAWindowIsMinimized(data) {
            Object.assign(DockSettings, { separateRest: !!data.divided, dividerMargin: 100, appMenuEnabled: !!data.button, appMenuPosition: 1 })
            addTasks(data.alone ? ["A"] : ["A", "B"])
            const rest = data.folder ? 1 : 0
            const place = (data.alone ? 1 : 2) + rest
            const addFolder = () => {
                DockModel.restCount = 1
                addStack("folder")
            }
            if (data.folder && !data.late) addFolder()
            DockModel.nextTileIndex = place
            const dock = makeDock(data.late ? 2 : place)
            const its = items(dock)
            const p = hoverItem(its[0])
            tryVerify(() => its[0].currentScale > DockSettings.maxZoomFactor - 0.001)
            if (data.late) {
                addFolder()
                tryVerify(() => items(dock).length === 3 && dock.restBoundary === 2)
            }
            // The dock has grown around its centre, and the icon in it.
            tryVerify(() => T.atRest(dock, false) && its[0].currentScale > DockSettings.maxZoomFactor - 0.001, T.hangLimit)
            const centre = () => its[0].mapToItem(dock, its[0].width / 2, 0).x
            const before = centre()
            tryVerify(() => DockModel.tileGeometryRequests.length > 0)
            const aim = dock._nextTileSlot.x
            const panel = T.findFirst(dock, o => o.restLength !== undefined && o.heldShift !== undefined)
            const length = panel.restLength
            let farthest = 0
            let seenOnTheWay = false
            const look = () => {
                farthest = Math.max(farthest, Math.abs(centre() - before))
                seenOnTheWay = seenOnTheWay || (panel.heldShift > 0 && panel.heldShift < dock._heldShift)
            }
            // So slow that a late frame does not skip it.
            AnimationSpeed.set(shortDuration, data.instant ? 0 : 600)
            dock.Window.window.afterAnimating.connect(look)
            DockModel.nextTileIndex = place + 1
            DockModel.restCount = rest + 1
            addWindowTile("notes")
            // A panel that grew only with the next frame would lag behind the shift.
            verify(panel.restLength > length)
            tryVerify(() => items(dock).length === place + 1 && panel.heldShift === dock._heldShift && T.atRest(dock, false), T.hangLimit)
            dock.Window.window.afterAnimating.disconnect(look)
            verify(seenOnTheWay || data.instant)
            verify(farthest < 1, "moved " + farthest + " px")
            compare(dock.hoveredIndex, 0)
            fuzzyCompare(items(dock)[place].tileSlot.x, aim, 0.01)
            // Centred again without the pointer.
            dock._pointerExited()
            tryVerify(() => Math.abs(panel.x + panel.width / 2 - dock.width / 2) < 0.6 && panel.width === panel.restLength)
        }

        // With one item the panel grows to one side, and the zoom is measured
        // from the panel's start.
        function test_zoomGlidesOnWhileAWindowIsMinimized() {
            Object.assign(DockSettings, { zoomAnimationPreset: 4, zoomFollowDelay: 1000 })
            addTasks(["A"])
            DockModel.nextTileIndex = 1
            const dock = makeDock(1)
            const its = items(dock)
            const p = hoverItem(its[0])
            tryVerify(() => its[0].currentScale > DockSettings.maxZoomFactor - 0.001)
            const panel = its[0].parent.parent
            const start = panel.x
            const pointer = panel.x + panel.mouseX + 20
            let way = 20
            let wrong = 0
            const look = () => {
                const now = Math.abs(pointer - panel.x - panel.zoomCursor)
                wrong = Math.max(wrong, now - way)
                way = now
            }
            mouseMove(stage, p.x + 20, p.y)
            tryVerify(() => panel.zoomCursor !== panel.mouseX)
            dock.Window.window.afterAnimating.connect(look)
            DockModel.nextTileIndex = 2
            DockModel.restCount = 1
            addWindowTile("notes")
            verify(panel.zoomCursor !== panel.mouseX)
            tryVerify(() => panel.x > start + 10 && way < 0.01, T.hangLimit)
            dock.Window.window.afterAnimating.disconnect(look)
            verify(wrong < 0.01, "moved " + wrong + " px away from the pointer")
        }

        function test_placeOfARestoredWindowIsEmpty() {
            addTasks(["A"])
            addWindowTile("notes")
            const dock = makeDock(2)
            const tile = items(dock)[1]
            const face = T.findFirst(tile, o => o.picture !== undefined && o.leaving !== undefined)
            tryCompare(face, "opacity", 1)
            hoverItem(tile)
            tryVerify(() => dockTooltip(dock).visible)
            DockModel.tasksModel.setTaskData(1, "display", "")
            DockModel.tasksModel.setTaskData(1, "Leaving", true)
            tryCompare(face, "opacity", 0)
            tryVerify(() => !dockTooltip(dock).visible)
            verify(tile.Accessible.ignored)
        }

        // The window below gets the clicks on what the picture covered.
        function test_emptyPlaceTakesNoInputAboveThePanel() {
            addTasks(["A"])
            addWindowTile("notes")
            const dock = makeDock(2)
            const tile = items(dock)[1]
            const p = hoverItem(tile)
            tryCompare(tile, "currentScale", DockSettings.maxZoomFactor)
            const above = DockVisibility.panelRect.y - 4
            mouseMove(stage, p.x, above)
            tryVerify(() => takesInput(p.x, above))
            compare(dock.hoveredIndex, 1)

            // The pointer rests.
            DockModel.tasksModel.setTaskData(1, "Leaving", true)
            tryVerify(() => !takesInput(p.x, above))
            tryCompare(dock, "hoveredIndex", -1)
            compare(dock._pointerTarget(), null)
            compare(items(dock).length, 2)

            DockModel.tasksModel.setTaskData(1, "Leaving", false)
            tryVerify(() => takesInput(p.x, above))
            tryCompare(dock, "hoveredIndex", 1)
        }

        // Beside a folder: what is left of the picture is neither the folder nor in
        // the way of it, for the pointer and for files.
        function test_emptyPlaceBesideAFolder() {
            addTasks(["A"])
            addStack("folder")
            addWindowTile("notes")
            DockModel.restCount = 2
            const dock = makeDock(3)
            const [, folder, tile] = items(dock)
            const p = hoverItem(tile)
            tryCompare(dock, "hoveredIndex", 2)
            DockModel.tasksModel.setTaskData(2, "Leaving", true)
            tryCompare(dock, "hoveredIndex", -1)
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            compare(DockStack.callsTo("show").length, 0)
            compare(DockActions.calls.length, 0)

            const area = findChild(dock, "externalDropArea")
            const over = item => item.mapToItem(area, item.width / 2, item.height / 2)
            startFileDrag(area, ["file:///tmp/a.txt"])
            tryVerify(() => area._aim(over(tile).x, over(tile).y) && area.place === 1)
            compare(area.dropTarget, null)
            tryVerify(() => area._aim(over(folder).x, over(folder).y) && area.dropTarget === folder)
            compare(area.place, -1)
            area._finish()

            const q = hoverItem(folder)
            tryCompare(dock, "hoveredIndex", 1)
            mouseClick(stage, q.x, q.y, Qt.LeftButton)
            compare(DockStack.callsTo("show").length, 1)
        }

        function test_windowDimsWhenItMovesToAnotherDesktop() {
            DockModel.virtualDesktopMode = 1
            addTasks(["A"])
            addWindowTile("notes", { IsOnCurrentDesktop: true, VirtualDesktops: "one" })
            const tile = items(makeDock(2))[1]
            compare(tile.opacity, 1)
            DockModel.tasksModel.setTaskData(1, "IsOnCurrentDesktop", false)
            DockModel.tasksModel.setTaskData(1, "VirtualDesktops", "two")
            tryCompare(tile, "opacity", DockSettings.otherDesktopOpacity)
        }

        function test_tileCastsTheShadowOfItsPicture() {
            addTasks(["A"])
            addWindowTile("notes")
            const dock = makeDock(2)
            const icons = items(dock).map(it => it.shadowedIcon)
            compare(icons[0].outlineSource, icons[0].source.toString())
            verify(icons[1].outlineSource.startsWith("image://window/plate/1.50"), icons[1].outlineSource)
            tryCompare(icons[1], "solidity", 1)
            DockModel.tasksModel.setTaskData(1, "Leaving", true)
            tryCompare(icons[1], "solidity", 0)
        }

        function test_dockTellsItsRoomAndHoldsItemsUnderThePointer() {
            addTasks(["A", "B"])
            DockModel.minimizedWindows.enabled = true
            const dock = makeDock(2)
            tryVerify(() => DockModel.minimizedWindows.docks.length > 0)
            const last = () => DockModel.minimizedWindows.docks[DockModel.minimizedWindows.docks.length - 1]
            compare(last().capacity, DockView.rowCapacity(DockSettings.iconSpacing, [], 0))
            verify(!last().holds)
            hoverItem(items(dock)[0])
            tryVerify(() => last().holds)
            dock._pointerExited()
            tryVerify(() => !last().holds)

            // Dragged files, which come without pointer events.
            const area = findChild(dock, "externalDropArea")
            const files = createTemporaryQmlObject("import QtQuick; Item { width: 1; height: 1 }", area)
            files.x = area.width / 2
            files.y = area.height / 2
            files.Drag.active = true
            tryVerify(() => last().holds)
            files.Drag.active = false
            tryVerify(() => !last().holds)
        }

        // The first tile brings the divider before the end. Were its place not
        // counted before, the tile would fit, stop fitting and be let in again
        // without end.
        function test_roomIsTheSameWithAndWithoutTheFirstTile() {
            DockSettings.separateRest = true
            addTasks(["A", "B"])
            DockModel.minimizedWindows.enabled = true
            const dock = makeDock(2)
            const room = () => DockModel.minimizedWindows.docks[DockModel.minimizedWindows.docks.length - 1].capacity
            tryVerify(() => DockModel.minimizedWindows.docks.length > 0)
            // A length at which the divider takes the last place.
            const length = DockView.fitLength
            for (let less = 0; less < DockSettings.iconSize + DockSettings.iconSpacing; ++less) {
                DockView.fitLength = length - less
                const before = room()
                DockModel.restCount = 1
                addWindowTile("notes")
                compare(dock.restBoundary, 2)
                compare(room(), before, "at " + DockView.fitLength)
                DockModel.restCount = 0
                DockModel.tasksModel.removeTask(2)
                compare(dock.restBoundary, -1)
            }
        }

        function test_extraItemActsLikeAnyItem() {
            addTasks(["A"])
            addExtra("x")
            const dock = makeDock(2)
            const x = items(dock)[1]
            compare(x.Accessible.name, "x")
            const p = hoverItem(x)
            tryVerify(() => dockTooltip(dock).visible)
            compare(PreviewController.callsTo("showPreview").length, 0)
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").pop().args[0], 1)
            mouseClick(stage, p.x, p.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForTask").pop().args[0], 1)
            // Files are for apps and Trash.
            compare(dock.computeExternalDropIndex(x.itemCenterX), -1)
        }

        // The keyboard selection stays with the item when rows shift.
        function test_selectionFollowsExtraItem() {
            addTasks(["A", "B"])
            addExtra("x")
            addExtra("y")
            const dock = makeDock(4)
            dock.startKeyboardNavigation()
            for (let i = 0; i < 3; ++i) dock.navigateItem(1)
            compare(dock.hoveredName, "y")
            DockModel.tasksModel.removeTask(0)
            tryCompare(dock, "hoveredIndex", 2)
            tryCompare(dock, "hoveredName", "y")
            DockModel.tasksModel.removeTask(2)
            tryCompare(dock, "hoveredIndex", -1)
        }

        function test_faceReplacesTheIcon() {
            addTasks(["A"])
            addExtra("x", { Face: Qt.resolvedUrl("TestFace.qml") })
            const dock = makeDock(2)
            const face = T.findFirst(items(dock)[1], o => o.objectName === "testFace")
            verify(face)
            compare(face.dockItem, items(dock)[1])
            compare(face.width, DockSettings.iconSize)
            verify(!T.findFirst(items(dock)[0], o => o.objectName === "testFace"))
            // The picked up item keeps its face.
            const p = hoverItem(items(dock)[1])
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            mouseMove(stage, p.x + 30, p.y)
            const ghost = T.findFirst(dock, o => o.objectName === "dragGhostInDock")
            tryVerify(() => T.findFirst(ghost, o => o.objectName === "testFace")?.dockItem === items(dock)[1])
            mouseRelease(stage, p.x + 30, p.y, Qt.LeftButton)
        }

        // --- Background players (rows behind the tasks) ---

        function addBackgroundPlayer(name) {
            const launcher = "applications:" + name + ".desktop"
            const row = DockModel.tasksModel.addTask({ display: name, IsWindow: false, IsBackground: true, LauncherUrl: launcher })
            DockModel.media.withMedia = DockModel.media.withMedia.concat([launcher])
            return row
        }

        function test_hoverShowsMediaWithoutAWindow_data() {
            return [
                { tag: "background", background: true, controls: true, preview: true },
                { tag: "pinned", background: false, controls: true, preview: true },
                { tag: "controls-off", background: true, controls: false, preview: false },
            ]
        }

        function test_hoverShowsMediaWithoutAWindow(data) {
            DockSettings.previewMediaControls = data.controls
            addTasks(["A"])
            const row = addBackgroundPlayer("music")
            DockModel.tasksModel.setTaskData(row, "IsBackground", data.background)
            const dock = makeDock(2)
            hoverItem(items(dock)[1])
            if (data.preview) {
                tryCompare(PreviewController, "visible", true, T.hangLimit)
                compare(PreviewController.parentIndex, 1)
            } else {
                tryCompare(dockTooltip(dock), "visible", true, T.hangLimit)
                verify(!PreviewController.visible)
            }
        }

        function test_backgroundPlayerIsNotDragged() {
            addTasks(["A", "B"])
            addBackgroundPlayer("music")
            const dock = makeDock(3)
            const p = hoverItem(items(dock)[2])
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            wait(400)
            for (let i = 1; i <= 8; ++i) {
                mouseMove(stage, p.x - i * 12, p.y)
                wait(20)
            }
            verify(items(dock).every(it => !it.isDragSource))
            mouseRelease(stage, p.x - 96, p.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").length, 0)
            compare(DockActions.callsTo("activate").length, 0) // released on another item

            // Nor is it a place to drop a task or a file.
            dock._dragItem = items(dock)[0]
            compare(dock.computeDropIndex(stage.width), 1)
            dock._dragItem = null
        }

        function test_heldBackgroundPlayerOpensItsMenu() {
            addTasks(["A"])
            addBackgroundPlayer("music")
            const dock = makeDock(2)
            const p = hoverItem(items(dock)[1])
            mousePress(stage, p.x, p.y, Qt.LeftButton)
            tryVerify(() => DockContextMenu.callsTo("showForTask").length === 1, T.hangLimit)
            compare(DockContextMenu.callsTo("showForTask")[0].args, [1])
            mouseRelease(stage, p.x, p.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, 0)
        }

        // Trash is last behind the players, or among the tasks in front of them.
        function test_trashDragPassesBackgroundPlayers_data() {
            return [
                { tag: "last", trash: 3, targets: [0, 1, 3, 3], task: [0, 1, 1, 3] },
                { tag: "among the tasks", trash: 1, targets: [0, 1, 3, 3], task: [0, 1, 2, 2] },
            ]
        }
        function test_trashDragPassesBackgroundPlayers(data) {
            addTasks(["A", "B"])
            addBackgroundPlayer("music")
            DockModel.showTrash(data.trash)
            const dock = makeDock(4)
            const its = items(dock)
            compare(its.map(it => it.displayName), data.trash === 3 ? ["A", "B", "music", "Trash"] : ["A", "Trash", "B", "music"])
            const rest = its.map(it => it.mapToItem(dock, it.width / 2, 0).x)
            dock._dragItem = its[data.trash]
            compare(rest.map(x => dock.computeDropIndex(x)), data.targets)
            // A task goes to either side of Trash, never among the players.
            dock._dragItem = its[0]
            compare(rest.map(x => dock.computeDropIndex(x)), data.task)
            dock._dragItem = null
        }

        // Rows shift while Trash or the app menu button is selected.
        function test_keyboardSelectionStaysOnTrashAndMenuButton() {
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = 0
            addTasks(["A"])
            DockModel.showTrash(1)
            const dock = makeDock(2)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            compare(dock.hoveredName, "Trash")
            DockModel.items.setProperty(0, "display", "A changed")
            wait(100)
            compare(dock.hoveredIndex, 1)
            compare(dock.hoveredName, "Trash")
            verify(dock._zoomActive)

            keyClick(Qt.Key_Left)
            keyClick(Qt.Key_Left)
            verify(dock.appMenuHovered)
            DockModel.items.setProperty(0, "display", "A again")
            wait(100)
            verify(dock.appMenuHovered)
            verify(dock._zoomActive)
            compare(dock.hoveredName, "App Menu")
        }

        function test_clickOnBackgroundPlayerCountsForThePressedOne() {
            addTasks(["A"])
            addBackgroundPlayer("music")
            const dock = makeDock(2)
            let p = hoverItem(items(dock)[1])
            mouseClick(stage, p.x, p.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, 1)
            compare(DockActions.callsTo("activate")[0].args, [1])

            mousePress(stage, p.x, p.y, Qt.LeftButton)
            DockModel.tasksModel.setTaskData(1, "LauncherUrl", "applications:evil.desktop")
            mouseRelease(stage, p.x, p.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, 1)
        }

        // Items come and go and the dock recentres: an open popup follows.
        function test_previewFollowsItsItemAfterALayoutChange_data() { return dockEdges() }
        function test_previewFollowsItsItemAfterALayoutChange(data) {
            DockView.edge = data.edge
            root.height = 800
            addTasks(["A", "B"])
            const dock = makeDock(2)
            const vertical = data.edge > 1
            dock.startKeyboardNavigation()
            keyClick([Qt.Key_Down, Qt.Key_Up, Qt.Key_Right, Qt.Key_Left][data.edge])
            verify(PreviewController.visible)
            const before = PreviewController.callsTo("showPreview")[0].args[1]
            addBackgroundPlayer("music")
            const expected = () => {
                const item = items(dock)[0]
                const centre = item.mapToGlobal(item.width / 2, item.height / 2)
                return vertical ? centre.y - item.height / 2 : centre.x - item.width / 2
            }
            tryVerify(() => {
                const moves = PreviewController.callsTo("movePreview")
                return moves.length > 0 && Math.abs(moves[moves.length - 1].args[0] - expected()) < 1
            }, T.hangLimit)
            verify(Math.abs(expected() - before) > 10)
        }

        // The popup stays where it is put: it must go by where the icon will
        // be, not by where a running zoom or cursor animation shows it.
        function previewOffset(dock, index, call) {
            const item = items(dock)[index]
            const vertical = DockView.isVertical
            const centre = item.mapToGlobal(item.width / 2, item.height / 2)
            const args = call.args.slice(-2)
            return args[0] + args[1] / 2 - (vertical ? centre.y : centre.x)
        }
        function settle(dock, index) {
            tryCompare(items(dock)[index], "currentScale", DockSettings.maxZoomFactor)
            let last = NaN
            tryVerify(() => {
                const offset = items(dock)[index].currentOffset
                const still = offset === last
                last = offset
                wait(60)
                return still
            })
        }

        function test_previewOpenedDuringTheZoomIsOnItsIcon_data() { return dockEdges() }
        function test_previewOpenedDuringTheZoomIsOnItsIcon(data) {
            DockView.edge = data.edge
            root.height = 800
            addTasks(["A", "B", "C", "D"])
            const dock = makeDock(4)
            const next = data.edge > 1 ? Qt.Key_Down : Qt.Key_Right
            dock.startKeyboardNavigation()
            settle(dock, 0) // full zoom; only the cursor travels now
            keyClick(next)
            keyClick(next)
            keyClick(next)
            keyClick([Qt.Key_Down, Qt.Key_Up, Qt.Key_Right, Qt.Key_Left][data.edge])
            verify(PreviewController.visible)
            settle(dock, 3)
            fuzzyCompare(previewOffset(dock, 3, PreviewController.callsTo("showPreview")[0]), 0, 0.5)
        }

        // An item that has just arrived is not in its slot yet: the popup
        // follows it there while the keyboard cursor is still travelling.
        function test_previewOfANewItemEndsOnItsIcon_data() { return dockEdges() }
        function test_previewOfANewItemEndsOnItsIcon(data) {
            DockView.edge = data.edge
            root.height = 800
            const dock = makeDock(0)
            addTasks(["A"])
            tryVerify(() => items(dock).length === 1)
            dock.startKeyboardNavigation()
            keyClick([Qt.Key_Down, Qt.Key_Up, Qt.Key_Right, Qt.Key_Left][data.edge])
            verify(PreviewController.visible)
            settle(dock, 0)
            const calls = PreviewController.callsTo("showPreview").concat(PreviewController.callsTo("movePreview"))
            fuzzyCompare(previewOffset(dock, 0, calls[calls.length - 1]), 0, 0.5)
        }

        function test_zoomDoesNotMoveThePreview() {
            addTasks(["A", "B"])
            const dock = makeDock(2)
            const p = hoverItem(items(dock)[0])
            tryCompare(PreviewController, "visible", true)
            for (let i = 1; i <= 8; ++i) {
                mouseMove(stage, p.x + i, p.y)
                wait(20)
            }
            wait(200)
            compare(PreviewController.callsTo("movePreview").length, 0)
        }

        function test_keyboardReachesBackgroundPlayer() {
            addTasks(["A"])
            addBackgroundPlayer("music")
            const dock = makeDock(2)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            compare(dock.hoveredIndex, 1)
            PreviewController.thumbnailCount = 0
            keyClick(Qt.Key_Up)
            verify(PreviewController.previewKeyboardActive)
            keyClick(Qt.Key_Return)
            compare(PreviewController.callsTo("activatePreviewThumbnail").length, 0)
            compare(DockActions.callsTo("activate")[0].args, [1])
        }

        function test_mediaKeysInThePreview() {
            addTasks(["A"])
            let dock = makeDock(1)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Up)
            verify(PreviewController.previewKeyboardActive)
            Object.assign(PreviewController.media, { hasPlayer: true, hasAudio: true, volume: 98 })
            keyClick(Qt.Key_Space)
            keyClick(Qt.Key_L)
            keyClick(Qt.Key_Plus)
            keyClick(Qt.Key_M)
            const calls = PreviewController.calls.filter(c => c.name.startsWith("media."))
            compare(calls.map(c => c.name), ["media.playPause", "media.seekBy", "media.adjustVolume", "media.toggleMute"])
            compare(calls[1].args, [10])
            compare(calls[2].args, [5])
        }

        function test_playAndPauseKeysAskForTheirState_data() {
            return [
                { tag: "play while paused", key: Qt.Key_MediaPlay, playing: false, calls: ["media.play"] },
                { tag: "play while playing", key: Qt.Key_MediaPlay, playing: true, calls: [] },
                { tag: "pause while playing", key: Qt.Key_MediaPause, playing: true, calls: ["media.pause"] },
                { tag: "pause while paused", key: Qt.Key_MediaPause, playing: false, calls: [] },
                { tag: "toggle", key: Qt.Key_MediaTogglePlayPause, playing: true, calls: ["media.playPause"] },
            ]
        }

        function test_playAndPauseKeysAskForTheirState(data) {
            addTasks(["A"])
            let dock = makeDock(1)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Up)
            verify(PreviewController.previewKeyboardActive)
            Object.assign(PreviewController.media, { hasPlayer: true, playing: data.playing })
            keyClick(data.key)
            compare(PreviewController.calls.filter(c => c.name.startsWith("media.")).map(c => c.name), data.calls)
        }

        // --- Context menu hover hold ---

        function test_rightClickRoutesToTaskOrDock_data() {
            return dockEdges()
        }

        function test_rightClickRoutesToTaskOrDock(data) {
            DockView.edge = data.edge
            DockSettings.maxZoomFactor = 1
            addTasks(["A"])
            let dock = makeDock(1)
            let c = centerOf(items(dock)[0])
            mouseClick(stage, c.x, c.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForTask").length, 1)
            compare(DockContextMenu.callsTo("showForTask")[0].args[0], 0)

            // Padding inside the actual panel, outside every icon slot.
            let panel = items(dock)[0].parent.parent
            verify(panel)
            let p = panel.mapToItem(stage, 1, 1)
            mouseClick(stage, p.x, p.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForDock").length, 1)
            compare(DockContextMenu.callsTo("showForTask").length, 1)

            // A keyboard-selected task must not steal a background click.
            dock.keyboardNavigating = true
            dock.hoveredIndex = 0
            mouseClick(stage, p.x, p.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForDock").length, 2)
        }

        // Four pinned and four running apps, zoomed in with the glide of Natural.
        function makeZonedDock(edge) {
            const vertical = edge >= 2
            const depth = DockView.surfaceHeight(48, 8, 1.6, vertical ? 278 : 36, 8)
            root.width = vertical ? depth : 1000
            root.height = vertical ? 1000 : depth
            DockView.edge = edge
            Object.assign(DockSettings, { iconSize: 48, iconSpacing: 4, maxZoomFactor: 1.6, zoomSpreadFactor: 1.2, zoomStyle: 0,
                zoomAnimationPreset: 0, previewEnabled: false, separateLaunchers: true })
            for (let i = 0; i < 8; ++i)
                addTasks(["App" + i], { IsWindow: i >= 4, IsLauncher: i < 4 })
            DockModel.pinnedTaskCount = 4
            const dock = makeDock(8)
            compare(dock.taskZoneBoundary, 4)
            awaitRest(dock)
            return dock
        }

        function glideArrived(dock) {
            const panel = items(dock)[0].parent.parent
            tryVerify(() => panel.zoomAmount === 1 && Math.abs(panel.zoomCursor - panel.mouseX) < 0.01, T.hangLimit)
            settleDeferredCallbacks()
        }

        function test_rightClickBesideTheIconsOfAZoomedDock_data() {
            return dockEdges()
        }

        // The divider and the padding at both ends belong to the dock.
        function test_rightClickBesideTheIconsOfAZoomedDock(data) {
            const dock = makeZonedDock(data.edge)
            const vertical = data.edge >= 2
            const its = items(dock)
            const slots = its.map(item => centerOf(item))
            const panel = its[0].parent.parent
            const near = panel.mapToItem(stage, 0, 0)
            const far = panel.mapToItem(stage, panel.width, panel.height)
            const at = position => vertical ? Qt.point(slots[0].x, position) : Qt.point(position, slots[0].y)
            const along = point => vertical ? point.y : point.x
            const places = [[(along(slots[3]) + along(slots[4])) / 2, 3], [along(near) + 1, 0], [along(far) - 1, 7]]
            let shown = 0
            for (const [position, beside] of places) {
                mouseMove(stage, slots[beside].x, slots[beside].y)
                glideArrived(dock)
                compare(dock.hoveredIndex, beside)
                const p = at(position)
                mouseMove(stage, p.x, p.y)
                glideArrived(dock)
                compare(dock.hoveredIndex, -1, "at " + position)
                mouseClick(stage, p.x, p.y, Qt.RightButton)
                compare(DockContextMenu.callsTo("showForTask").length, 0, "task menu at " + position)
                compare(DockContextMenu.callsTo("showForDock").length, ++shown)
            }
        }

        function test_slowlyOverTheDivider_data() {
            return dockEdges()
        }

        // The hover goes from one icon to the other without coming back,
        // whether the zoom still follows the pointer or has arrived.
        function test_slowlyOverTheDivider(data) {
            const dock = makeZonedDock(data.edge)
            const vertical = data.edge >= 2
            const slots = items(dock).map(item => centerOf(item))
            const along = point => vertical ? point.y : point.x
            const at = position => vertical ? Qt.point(slots[0].x, position) : Qt.point(position, slots[0].y)
            for (const pause of ["none", "short", "until the zoom has arrived"]) {
                for (const [from, to] of [[3, 4], [4, 3]]) {
                    mouseMove(stage, slots[from].x, slots[from].y)
                    glideArrived(dock)
                    const seen = [dock.hoveredIndex]
                    const note = () => { if (dock.hoveredIndex !== seen[seen.length - 1]) seen.push(dock.hoveredIndex) }
                    dock.hoveredIndexChanged.connect(note)
                    // The last pixels of one icon to the first of the other.
                    const step = to > from ? 1 : -1
                    const first = Math.round(along(slots[from])) + step * 22
                    const end = Math.round(along(slots[to])) - step * 22
                    for (let p = first; p !== end; p += step) {
                        mouseMove(stage, at(p).x, at(p).y)
                        if (pause === "short") wait(12)
                        else if (pause !== "none") glideArrived(dock)
                    }
                    glideArrived(dock)
                    dock.hoveredIndexChanged.disconnect(note)
                    const steps = seen.filter(index => index >= 0).join()
                    compare(steps, from + "," + to, "hover went " + seen + ", pause per pixel: " + pause)
                }
            }
        }

        function test_emptyDockRightClick() {
            let dock = makeDock(0)
            let panel = T.findFirst(dock, o => o.hasOwnProperty("restEdgePos"))
            verify(panel)
            let p = panel.mapToItem(stage, panel.width / 2, panel.height / 2)
            mouseClick(stage, p.x, p.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForDock").length, 1)
            compare(DockContextMenu.callsTo("showForTask").length, 0)
        }

        // Opens the mock menu the way production does: DockShell holds the
        // preview hidden (PreviewController::setHeld) while it is open.
        function openContextMenu() {
            DockContextMenu.open = true
            PreviewController.hidePreview()
        }

        // Hovers item 1 of three windows until its preview is shown, then
        // opens the menu and delivers the pointer events QtWayland produces
        // under the popup grab (a fake leave) plus motion over another icon.
        function holdHoverUnderContextMenu() {
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            let other = centerOf(its[0])
            hoverItem(its[1])
            tryCompare(its[1], "currentScale", DockSettings.maxZoomFactor)
            tryCompare(PreviewController, "visible", true)
            let panel = its[1].parent.parent
            let anchor = Qt.point(panel.mouseX, panel.mouseY)

            openContextMenu()
            mouseMove(stage, -1, -1)
            mouseMove(stage, other.x, other.y)
            return { dock: dock, its: its, panel: panel, anchor: anchor }
        }

        function test_contextMenuHoldsHoverAndZoom() {
            let s = holdHoverUnderContextMenu()
            let shows = PreviewController.callsTo("showPreview").length
            let deadline = Date.now() + DockSettings.previewHoverDelay + 200
            tryVerify(() => PreviewController.callsTo("showPreview").length > shows
                      || Date.now() >= deadline, T.hangLimit)

            compare(s.dock.hoveredIndex, 1)
            verify(s.dock._zoomActive)
            compare(s.panel.mouseX, s.anchor.x)
            compare(s.panel.mouseY, s.anchor.y)
            compare(s.its[1].currentScale, DockSettings.maxZoomFactor)
            compare(PreviewController.callsTo("showPreview").length, shows,
                    "a preview was requested while the context menu was open")
            verify(!PreviewController.visible)
            verify(!dockTooltip(s.dock).visible)
            compare(DockVisibility.hovered, true)
        }

        function test_contextMenuCloseWithPointerInsideResumesHover() {
            let s = holdHoverUnderContextMenu()
            let shows = PreviewController.callsTo("showPreview").length

            DockView.pointerInside = true
            DockContextMenu.open = false
            tryVerify(() => PreviewController.callsTo("showPreview").length > shows, T.hangLimit,
                      "the held item's preview did not return after the menu closed")
            let calls = PreviewController.callsTo("showPreview")
            compare(calls[calls.length - 1].args[0], 1)
            compare(s.dock.hoveredIndex, 1)
            verify(s.dock._zoomActive)
            compare(s.panel.mouseX, s.anchor.x)
            compare(s.its[1].currentScale, DockSettings.maxZoomFactor)
            compare(DockVisibility.hovered, true)
        }

        function test_contextMenuCloseWithPointerOutsideReleasesHover() {
            let s = holdHoverUnderContextMenu()

            DockView.pointerInside = false
            DockContextMenu.open = false
            tryCompare(s.dock, "hoveredIndex", -1)
            verify(!s.dock._zoomActive)
            verify(!s.panel.pointerInZone)
            for (let it of s.its) tryCompare(it, "currentScale", 1.0)
            compare(DockVisibility.hovered, false)
        }

        // The pointer rests on item 1's preview (the preview keeps the dock
        // hovered), the Focus Dock shortcut starts keyboard navigation and
        // the Menu key opens the menu, whose hold hides that preview.
        function holdPreviewHoverUnderKeyboardMenu() {
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            hoverItem(its[1])
            tryCompare(PreviewController, "visible", true)
            mouseMove(stage, -1, -1) // onto the preview surface
            compare(DockVisibility.hovered, true, "the preview no longer keeps the dock hovered")
            DockVisibility.setKeyboardActive(true)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            let selected = dock.hoveredIndex
            verify(selected >= 0, "keyboard navigation selected no item")
            tryCompare(its[selected], "currentScale", DockSettings.maxZoomFactor)
            openContextMenu()
            return { dock: dock, its: its, selected: selected }
        }

        function test_keyboardMenuCloseWithPointerOffDockReleasesPreviewHover() {
            let s = holdPreviewHoverUnderKeyboardMenu()

            DockView.pointerInside = false
            DockContextMenu.open = false
            compare(DockVisibility.hovered, false, "stale preview hover would keep the dock from hiding")
            verify(s.dock.keyboardNavigating)
            compare(s.dock.hoveredIndex, s.selected)
            compare(s.its[s.selected].currentScale, DockSettings.maxZoomFactor)
        }

        function test_keyboardMenuCloseWithPointerOnDockKeepsHover() {
            let s = holdPreviewHoverUnderKeyboardMenu()

            DockView.pointerInside = true
            DockContextMenu.open = false
            compare(DockVisibility.hovered, true)
            verify(s.dock.keyboardNavigating)
            compare(s.dock.hoveredIndex, s.selected)
        }

        // QtWayland sends no enter when the popup closes, so after a resume
        // Qt still thinks the pointer is outside the dock. A real compositor
        // leave then reaches no onExited and must end hover via pointerInside.
        function test_compositorLeaveAfterResumeReleasesStaleHover() {
            let s = holdHoverUnderContextMenu()
            // Last Qt event leaves the dock: the stale state after the grab.
            mouseMove(stage, -1, -1)
            DockView.pointerInside = true
            let shows = PreviewController.callsTo("showPreview").length
            DockContextMenu.open = false
            tryVerify(() => PreviewController.callsTo("showPreview").length > shows, T.hangLimit)
            compare(s.dock.hoveredIndex, 1)

            // Pointer jumps to another surface without moving over the dock.
            let hides = PreviewController.callsTo("hidePreviewDelayed").length
            DockView.pointerInside = false
            tryCompare(s.dock, "hoveredIndex", -1)
            verify(PreviewController.callsTo("hidePreviewDelayed").length > hides)
            // Production's delayed hide fires; the preview must stay closed.
            PreviewController.hidePreview()
            shows = PreviewController.callsTo("showPreview").length
            verify(!s.dock._zoomActive)
            compare(DockVisibility.hovered, false)
            wait(DockSettings.previewHoverDelay + 200)
            compare(PreviewController.callsTo("showPreview").length, shows,
                    "the preview reopened after the pointer left the dock")
            verify(!PreviewController.visible)
        }

        // Rows shifting under the held anchor re-run the hit test through
        // scale/geometry callbacks; none of them may move the held hover.
        function test_contextMenuHoldIgnoresGeometryHitTests() {
            let s = holdHoverUnderContextMenu()
            DockModel.tasksModel.removeTask(0)
            tryVerify(() => items(s.dock).length === 2, T.hangLimit)
            settleDeferredCallbacks()
            wait(100)  // delegateGeometryRefreshTimer and scale callbacks
            s.dock.updateHoveredItem()
            s.dock.trackPointer(-1, -1)

            compare(s.dock.hoveredIndex, 1)
            compare(s.dock.hoveredName, "B")
            verify(s.dock._zoomActive)
            compare(s.panel.mouseX, s.anchor.x)
            compare(s.panel.mouseY, s.anchor.y)
        }

        // "Close" on the last task from the menu: the window goes away after
        // the menu resumed hover with the pointer resting on the dock.
        function test_heldItemRemovedAfterResumeRehitsHover() {
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            hoverItem(its[2])
            tryCompare(its[2], "currentScale", DockSettings.maxZoomFactor)
            tryCompare(PreviewController, "visible", true)
            openContextMenu()
            mouseMove(stage, -1, -1)

            DockView.pointerInside = true
            DockContextMenu.open = false
            compare(dock.hoveredIndex, 2)
            // The resume reconciles, then restarts the held item's preview.
            let resumed = PreviewController.callsTo("showPreview").length
            tryVerify(() => PreviewController.callsTo("showPreview").length > resumed, T.hangLimit,
                      "the held item's preview did not return after the menu closed")
            let shows = PreviewController.callsTo("showPreview").length
            DockModel.tasksModel.removeTask(2)
            tryVerify(() => items(dock).length === 2, T.hangLimit)

            tryVerify(() => dock.hoveredIndex < 2, T.hangLimit,
                      "hover still points at the removed row")
            verify(dock.hoveredName !== "C")
            wait(DockSettings.previewHoverDelay + 200)
            verify(dock.hoveredIndex < 2)
            let tooltip = dockTooltip(dock)
            verify(!(tooltip.visible && dock.hoveredName === "C"),
                   "the removed task's tooltip was shown")
            let removed = PreviewController.callsTo("showPreview").slice(shows)
                .filter(c => c.args[0] >= 2)
            compare(removed.length, 0, "a preview was requested for the removed row")
        }

        // Rest-centre hit on the primary axis: the item whose slot now holds
        // a stage-space point the pointer never left.
        function itemUnderPoint(dock, panel, point) {
            let local = panel.mapFromItem(stage, point.x, point.y)
            let primary = DockView.isVertical ? local.y : local.x
            let best = -1
            let bestDist = Infinity
            for (let it of items(dock)) {
                let dist = Math.abs(primary - it.itemCenterX)
                if (dist < bestDist) { best = it.index; bestDist = dist }
            }
            return best
        }

        // Hovers `hover`, holds it under the context menu, removes `rows` (in
        // order) while held so the dock re-centres, then closes the menu with
        // the pointer still resting where it was.
        function resumeAfterHeldRemoval(names, hover, rows) {
            addTasks(names)
            let dock = makeDock(names.length)
            let its = items(dock)
            let panel = its[hover].parent.parent
            let pointer = hoverItem(its[hover])
            tryCompare(its[hover], "currentScale", DockSettings.maxZoomFactor)
            tryCompare(PreviewController, "visible", true)
            openContextMenu()
            mouseMove(stage, -1, -1)

            for (let row of rows)
                DockModel.tasksModel.removeTask(row)
            tryVerify(() => items(dock).length === names.length - rows.length, T.hangLimit)
            settleDeferredCallbacks()
            // The menu's hold keeps delegates at their compacted rest slots
            // immediately, but the panel width still animates to its rest
            // extent. The reconcile triggered by the close re-hit-tests the
            // resting pointer against panel-local slots, so the panel must
            // have finished re-centring first: mid-flight geometry can latch
            // the pointer onto the shifted row this scenario exists to avoid.
            let restWidth = Math.max(
                (names.length - rows.length) * DockSettings.iconSize
                    + (names.length - rows.length - 1) * DockSettings.iconSpacing
                    + dock.taskZoneGap + Kirigami.Units.largeSpacing * 2,
                Kirigami.Units.gridUnit * 6)
            tryVerify(() => {
                let target = itemUnderPoint(dock, panel, pointer)
                return target >= 0 && target !== hover
                    && Math.abs(primaryExtent(panel) - restWidth) < 1e-6
            }, T.hangLimit, "the held dock did not settle into its re-centred rest layout")
            compare(dock.hoveredIndex, hover, "the hold moved the hover")

            let shows = PreviewController.callsTo("showPreview").length
            DockView.pointerInside = true
            DockContextMenu.open = false
            return { dock: dock, panel: panel, pointer: pointer, shows: shows }
        }

        // Hover B, remove C and D under the menu: the re-centred dock puts A
        // under the resting pointer, which the panel-local anchor misses.
        function test_resumeAfterHeldRecentreHitsItemUnderPointer() {
            let s = resumeAfterHeldRemoval(["A", "B", "C", "D"], 1, [3, 2])
            let expected = () => itemUnderPoint(s.dock, s.panel, s.pointer)
            tryVerify(() => expected() >= 0 && s.dock.hoveredIndex === expected(), T.hangLimit,
                      "hover did not follow the item under the resting pointer")
            let target = expected()
            verify(target !== 1, "fixture: re-centring must move another item under the pointer")
            compare(s.dock.hoveredName, items(s.dock)[target].displayName)

            tryVerify(() => PreviewController.callsTo("showPreview").slice(s.shows)
                      .some(c => c.args[0] === target), T.hangLimit,
                      "no preview for the item under the pointer")
            wait(DockSettings.previewHoverDelay + 200)
            compare(s.dock.hoveredIndex, target)
            let stray = PreviewController.callsTo("showPreview").slice(s.shows)
                .filter(c => c.args[0] !== target)
            compare(stray.length, 0, "a preview was requested for an item not under the pointer")
        }

        // Zero hover delay: the resume must not restart the preview for the
        // held index (now a shifted row) before reconciliation re-hits it.
        function test_resumeAtZeroDelayWaitsForReconcile() {
            DockSettings.previewHoverDelay = 0
            let s = resumeAfterHeldRemoval(["A", "B", "C", "D", "E"], 2, [1, 0])
            // Row 2 still exists (E) but is no longer under the pointer.
            compare(items(s.dock).length, 3)
            let expected = () => itemUnderPoint(s.dock, s.panel, s.pointer)
            tryVerify(() => expected() >= 0 && s.dock.hoveredIndex === expected(), T.hangLimit,
                      "hover did not follow the item under the resting pointer")
            let target = expected()
            verify(target !== 2, "fixture: the held index must now be a shifted row")

            tryVerify(() => PreviewController.callsTo("showPreview").slice(s.shows)
                      .some(c => c.args[0] === target), T.hangLimit,
                      "no preview for the item under the pointer")
            wait(200)
            let stray = PreviewController.callsTo("showPreview").slice(s.shows)
                .filter(c => c.args[0] !== target)
            compare(stray.length, 0, "a preview was requested for the stale row before reconciliation")
        }

        // The menu closes before the layout settles, then a row is inserted
        // and a geometry hit test runs while reconciliation is pending: hover
        // stays held until the reconcile, so neither the row insert's auto
        // preview nor the hit test acts on the held index, which the insert
        // turns into a valid but unrelated row (H).
        function test_reconcileWindowHoldsHoverThroughInsertAndHitTest() {
            DockSettings.previewHoverDelay = 0
            addTasks(["A", "B", "C", "D", "E", "F", "G"])
            let dock = makeDock(7)
            let its = items(dock)
            let panel = its[4].parent.parent
            let pointer = hoverItem(its[4])
            tryCompare(its[4], "currentScale", DockSettings.maxZoomFactor)
            tryCompare(PreviewController, "visible", true)
            openContextMenu()
            mouseMove(stage, -1, -1)

            for (let row of [2, 1, 0])
                DockModel.tasksModel.removeTask(row)
            let shows = PreviewController.callsTo("showPreview").length
            DockView.pointerInside = true
            DockContextMenu.open = false
            verify(dock._hoverHeld, "hover released before the post-menu reconcile")
            addTasks(["H"])
            dock.updateHoveredItem()
            compare(dock.hoveredIndex, 4, "the reconcile window moved the held hover")
            compare(PreviewController.callsTo("showPreview").length, shows,
                    "a preview was requested during the reconcile window")

            tryVerify(() => !dock._hoverHeld, T.hangLimit, "reconciliation never ran")
            tryCompare(dock, "hoveredIndex", 3, T.hangLimit)
            let target = itemUnderPoint(dock, panel, pointer)
            compare(target, 3, "fixture: G must sit under the resting pointer")
            compare(dock.hoveredName, "G")
            tryVerify(() => PreviewController.callsTo("showPreview").slice(shows)
                      .some(c => c.args[0] === target), T.hangLimit,
                      "no preview for the item under the pointer")
            wait(200)
            let stray = PreviewController.callsTo("showPreview").slice(shows)
                .filter(c => c.args[0] !== target)
            compare(stray.length, 0, "a preview was requested for a row not under the pointer")
        }

        // Real motion over the dock while the reconcile is pending ends it and
        // is tracked normally.
        function test_motionDuringReconcileWindowTracksPointer() {
            let s = holdHoverUnderContextMenu()
            // The held move already reached its[0]; Qt drops a move to the same spot.
            let other = centerOf(s.its[0])
            other.x += 1
            // Keep the layout refresh pending so the reconcile cannot run first.
            s.dock.scheduleDelegateGeometryRefresh()
            DockView.pointerInside = true
            DockContextMenu.open = false
            verify(s.dock._hoverReconciling)
            let shows = PreviewController.callsTo("showPreview").length

            mouseMove(stage, other.x, other.y)
            verify(!s.dock._hoverReconciling, "real motion did not end the reconcile window")
            verify(!s.dock._hoverHeld)
            tryCompare(s.dock, "hoveredIndex", 0, T.hangLimit)
            tryVerify(() => PreviewController.callsTo("showPreview").slice(shows)
                      .some(c => c.args[0] === 0), T.hangLimit,
                      "the tracked item's preview did not open")
            let stale = PreviewController.callsTo("showPreview").slice(shows)
                .filter(c => c.args[0] !== 0)
            compare(stale.length, 0, "a preview was requested for the held item after motion")
        }

        function test_fastLauncherTooltipAtZeroDelay() {
            DockSettings.previewHoverDelay = 0
            DockModel.tasksModel.addTask({
                display: "Fast Launcher",
                IsWindow: false,
                IsLauncher: true,
            })
            let dock = makeDock(1)
            hoverItem(items(dock)[0])
            tryCompare(dockTooltip(dock), "visible", true, T.hangLimit)
            verify(!PreviewController.visible)
        }

        function test_fastLauncherTooltipRecoversAfterPreviewClose() {
            DockSettings.previewHoverDelay = 0
            addTasks(["Window"])
            DockModel.tasksModel.addTask({
                display: "Fast Launcher",
                IsWindow: false,
                IsLauncher: true,
            })
            let dock = makeDock(2)
            let its = items(dock)
            hoverItem(its[0])
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            hoverItem(its[1])
            tryCompare(its[1], "currentScale", DockSettings.maxZoomFactor, T.hangLimit)

            // Only recovery is asserted here. Overlap while a surface is
            // pending hide is covered by the separate explicit-preview test.
            PreviewController.hidePreview()
            tryCompare(dockTooltip(dock), "visible", true, T.hangLimit)
        }

        function test_previewClosePreservesPendingHoverDeadline() {
            DockSettings.previewHoverDelay = 1000
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let its = items(dock)
            hoverItem(its[0])
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            compare(PreviewController.parentIndex, 0)

            let started = Date.now()
            hoverItem(its[1])
            tryCompare(dock, "hoveredIndex", 1, T.hangLimit)
            tryVerify(() => Date.now() - started >= 750, T.hangLimit)
            verify(PreviewController.visible && PreviewController.parentIndex === 0,
                "runner was too slow: B appeared before A could close while its hover was pending")

            // Most of B's original hover delay has elapsed before A closes.
            // Restarting that delay would make B wait a full second again.
            let closedAt = Date.now()
            PreviewController.hidePreview()
            let observedAfterClose = -1
            tryVerify(() => {
                if (!PreviewController.visible || PreviewController.parentIndex !== 1)
                    return false
                if (observedAfterClose < 0)
                    observedAfterClose = Date.now() - closedAt
                return true
            }, T.hangLimit, "B's hover preview never appeared after A closed")
            verify(observedAfterClose < 750,
                "closing A restarted B's pending hover delay: B appeared after "
                + observedAfterClose + " ms")
            verify(!dockTooltip(dock).visible)
        }

        function test_previewInvalidationDuringDragDoesNotReopenTooltip() {
            DockSettings.previewEnabled = false
            DockSettings.groupedWindowClickAction = 1
            addGroupTask()
            addTasks(["Fallback"])
            let dock = makeDock(2)
            let item = items(dock)[0]
            let c = hoverItem(item)
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)

            mousePress(stage, c.x, c.y, Qt.LeftButton)
            let delta = 20
            tryVerify(() => {
                mouseMove(stage, c.x + delta, c.y, -1, Qt.LeftButton)
                delta = delta === 20 ? 21 : 20
                return item.isDragSource
            }, T.hangLimit, "drag source visual feedback never appeared")
            PreviewController.hidePreview()
            DockModel.tasksModel.removeTask(0)
            tryVerify(() => items(dock).length === 1, T.hangLimit)
            let tooltip = dockTooltip(dock)
            let deadline = Date.now() + DockSettings.previewHoverDelay + 100
            tryVerify(() => tooltip.visible || PreviewController.visible || Date.now() >= deadline, T.hangLimit)
            verify(!tooltip.visible, "preview invalidation reopened tooltip during drag")
            verify(!PreviewController.visible, "preview invalidation reopened popup during drag")
            mouseRelease(stage, c.x + delta, c.y, Qt.LeftButton)
            tryVerify(() => items(dock).every(it => !it.isDragSource), T.hangLimit)
            verify(!PreviewController.visible)
        }

        function test_group0ClickDoesNotOpenPreview() {
            DockSettings.groupedWindowClickAction = 0
            DockSettings.previewEnabled = false
            addGroupTask()
            let dock = makeDock(1)
            let c = hoverItem(items(dock)[0])
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            compare(PreviewController.visible, false)
        }

        function test_singleClickDoesNotOpenPreview() {
            DockSettings.singleWindowClickAction = 1
            DockSettings.groupedWindowClickAction = 1
            DockSettings.previewEnabled = false
            addTasks(["Single"])
            let dock = makeDock(1)
            let c = hoverItem(items(dock)[0])
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            compare(PreviewController.visible, false)
        }

        function test_membershipTransitionsUseCurrentGroupingAction() {
            DockSettings.singleWindowClickAction = 1
            DockSettings.groupedWindowClickAction = 1
            DockSettings.previewEnabled = false
            let row = DockModel.tasksModel.addTask({
                display: "Adaptive",
                AppId: "adaptive",
                IsWindow: true,
                IsGroupParent: false,
            })
            DockModel.tasksModel.addChildTask(row, {
                display: "Adaptive child 1",
                IsWindow: true,
                IsActive: true,
            })
            let dock = makeDock(1)
            let c = hoverItem(items(dock)[0])

            // One child: single-window setting, so no explicit preview.
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            compare(PreviewController.visible, false)

            // Two children: grouped setting, so the same click opens preview.
            DockModel.tasksModel.addChildTask(row, {
                display: "Adaptive child 2",
                IsWindow: true,
                IsActive: false,
            })
            DockModel.tasksModel.setTaskData(row, "IsGroupParent", true)
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)

            // Back to one child: leave the popup and return to single behavior.
            PreviewController.hidePreview()
            DockModel.tasksModel.removeChildTask(row, 1)
            DockModel.tasksModel.setTaskData(row, "IsGroupParent", false)
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            compare(PreviewController.visible, false)
        }

        function test_nonLeftKeyboardAndDragNeverOpenPreview_data() {
            return [
                { tag: "single0-group0", single: 0, grouped: 0 },
                { tag: "single0-group1", single: 0, grouped: 1 },
                { tag: "single0-group2", single: 0, grouped: 2 },
                { tag: "single1-group0", single: 1, grouped: 0 },
                { tag: "single1-group1", single: 1, grouped: 1 },
                { tag: "single1-group2", single: 1, grouped: 2 },
            ]
        }

        function test_nonLeftKeyboardAndDragNeverOpenPreview(data) {
            DockSettings.singleWindowClickAction = data.single
            DockSettings.groupedWindowClickAction = data.grouped
            DockSettings.previewEnabled = false
            DockSettings.previewHoverDelay = 1000
            addGroupTask()
            let dock = makeDock(1)
            let c = hoverItem(items(dock)[0])

            mouseClick(stage, c.x, c.y, Qt.MiddleButton)
            compare(PreviewController.visible, false)
            mouseClick(stage, c.x, c.y, Qt.RightButton)
            compare(PreviewController.visible, false)
            mouseWheel(stage, c.x, c.y, 0, 120)
            mouseWheel(stage, c.x, c.y, 0, -120)
            compare(PreviewController.visible, false)

            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Return)
            compare(PreviewController.visible, false)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Space)
            compare(PreviewController.visible, false)

            // Hold and move far enough to become an internal drag. The left
            // release must not be reinterpreted as an explicit preview click.
            mouseMove(stage, c.x + 1, c.y)
            tryCompare(dock, "hoveredIndex", 0, T.hangLimit)
            mousePress(stage, c.x + 1, c.y, Qt.LeftButton)
            let delta = 20
            tryVerify(() => {
                mouseMove(stage, c.x + delta, c.y, -1, Qt.LeftButton)
                delta = delta === 20 ? 21 : 20
                return items(dock)[0].isDragSource
            }, T.hangLimit, "drag source visual feedback never appeared")
            mouseRelease(stage, c.x + delta, c.y, Qt.LeftButton)
            tryCompare(items(dock)[0], "isDragSource", false, T.hangLimit)
            compare(PreviewController.visible, false)
            verify(!dockTooltip(dock).visible)
        }

        function test_dragExitAndReentryReleaseDoesNotOpenPreview() {
            DockSettings.previewEnabled = false
            DockSettings.previewHoverDelay = 1000
            DockSettings.groupedWindowClickAction = 1
            addGroupTask()
            let dock = makeDock(1)

            // Give the actual MouseArea a smaller surface so leaving it still
            // delivers events inside the visible test window.
            dock.anchors.fill = null
            dock.width = stage.width / 2
            dock.height = stage.height / 2
            dock.x = stage.width / 4
            dock.y = stage.height / 4
            let item = items(dock)[0]
            let settledCenter = null
            let settledSince = 0
            tryVerify(() => {
                let c = centerOf(item)
                let now = Date.now()
                let origin = dock.mapToItem(stage, 0, 0)
                let inside = c.x > origin.x && c.x < origin.x + dock.width
                    && c.y > origin.y && c.y < origin.y + dock.height
                if (settledCenter
                    && Math.abs(c.x - settledCenter.x) < 0.1
                    && Math.abs(c.y - settledCenter.y) < 0.1) {
                    settledSince = settledSince || now
                } else {
                    settledCenter = c
                    settledSince = now
                }
                return inside && now - settledSince >= 250
            }, T.hangLimit, "icon did not settle inside the test dock surface")

            let from = hoverItem(item)
            mousePress(stage, from.x, from.y, Qt.LeftButton)
            let delta = 20
            tryVerify(() => {
                mouseMove(stage, from.x + delta, from.y, -1, Qt.LeftButton)
                delta = delta === 20 ? 21 : 20
                return item.isDragSource
            }, T.hangLimit, "drag source visual feedback never appeared")

            let origin = dock.mapToItem(stage, 0, 0)
            let outside = dock.mapToItem(stage, -DockSettings.iconSize, dock.height / 2)
            verify(outside.x < origin.x)
            verify(outside.x >= 0 && outside.x < stage.width
                && outside.y >= 0 && outside.y < stage.height)
            mouseMove(stage, outside.x, outside.y, -1, Qt.LeftButton)
            compare(dock._dragActive, true, "leaving the dock ended the drag")
            verify(!PreviewController.visible)
            verify(!dockTooltip(dock).visible)

            // The same held-button sequence returns to the icon and releases.
            // It is still a drag, not a fresh explicit-preview click.
            let reentry = centerOf(item)
            mouseMove(stage, reentry.x, reentry.y, -1, Qt.LeftButton)
            mouseRelease(stage, reentry.x, reentry.y, Qt.LeftButton)
            tryCompare(item, "isDragSource", false, T.hangLimit)
            compare(PreviewController.visible, false)
            verify(!dockTooltip(dock).visible)

            // A new normal click must still open the group's explicit preview.
            let fresh = centerOf(item)
            mouseClick(stage, fresh.x, fresh.y, Qt.LeftButton)
            tryCompare(PreviewController, "visible", true, T.hangLimit)
            compare(PreviewController.parentIndex, 0)
            verify(!dockTooltip(dock).visible)
        }

        // --- Launch feedback ---

        function test_launchSignalBouncesRunningApp() {
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let its = items(dock)
            DockActions.taskLaunching(1)
            verify(its[1].launching)
            verify(!its[0].launching)
            compare(its[1].accessibleDescription, "Starting")
            // No startup task arrives (TasksModel filters them for apps with a
            // window): the feedback outlives the 500 ms handoff bridge...
            wait(800)
            verify(its[1].launching)
            // ...and ends when the new window joins the group.
            DockModel.tasksModel.setTaskData(1, "ChildCount", 2)
            tryCompare(its[1], "launching", false)
        }

        function test_launchSignalOnActiveAppEndsWithoutNewWindow() {
            addTasks(["A"], { IsActive: true })
            let dock = makeDock(1)
            let item = items(dock)[0]
            DockActions.taskLaunching(0)
            verify(item.launching)
            // A single-instance app ignoring the request opens no window: the
            // no-op detection ends the feedback after the launch feedback timeout.
            wait(3000)
            verify(item.launching)
            // Long before the safety net for a window that never comes (30 s).
            tryCompare(item, "launching", false, 5000)
        }

        function test_launchSignalBouncesLauncherUntilItsWindowMaps() {
            // A pinned launcher with no startup task (a plain KWin session never
            // reports one): the click alone must drive the feedback, past the
            // 500 ms startup handoff, until the launcher row gives way to the app.
            DockModel.tasksModel.addTask({ display: "Launcher", IsWindow: false, IsLauncher: true })
            let item = items(makeDock(1))[0]
            DockActions.taskLaunching(0)
            verify(item.launching)
            compare(item.accessibleDescription, "Pinned, Starting")
            wait(1000)
            verify(item.launching, "launch feedback dropped before the app's window mapped")
        }

        function test_startupNotificationDrivesLaunchState() {
            addTasks(["A"])
            let item = items(makeDock(1))[0]
            DockModel.tasksModel.setTaskData(0, "IsStartup", true)
            tryCompare(item, "launching", true)
            // A new window appearing ends the launch state.
            DockModel.tasksModel.setTaskData(0, "IsStartup", false)
            DockModel.tasksModel.setTaskData(0, "ChildCount", 2)
            tryCompare(item, "launching", false)
        }

        // --- Keyboard navigation ---

        function test_keyboardMenus_data() {
            return [
                { tag: "populated", count: 2 },
                { tag: "empty", count: 0 },
            ]
        }

        function test_keyboardMenus(data) {
            if (data.count) addTasks(["A", "B"])
            let dock = makeDock(data.count)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_F10, Qt.ShiftModifier)
            compare(DockContextMenu.callsTo("showForDock").length, 1)
            compare(DockContextMenu.callsTo("showForTask").length, 0)
            keyClick(Qt.Key_Menu, Qt.ShiftModifier)
            compare(DockContextMenu.callsTo("showForDock").length, 2)
            keyClick(Qt.Key_Menu)
            if (data.count) {
                compare(DockContextMenu.callsTo("showForTask").length, 1)
                compare(DockContextMenu.callsTo("showForTask")[0].args[0], 0)
                compare(DockContextMenu.callsTo("showForDock").length, 2)
            } else {
                compare(DockContextMenu.callsTo("showForDock").length, 3)
            }
        }

        function test_keyboardNavigationMovesFocusAndReturnEndsNavigation() {
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            dock.startKeyboardNavigation()
            compare(dock.hoveredIndex, 0)
            verify(its[0].isKeyboardFocused)
            tryCompare(its[0], "currentScale", DockSettings.maxZoomFactor)
            keyClick(Qt.Key_Right)
            tryCompare(dock, "hoveredIndex", 1)
            verify(its[1].isKeyboardFocused && !its[0].isKeyboardFocused)
            keyClick(Qt.Key_Right)
            keyClick(Qt.Key_Right) // clamps at the last item
            tryCompare(dock, "hoveredIndex", 2)
            keyClick(Qt.Key_Left)
            tryCompare(dock, "hoveredIndex", 1)
            keyClick(Qt.Key_Return)
            compare(dock.keyboardNavigating, false)
            compare(dock.hoveredIndex, -1)
            for (let it of its) tryCompare(it, "currentScale", 1.0)
        }

        function test_keyboardEscapeEndsNavigation() {
            addTasks(["A", "B"])
            let dock = makeDock(2)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right)
            tryCompare(dock, "hoveredIndex", 1)
            keyClick(Qt.Key_Escape)
            tryCompare(dock, "keyboardNavigating", false)
            compare(DockVisibility.keyboardActive, false)
        }

        function test_pointerMotionOffDockEndsKeyboardNavigation() {
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let its = items(dock)
            dock.startKeyboardNavigation()
            DockVisibility.setKeyboardActive(true)
            PreviewController.startPreviewKeyboardNav()
            verify(its[0].isKeyboardFocused)
            DockVisibility.pointerMovedDuringKeyboardNavigation()
            compare(dock.keyboardNavigating, false)
            compare(dock.hoveredIndex, -1)
            verify(!its[0].isKeyboardFocused)
            compare(DockVisibility.keyboardActive, false)
            compare(PreviewController.previewKeyboardActive, false)
            // Keys no longer navigate.
            keyClick(Qt.Key_Right)
            compare(dock.hoveredIndex, -1)
            for (let it of its) tryCompare(it, "currentScale", 1.0)
        }

        function test_keyboardVerticalDockUsesUpDown() {
            DockView.edge = 3
            addTasks(["A", "B"])
            let dock = makeDock(2)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Right) // not a navigation key on a vertical dock
            compare(dock.hoveredIndex, 0)
            keyClick(Qt.Key_Down)
            tryCompare(dock, "hoveredIndex", 1)
        }

        function test_keyboardOpensPreviewForWindows() {
            addTasks(["A"])
            DockModel.tasksModel.addTask({ display: "Launcher", IsWindow: false })
            let dock = makeDock(2)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Up) // bottom dock: Up opens the preview
            tryCompare(PreviewController, "visible", true)
            compare(PreviewController.parentIndex, 0)
            compare(PreviewController.previewKeyboardActive, true)
            keyClick(Qt.Key_Escape) // back to dock navigation, preview stays
            compare(PreviewController.previewKeyboardActive, false)
            compare(dock.keyboardNavigating, true)
            PreviewController.hidePreview()
            keyClick(Qt.Key_Right)
            tryCompare(dock, "hoveredIndex", 1)
            keyClick(Qt.Key_Up) // launcher: nothing to preview
            verify(!PreviewController.visible)
        }

        // --- Drag reorder and drop helpers ---

        function test_computeDropIndexPicksNearestIcon() {
            addTasks(["A", "B", "C", "D"])
            let dock = makeDock(4)
            let its = items(dock)
            for (let i = 0; i < its.length; i++) {
                let cx = its[i].mapToItem(dock, its[i].width / 2, 0).x
                compare(dock.computeDropIndex(cx), i)
                compare(dock.computeDropIndex(cx + its[i].width * 0.4), i)
            }
            compare(dock.computeDropIndex(-1000), 0)
            compare(dock.computeDropIndex(100000), 3)
        }
        // Trash is an item between the tasks: zones, drag targets and previews
        // must not take it for a task.
        function test_trashItem() {
            DockSettings.separateLaunchers = true
            DockSettings.previewEnabled = true
            addTasks(["A", "B"], { IsLauncher: true, IsWindow: false })
            addTasks(["C", "D"])
            DockModel.pinnedTaskCount = 2
            DockModel.showTrash(1)
            let dock = makeDock(5)
            let its = items(dock)
            compare(its.map(it => it.displayName), ["A", "Trash", "B", "C", "D"])
            compare(dock.taskZoneBoundary, 3)
            verify(its[1].isTrash)
            compare(its[1].accessibleDescription, "Empty")
            DockModel.trash.empty = false
            compare(its[1].accessibleDescription, "Contains items")

            const rest = its.map(it => it.mapToItem(dock, it.width / 2, 0).x)
            const at = i => rest[i]
            // A pinned task may cross Trash in its zone, a running one may not.
            dock._dragItem = its[0]
            compare(dock.computeDropIndex(at(1)), 1)
            compare(dock.computeDropIndex(at(4)), 2)
            dock._dragItem = its[4]
            compare(dock.computeDropIndex(at(1)), 3)
            // Trash itself goes anywhere.
            dock._dragItem = its[1]
            compare(dock.computeDropIndex(at(4)), 4)
            dock._dragItem = null

            hoverItem(its[1])
            tryCompare(dock, "hoveredName", "Trash")
            tryVerify(() => dockTooltip(dock).visible)
            compare(PreviewController.callsTo("showPreview").length, 0)
        }

        function test_tooltipHidesWhenRowsDisappearUnderIt() {
            addTasks(["A", "B"], { IsWindow: false })
            let dock = makeDock(2)
            hoverItem(items(dock)[1])
            tryVerify(() => dockTooltip(dock).visible)
            DockModel.tasksModel.removeTask(0)
            verify(!dockTooltip(dock).visible)
        }

        function test_trashBoundaryAtTheEnd() {
            DockSettings.separateLaunchers = true
            addTasks(["A", "B"], { IsLauncher: true, IsWindow: false })
            DockModel.pinnedTaskCount = 2
            DockModel.showTrash(2)
            let dock = makeDock(3)
            // No running app: nothing to separate from Trash.
            compare(dock.taskZoneBoundary, -1)
            addTasks(["C"])
            DockModel.showTrash(3)
            tryCompare(dock, "taskZoneBoundary", 2)
        }

        function ghostOf(dock) {
            return T.findFirst(dock, o => o.objectName === "dragGhostInDock")
        }

        // Press an item and move just past the drag distance, without holding.
        function pickUp(dock, item) {
            let c = centerOf(item)
            let from = Qt.point(Math.round(c.x), Math.round(c.y))
            mouseMove(stage, from.x, from.y)
            tryCompare(dock, "hoveredIndex", item.index)
            mousePress(stage, from.x, from.y, Qt.LeftButton)
            let distance = Application.styleHints.startDragDistance
            mouseMove(stage, from.x + (DockView.isVertical ? 0 : distance),
                      from.y + (DockView.isVertical ? distance : 0), -1, Qt.LeftButton)
            compare(item.isDragSource, true, "moving the pressed icon did not pick it up")
            return from
        }

        function test_dragOpensGapInOwnSection_data() { return dockEdges() }
        function test_dragOpensGapInOwnSection(data) {
            DockView.edge = data.edge
            DockSettings.iconSize = 32
            DockSettings.iconSpacing = 7
            DockSettings.maxZoomFactor = 1
            DockSettings.separateLaunchers = true
            DockSettings.previewEnabled = false
            addSeparatedTasks()
            let dock = makeDock(4)
            let its = items(dock)
            tryCompare(its[2], "restOffset", dock.taskZoneGap)
            let rest = its.map(it => primaryNear(drawnBounds(it)))
            // Over the last pinned app, the gap stays in the running section.
            for (let c of [{ from: 2, over: 3, gap: 3 }, { from: 3, over: 1, gap: 2 }]) {
                mouseMove(stage, stage.width / 2, stage.height / 2)
                tryCompare(dock, "hoveredIndex", -1)
                let to = centerOf(its[c.over])
                pickUp(dock, its[c.from])
                mouseMove(stage, to.x, to.y, -1, Qt.LeftButton)

                let neighbour = its[c.gap]
                tryVerify(() => Math.abs(primaryNear(drawnBounds(neighbour)) - rest[c.from]) < 1e-6, T.hangLimit,
                          "the neighbour did not make room")
                for (let i of [0, 1])
                    fuzzyCompare(primaryNear(drawnBounds(its[i])), rest[i], 1e-6)

                // The icon follows the pointer where it was grabbed.
                let ghost = ghostOf(dock)
                compare(ghost.visible, true)
                tryVerify(() => {
                    let g = drawnBounds(ghost)
                    let along = DockView.isVertical ? to.y : to.x
                    return Math.abs(primaryNear(g) + primaryExtent(g) / 2 - along) <= 1
                }, T.hangLimit, "the icon does not follow the pointer")

                dock.forceActiveFocus()
                keyClick(Qt.Key_Escape)
                tryVerify(() => its.every((it, i) => Math.abs(primaryNear(drawnBounds(it)) - rest[i]) < 1e-6),
                          T.hangLimit, "the gap did not close after Escape")
                tryCompare(its[c.from], "isDragSource", false)
                tryCompare(ghost, "visible", false)
                mouseRelease(stage, to.x, to.y, Qt.LeftButton)
                compare(DockActions.callsTo("moveTask").length, 0)
            }
        }

        function test_dropMovesTaskToGap() {
            DockSettings.previewEnabled = false
            addTasks(["A", "B", "C", "D"])
            let dock = makeDock(4)
            let its = items(dock)
            let to = centerOf(its[2])
            pickUp(dock, its[0])
            mouseMove(stage, to.x, to.y, -1, Qt.LeftButton)
            mouseRelease(stage, to.x, to.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").map(c => c.args), [[0, 2]])
            compare(DockActions.callsTo("activate").length, 0)
            compare(DockVisibility.dragActive, false)
        }

        function test_dragOutRemovesOnlyAfterPause_data() {
            return [
                { tag: "let go at once", pause: false, running: false, removed: 0 },
                { tag: "pinned", pause: true, running: false, removed: 1 },
                { tag: "pinned and running", pause: true, running: true, removed: 1 },
                { tag: "quits while flying back", pause: true, running: true, quits: true, removed: 1 },
            ]
        }
        function test_dragOutRemovesOnlyAfterPause(data) {
            DockSettings.iconSize = 32
            DockSettings.previewEnabled = false
            for (let name of ["A", "B", "C"])
                addTasks([name], { IsLauncher: true, IsWindow: data.running, LauncherUrl: "applications:" + name })
            let dock = makeDock(3)
            let its = items(dock)
            let from = pickUp(dock, its[1])
            mouseMove(stage, from.x, 20, -1, Qt.LeftButton)
            compare(DockActions.callsTo("removeLauncher").length, 0)
            if (data.pause) {
                let label = T.findFirst(ghostOf(dock), o => o.objectName === "dragRemoveLabel")
                tryCompare(label, "visible", true, T.hangLimit)
                compare(DockActions.callsTo("removeLauncher").length, 0)
            }
            mouseRelease(stage, from.x, 20, Qt.LeftButton)
            if (data.quits) {
                compare(DockActions.callsTo("removeLauncher").length, 0)
                DockModel.tasksModel.removeTask(1)
            }
            tryVerify(() => !ghostOf(dock).visible, T.hangLimit)
            compare(DockActions.callsTo("removeLauncher").map(c => String(c.args[0])),
                    data.removed ? ["applications:B"] : [])
            if (!data.quits) tryCompare(its[1], "isDragSource", false)
        }

        // A closed app stands among the tasks: it goes to any of them, tasks
        // go past it, and off the dock it is removed.
        function test_closedAppIsDraggedAmongTasks() {
            DockSettings.separateLaunchers = true
            DockSettings.previewEnabled = false
            DockSettings.maxZoomFactor = 1
            addTasks(["A"], { IsLauncher: true, IsWindow: false })
            addTasks(["B"])
            DockModel.tasksModel.addTask({ display: "R", IsWindow: false, ExtraKind: "recent", CanReorder: true })
            addTasks(["C"])
            DockModel.tasksModel.addTask({ display: "x", IsWindow: false, ExtraKind: "other" })
            DockModel.pinnedTaskCount = 1
            const dock = makeDock(5)
            const its = items(dock)
            const at = i => its[i].mapToItem(dock, its[i].width / 2, 0).x
            dock._dragItem = its[2]
            for (const i of [0, 1, 3]) compare(dock.computeDropIndex(at(i)), i)
            compare(dock.computeDropIndex(at(4)), 3)
            dock._dragItem = its[1]
            compare(dock.computeDropIndex(at(2)), 2)
            compare(dock.computeDropIndex(at(4)), 3)
            compare(dock.computeDropIndex(at(0)), 1)
            dock._dragItem = null

            const from = pickUp(dock, its[2])
            mouseMove(stage, from.x, 20, -1, Qt.LeftButton)
            const label = T.findFirst(ghostOf(dock), o => o.objectName === "dragRemoveLabel")
            tryCompare(label, "visible", true, T.hangLimit)
            mouseRelease(stage, from.x, 20, Qt.LeftButton)
            compare(DockActions.callsTo("removeItem").map(c => c.args[0]), [2])
            compare(DockActions.callsTo("removeLauncher").length, 0)
        }

        function test_heldPressOpensMenu() {
            DockSettings.previewEnabled = false
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let c = hoverItem(items(dock)[1])
            tryCompare(dock, "hoveredIndex", 1)
            mousePress(stage, c.x, c.y, Qt.LeftButton)
            tryVerify(() => DockContextMenu.callsTo("showForTask").length === 1,
                      T.hangLimit)
            compare(DockContextMenu.callsTo("showForTask")[0].args, [1])
            mouseRelease(stage, c.x, c.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, 0)
            // The next press is a fresh click.
            mouseClick(stage, c.x, c.y, Qt.LeftButton)
            compare(DockActions.callsTo("activate").length, 1)
        }

        // Drags @p item onto @p onto without letting go. Returns the pointer.
        function startDrag(dock, item, onto) {
            let to = centerOf(onto)
            pickUp(dock, item)
            mouseMove(stage, to.x, to.y, -1, Qt.LeftButton)
            return to
        }

        // Trash can change sides: the separator makes way like the icons do.
        function test_trashDragMovesSeparator_data() {
            return [
                { tag: "to the running apps", trash: 1, over: 3, before: "B", after: "C", gapBefore: false },
                { tag: "to the pinned apps", trash: 4, over: 2, before: "B", after: "C", gapBefore: true },
            ]
        }
        function test_trashDragMovesSeparator(data) {
            DockSettings.separateLaunchers = true
            DockSettings.previewEnabled = false
            DockSettings.maxZoomFactor = 1
            addTasks(["A", "B"], { IsLauncher: true, IsWindow: false })
            addTasks(["C", "D"])
            DockModel.pinnedTaskCount = 2
            DockModel.showTrash(data.trash)
            let dock = makeDock(5)
            let its = items(dock)
            let to = startDrag(dock, its[data.trash], its[data.over])
            let separator = T.findFirst(dock, o => o.objectName === "taskZonesSeparator")
            let bounds = name => drawnBounds(its.find(it => it.displayName === name), dock)
            tryVerify(() => {
                let line = drawnBounds(separator, dock)
                let left = bounds(data.before).x + DockSettings.iconSize
                    + (data.gapBefore ? DockSettings.iconSize : 0)
                return line.x >= left && line.x + line.width <= bounds(data.after).x
            }, T.hangLimit, "the separator is not between the sections")
            mouseRelease(stage, to.x, to.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").map(c => c.args), [[data.trash, data.over]])
        }

        function setUpDrag() {
            DockSettings.previewEnabled = false
            DockSettings.maxZoomFactor = 1
            addTasks(["A", "B", "C", "D"], { IsLauncher: true, IsWindow: false })
            return makeDock(4)
        }

        function test_dragFollowsItsItem() {
            let dock = setUpDrag()
            let its = items(dock)
            startDrag(dock, its[1], its[3])
            compare(DockModel.rowHolds, 1)
            DockModel.tasksModel.removeTask(0)
            verify(its[1].isDragSource)
            // The layout moved with the row that went away.
            tryVerify(() => items(dock).length === 3)
            let to = centerOf(its[3])
            mouseMove(stage, to.x, to.y, -1, Qt.LeftButton)
            mouseRelease(stage, to.x, to.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").map(c => c.args), [[0, 2]])
            compare(DockModel.rowHolds, 0)
        }

        function test_dragEndsWithItsItem_data() {
            return [{ tag: "released", out: false }, { tag: "dragged out", out: true }]
        }
        function test_dragEndsWithItsItem(data) {
            let dock = setUpDrag()
            let its = items(dock)
            let to = startDrag(dock, its[1], its[3])
            DockModel.tasksModel.removeTask(1)
            compare(dock._dragActive, false)
            compare(DockModel.rowHolds, 0)
            compare(DockVisibility.dragActive, false)
            if (data.out) dock._pointerLeft()
            mouseRelease(stage, to.x, to.y, Qt.LeftButton)
            compare(DockActions.calls, [], "the release acted on another app")
        }

        // A repair that waited for the drop moves rows before the drop counts.
        function test_dropCountsAfterWaitingRepair() {
            let dock = setUpDrag()
            let its = items(dock)
            let to = startDrag(dock, its[1], its[3])
            DockModel.onSettle = () => DockModel.tasksModel.removeTask(0)
            mouseRelease(stage, to.x, to.y, Qt.LeftButton)
            compare(DockActions.callsTo("moveTask").map(c => c.args), [[0, 2]])
        }

        function test_isDesktopFileUrl_data() {
            return [
                { tag: "file-desktop", url: "file:///usr/share/applications/org.kde.kate.desktop", expect: true },
                { tag: "applications-scheme", url: "applications:org.kde.dolphin.desktop", expect: true },
                { tag: "plain-file", url: "file:///home/user/notes.txt", expect: false },
                { tag: "web", url: "https://kde.org", expect: false },
            ]
        }

        function test_isDesktopFileUrl(data) {
            addTasks(["A"])
            let dock = makeDock(1)
            compare(dock.isDesktopFileUrl(data.url), data.expect)
        }

        function test_escapeCancelsDragVisualFeedback() {
            DockSettings.previewEnabled = false
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            let from = centerOf(its[0])
            let to = centerOf(its[2])
            mouseMove(stage, from.x, from.y)
            tryCompare(dock, "hoveredIndex", 0)
            mousePress(stage, from.x, from.y, Qt.LeftButton)
            let delta = 20
            tryVerify(() => {
                mouseMove(stage, from.x + delta, from.y, -1, Qt.LeftButton)
                delta = delta === 20 ? 21 : 20
                return its[0].isDragSource
            }, T.hangLimit, "drag source visual feedback never appeared")
            mouseMove(stage, to.x, to.y, -1, Qt.LeftButton)
            dock.forceActiveFocus()
            keyClick(Qt.Key_Escape)
            tryCompare(its[0], "isDragSource", false, T.hangLimit)
            compare(DockVisibility.dragActive, false)
            compare(DockVisibility.interacting, false)
            // Moving with the button still held must not restart visual drag.
            mouseMove(stage, centerOf(its[1]).x, to.y, -1, Qt.LeftButton)
            verify(!its[0].isDragSource)
            mouseRelease(stage, centerOf(its[1]).x, to.y, Qt.LeftButton)
            verify(!PreviewController.visible)
        }

        // Samples dockPanel.zoomAmount on Qt's shared animation clock, not
        // after a wall-clock sleep: a linear reference animation started in the
        // same turn as the zoom transition reports the timeline fraction each
        // frame (same pattern as tst_dockitem_zoom.qml's durationProbeComponent).
        Component {
            id: zoomProbeComponent
            Item {
                id: probe
                property var targetPanel
                property int duration: 0
                property real progress: 0.0
                property var samples: []
                property bool finished: false
                function start(ms) {
                    finished = false
                    samples = []
                    duration = ms
                    reference.start()
                }
                onProgressChanged: {
                    if (progress <= 0.0 || progress >= 1.0) return
                    // Let both animations update before observing the panel.
                    Qt.callLater(function() {
                        if (probe.progress > 0.0 && probe.progress < 1.0)
                            probe.samples.push({
                                progress: probe.progress,
                                amount: probe.targetPanel.zoomAmount,
                            })
                    })
                }
                NumberAnimation {
                    id: reference
                    target: probe
                    property: "progress"
                    from: 0.0
                    to: 1.0
                    duration: probe.duration
                    onFinished: probe.finished = true
                }
            }
        }
        function test_launcherUnreadNotificationDoesNotOpenPreviewOnHoverOrKeyboard() {
            DockSettings.previewEnabled = true
            DockSettings.previewHoverDelay = 10
            DockModel.tasksModel.addTask({
                display: "Chat", AppId: "org.example.Chat",
                IsWindow: false, IsLauncher: true
            })
            NotificationTracker.setUnread("org.example.Chat", 2)
            let dock = makeDock(1)
            hoverItem(items(dock)[0])
            wait(50)
            compare(PreviewController.visible, false)
            dock.startKeyboardNavigation()
            keyClick(Qt.Key_Up)
            compare(PreviewController.visible, false)
            compare(PreviewController.previewKeyboardActive, false)
        }

        // --- App menu button ---

        function menuButton(dock) {
            return dock.appMenuButton
        }

        function menuPositions() {
            let rows = []
            for (let edge of dockEdges()) {
                rows.push({ tag: edge.tag + "-start", edge: edge.edge, position: 0 })
                rows.push({ tag: edge.tag + "-end", edge: edge.edge, position: 1 })
            }
            return rows
        }

        function test_appMenuButtonIsOffByDefault() {
            addTasks(["A"])
            compare(menuButton(makeDock(1)), null)
        }

        function test_appMenuButtonTakesOneSlot_data() { return menuPositions() }
        function test_appMenuButtonTakesOneSlot(data) {
            DockView.edge = data.edge
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = data.position
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let its = items(dock)
            let pitch = DockSettings.iconSize + DockSettings.iconSpacing
            let near = primaryNear(drawnBounds(menuButton(dock)))
            let first = primaryNear(drawnBounds(its[0]))
            fuzzyCompare(near - first, data.position === 0 ? -pitch : 2 * pitch, 1e-6)
            compare(primaryNear(drawnBounds(its[1])) - first, pitch)
            // Task indices do not count the button.
            compare(its.map(i => i.index), [0, 1])
        }

        function test_appMenuButtonZoomsWithItsNeighbours_data() { return menuPositions() }
        function test_appMenuButtonZoomsWithItsNeighbours(data) {
            DockView.edge = data.edge
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = data.position
            DockSettings.zoomAnimationPreset = 3 // Instant
            root.height = 800 // room to grow on vertical docks
            addSeparatedTasks()
            DockSettings.separateLaunchers = true
            let dock = makeDock(4)
            let its = items(dock)
            let button = menuButton(dock)
            let entries = data.position === 0 ? [button].concat(its) : its.concat([button])
            hoverItem(button)
            tryCompare(dock, "appMenuHovered", true)
            compare(dock.hoveredIndex, -1)
            tryVerify(() => button.currentScale > 1.5)
            // The magnified entries still touch at the normal spacing, except
            // around the pinned/running separator.
            for (let i = 0; i + 1 < entries.length; ++i) {
                let a = drawnBounds(entries[i]), b = drawnBounds(entries[i + 1])
                let gap = primaryNear(b) - primaryNear(a) - primaryExtent(a)
                let separated = entries[i] === its[1]
                fuzzyCompare(gap, DockSettings.iconSpacing + (separated ? dock.taskZoneGap : 0), 0.01)
            }
            // The far tasks keep their own scales.
            verify(its[data.position === 0 ? 3 : 0].currentScale < its[data.position === 0 ? 0 : 3].currentScale)
        }

        function test_appMenuButtonClickTogglesMenuOnly() {
            DockSettings.appMenuEnabled = true
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let c = hoverItem(menuButton(dock))
            mouseClick(stage, c.x, c.y)
            compare(AppMenu.callsTo("toggle").length, 1)
            // The menu opens at the button's rest centre, whatever the zoom.
            fuzzyCompare(AppMenu.callsTo("toggle")[0].args[0], c.x, 1e-6)
            compare(DockActions.calls.length, 0)
            for (let it of items(dock)) tryCompare(it, "currentScale", 1.0)

            mouseClick(stage, c.x, c.y)
            compare(AppMenu.open, false)
            mouseClick(stage, c.x, c.y, Qt.MiddleButton)
            compare(DockActions.calls.length, 0)
            mouseClick(stage, c.x, c.y, Qt.RightButton)
            compare(DockContextMenu.callsTo("showForDock").length, 1)
            compare(DockContextMenu.callsTo("showForTask").length, 0)
        }

        function test_appMenuClosesWhenTheDockIsPressed_data() {
            return [
                { tag: "task", button: Qt.LeftButton, onTask: true },
                { tag: "button-right", button: Qt.RightButton, onTask: false },
            ]
        }
        function test_appMenuClosesWhenTheDockIsPressed(data) {
            DockSettings.appMenuEnabled = true
            addTasks(["A", "B"])
            let dock = makeDock(2)
            AppMenu.open = true
            let c = hoverItem(data.onTask ? items(dock)[1] : menuButton(dock))
            mouseClick(stage, c.x, c.y, data.button)
            compare(AppMenu.open, false)
            compare(DockActions.callsTo("activate").map(call => call.args[0]), data.onTask ? [1] : [])
        }

        function test_appMenuButtonPressNeverReachesATask_data() {
            return [
                { tag: "opening-quick", open: false, hold: 0 },
                { tag: "opening-held", open: false, hold: 400 },
                { tag: "dismissing-quick", open: true, hold: 0 },
                { tag: "dismissing-held", open: true, hold: 400 },
            ]
        }
        // Slid onto a task before the release, the press still was the button's.
        function test_appMenuButtonPressNeverReachesATask(data) {
            DockSettings.appMenuEnabled = true
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let task = centerOf(items(dock)[0])
            let c = hoverItem(menuButton(dock))
            AppMenu.open = data.open
            mousePress(stage, c.x, c.y)
            compare(AppMenu.open, !data.open)
            mouseMove(stage, task.x, task.y)
            wait(data.hold) // the drag hold time is 300 ms
            mouseMove(stage, task.x + 30, task.y)
            mouseMove(stage, task.x, task.y)
            mouseRelease(stage, task.x, task.y)
            compare(DockActions.calls.length, 0)
            compare(AppMenu.open, !data.open)

            // Only that press: the next click is the task's again.
            AppMenu.open = false
            mouseMove(stage, task.x, task.y)
            mouseClick(stage, task.x, task.y)
            compare(DockActions.callsTo("activate").map(call => call.args[0]), [0])
        }

        // The open menu may belong to the dock of another output.
        function test_dockPressClosesAnotherDocksMenu() {
            addTasks(["A"])
            let dock = makeDock(1)
            let c = hoverItem(items(dock)[0])
            mouseClick(stage, c.x, c.y)
            compare(AppMenu.callsTo("closeAny").length, 1)
        }

        function test_appMenuButtonShowsTooltip() {
            DockSettings.appMenuEnabled = true
            addTasks(["A"])
            let dock = makeDock(1)
            hoverItem(menuButton(dock))
            tryCompare(dockTooltip(dock), "visible", true)
            compare(dock.hoveredName, menuButton(dock).displayName)
            hoverItem(items(dock)[0])
            tryCompare(dock, "hoveredIndex", 0)
            compare(dock.appMenuHovered, false)
        }

        // The preview retry is for tasks: on the button it would poll forever.
        function test_appMenuButtonTooltipDoesNotPoll() {
            DockSettings.appMenuEnabled = true
            addTasks(["A"])
            let dock = makeDock(1)
            let polling = () => Array.from(dock.resources).filter(o => o.repeat === true && o.running)
            hoverItem(menuButton(dock))
            tryCompare(dockTooltip(dock), "visible", true)
            compare(polling().length, 0)
        }

        function test_appMenuButtonLeavesItsSlotToTheTaskSlidingAway() {
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = 1
            addTasks(["A", "B"])
            let dock = makeDock(2)
            wait(0) // animations are on from the next turn
            let first = centerOf(items(dock)[0])
            DockSettings.appMenuPosition = 0
            verify(menuButton(dock).appearing)
            mouseMove(stage, first.x, first.y)
            mouseClick(stage, first.x, first.y)
            compare(AppMenu.callsTo("toggle").length, 0)
            compare(DockActions.callsTo("activate").map(call => call.args[0]), [0])

            // Then the slot is the button's.
            tryCompare(menuButton(dock), "appearing", false)
            mouseMove(stage, first.x + 1, first.y)
            tryCompare(dock, "appMenuHovered", true)
            mouseClick(stage, first.x + 1, first.y)
            compare(AppMenu.callsTo("toggle").length, 1)
        }

        function test_appMenuButtonIsNoDragSource() {
            DockSettings.appMenuEnabled = true
            addTasks(["A", "B"])
            let dock = makeDock(2)
            let c = hoverItem(menuButton(dock))
            mousePress(stage, c.x, c.y)
            wait(400) // past the drag hold delay
            mouseMove(stage, c.x + 60, c.y)
            compare(dock._dragActive, false)
            mouseRelease(stage, c.x + 60, c.y)
            compare(DockActions.callsTo("moveTask").length, 0)
        }

        function test_appMenuButtonByKeyboard_data() {
            return [
                { tag: "start", position: 0, towards: Qt.Key_Left, back: Qt.Key_Right, task: 0 },
                { tag: "end", position: 1, towards: Qt.Key_Right, back: Qt.Key_Left, task: 1 },
            ]
        }
        function test_appMenuButtonByKeyboard(data) {
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = data.position
            addTasks(["A", "B"])
            let dock = makeDock(2)
            dock.startKeyboardNavigation()
            compare(dock.hoveredIndex, 0) // starts on the first task as ever
            for (let i = 0; i < 3; ++i) keyClick(data.towards) // clamps
            compare(dock.hoveredIndex, -1)
            verify(menuButton(dock).isKeyboardFocused)
            keyClick(data.back)
            compare(dock.hoveredIndex, data.task)
            keyClick(data.towards)
            keyClick(Qt.Key_Return)
            compare(AppMenu.open, true)
            compare(dock.keyboardNavigating, false)
            compare(DockActions.calls.length, 0)
        }

        // TasksModel replaces rows (startup task by window) at any time.
        function test_keyboardSelectionSurvivesAReplacedRow() {
            DockSettings.appMenuEnabled = true
            const url = "applications:a.desktop"
            addTasks(["A"], { IsWindow: false, IsStartup: true, LauncherUrl: url })
            let dock = makeDock(1)
            dock.startKeyboardNavigation()
            compare(dock.hoveredItem, items(dock)[0])
            DockModel.tasksModel.removeTask(0)
            addTasks(["A"], { LauncherUrl: url })
            tryVerify(() => items(dock).length === 1)
            verify(items(dock)[0].isKeyboardFocused)
            compare(dock.hoveredItem, items(dock)[0])
            keyClick(Qt.Key_Left)
            verify(menuButton(dock).isKeyboardFocused)
        }

        function test_appMenuButtonReachableOnEmptyDock() {
            DockSettings.appMenuEnabled = true
            let dock = makeDock(0)
            dock.startKeyboardNavigation()
            verify(menuButton(dock).isKeyboardFocused)
            keyClick(Qt.Key_Return)
            compare(AppMenu.open, true)
        }

        // Trash has an item index, the button has none: with both in the dock
        // neither may shift the other's slot, zoom, selection or drag target.
        function test_appMenuButtonBesideTrash_data() {
            let rows = []
            for (let row of menuPositions())
                for (let trash of [0, 1, 4])
                    rows.push(Object.assign({}, row, { tag: row.tag + "-trash" + trash, trash: trash }))
            return rows
        }
        function test_appMenuButtonBesideTrash(data) {
            DockView.edge = data.edge
            DockSettings.appMenuEnabled = true
            DockSettings.appMenuPosition = data.position
            DockSettings.zoomAnimationPreset = 3 // Instant
            root.height = 800
            addTasks(["A", "B", "C", "D"], { IsWindow: false })
            DockModel.showTrash(data.trash)
            let dock = makeDock(5)
            let its = items(dock)
            let button = menuButton(dock)
            let names = ["A", "B", "C", "D"]
            names.splice(data.trash, 0, "Trash")
            compare(its.map(i => i.displayName), names)
            compare(its.map(i => i.index), [0, 1, 2, 3, 4])

            // Drag targets are item indices; the button is none.
            let centre = item => primaryNear(drawnBounds(item)) + primaryExtent(drawnBounds(item)) / 2
            dock._dragItem = its[data.trash]
            for (let i = 0; i < 5; ++i)
                compare(dock.computeDropIndex(centre(its[i])), i)
            compare(dock.computeDropIndex(centre(button)), data.position === 0 ? 0 : 4)
            dock._dragItem = null

            // Keyboard: every entry once, clamped at the ends.
            let vertical = data.edge > 1
            let back = vertical ? Qt.Key_Up : Qt.Key_Left, on = vertical ? Qt.Key_Down : Qt.Key_Right
            let entries = data.position === 0 ? [button].concat(its) : its.concat([button])
            dock.startKeyboardNavigation()
            for (let i = 0; i < 7; ++i) keyClick(back)
            for (let entry of entries) {
                compare(dock.hoveredItem, entry)
                verify(entry.isKeyboardFocused)
                keyClick(on)
            }
            compare(dock.hoveredItem, entries[5])
            dock.endKeyboardNavigation()

            // Zoom peaks on the hovered entry and keeps the spacing.
            for (let hovered of [its[data.trash], button]) {
                // From outside: the entries stand at rest, where the pointer aims.
                mouseMove(stage, -1, -1)
                tryVerify(() => entries.every(e => e.currentScale === 1))
                hoverItem(hovered)
                tryCompare(dock, "hoveredItem", hovered)
                tryVerify(() => hovered.currentScale > 1.5)
                verify(entries.every(e => e === hovered || e.currentScale < hovered.currentScale))
                for (let i = 0; i + 1 < entries.length; ++i) {
                    let a = drawnBounds(entries[i]), b = drawnBounds(entries[i + 1])
                    fuzzyCompare(primaryNear(b) - primaryNear(a) - primaryExtent(a), DockSettings.iconSpacing, 0.01)
                }
                tryVerify(() => dockTooltip(dock).visible)
                let tip = drawnBounds(dockTooltip(dock))
                fuzzyCompare(primaryNear(tip) + primaryExtent(tip) / 2, centre(hovered), 1)
            }
        }

        function test_appMenuButtonMovesLive() {
            addTasks(["A", "B"])
            let dock = makeDock(2)
            DockSettings.appMenuEnabled = true
            tryVerify(() => menuButton(dock) !== null)
            tryVerify(() => menuButton(dock).x < items(dock)[0].x)
            DockSettings.appMenuPosition = 1
            tryVerify(() => menuButton(dock).x > items(dock)[1].x)
            DockSettings.appMenuEnabled = false
            compare(menuButton(dock), null)
        }

        // --- Icon shadows ---

        function iconShadows(dock) {
            return T.findAll(dock, o => o.lighting !== undefined && o.outline !== undefined)
        }

        function test_iconShadowsExistOnlyForRaisedIcons() {
            DockSettings.appMenuEnabled = true
            addTasks(["A", "B"])
            let dock = makeDock(2)
            compare(iconShadows(dock).length, 0)
            DockSettings.shadowIconElevation = 10
            compare(iconShadows(dock).length, 0) // the lamp is off
            DockSettings.shadowIntensity = 0
            DockSettings.shadowEnabled = true
            compare(iconShadows(dock).length, 0) // nothing to see
            DockSettings.shadowIntensity = 0.3
            // Two apps and the app menu button.
            tryVerify(() => iconShadows(dock).length === 3)
            // All in one place under all icons: none falls on a neighbour.
            let layer = iconShadows(dock)[0].lighting
            verify(iconShadows(dock).every(shadow => shadow.parent.parent === layer))
            verify(layer.parent.z < items(dock)[0].parent.z)
            // The panel can lie flat meanwhile.
            DockSettings.shadowElevation = 0
            compare(iconShadows(dock).length, 3)
            DockSettings.shadowIconElevation = 0
            tryVerify(() => iconShadows(dock).length === 0)
        }

        function test_transparentCastsNoPanelShadow_data() {
            return [{ tag: "no border", border: false }, { tag: "border", border: true }]
        }
        function test_transparentCastsNoPanelShadow(data) {
            addTasks(["A"])
            DockSettings.shadowEnabled = true
            DockSettings.shadowElevation = 4
            DockSettings.shadowIconElevation = 10
            DockSettings.borderEnabled = data.border
            DockView.backgroundStyleType = 2
            let dock = makeDock(1)
            const panelShadow = T.findAll(dock, o => o.panelWidth !== undefined && o.elevation !== undefined)[0]
            tryVerify(() => iconShadows(dock).length === 1)
            const layer = iconShadows(dock)[0].lighting
            verify(panelShadow.visible)
            compare(layer.panelElevation, 4)

            DockView.backgroundStyleType = 1
            verify(!panelShadow.visible)
            // The icon's shadow stays, and lands on the desktop.
            compare(iconShadows(dock).length, 1)
            compare(layer.panelElevation, 0)
            compare(DockSettings.shadowElevation, 4)

            DockView.backgroundStyleType = 2
            verify(panelShadow.visible)
            compare(panelShadow.elevation, 4)
        }

        function test_animationsReachOnlyIconsWithAShadow() {
            addTasks(["A"])
            let dock = makeDock(1)
            let item = items(dock)[0]
            item.opacity = 0.5
            compare(item.shadowOpacity, 1)
            DockSettings.shadowEnabled = true
            DockSettings.shadowIconElevation = 10
            tryVerify(() => iconShadows(dock).length === 1)
            verify(item.shadowOpacity <= 0.5)
        }

        function test_iconShadowsFollowTheZoom_data() { return dockEdges() }
        function test_iconShadowsFollowTheZoom(data) {
            DockView.edge = data.edge
            DockSettings.maxZoomFactor = 3
            DockSettings.shadowEnabled = true
            DockSettings.shadowIconElevation = 10
            addTasks(["A", "B", "C"])
            let dock = makeDock(3)
            let its = items(dock)
            tryVerify(() => iconShadows(dock).length === 3)
            hoverItem(its[1])
            tryVerify(() => its[1].currentScale > 2.9)
            for (let shadow of iconShadows(dock)) {
                // The icon as IconShadowItem places it.
                let x = shadow.origin.x + (shadow.icon.x - shadow.origin.x) * shadow.zoom + (shadow.vertical ? 0 : shadow.shift)
                let y = shadow.origin.y + (shadow.icon.y - shadow.origin.y) * shadow.zoom + (shadow.vertical ? shadow.shift : 0)
                verify(its.some(it => {
                    let centre = it.mapToItem(shadow.parent, it.iconCentre.x, it.iconCentre.y)
                    return Math.abs(centre.x - x) < 0.01 && Math.abs(centre.y - y) < 0.01
                        && Math.abs(it.iconSize * it.currentScale - shadow.icon.z * shadow.zoom) < 0.01
                }), "no icon at " + x + ", " + y)
            }
        }

        function test_aDraggedIconTakesItsShadowAlong() {
            DockSettings.shadowEnabled = true
            DockSettings.shadowIconElevation = 10
            addTasks(["A", "B"], { IsLauncher: true })
            DockModel.pinnedTaskCount = 2
            let dock = makeDock(2)
            let shown = () => iconShadows(dock).filter(shadow => shadow.visible)
            tryVerify(() => shown().length === 2)
            let from = centerOf(items(dock)[0])
            mousePress(stage, from.x, from.y)
            mouseMove(stage, from.x + 15, from.y)
            mouseMove(stage, from.x + 30, from.y)
            let ghost = ghostOf(dock)
            tryVerify(() => ghost.visible)
            // The empty slot casts none, the icon under the pointer does.
            tryVerify(() => shown().length === 2 && shown().some(shadow => {
                let centre = ghost.mapToItem(shadow.parent, ghost.width / 2, ghost.height / 2)
                return Math.abs(centre.x - shadow.icon.x) < 0.01 && Math.abs(centre.y - shadow.icon.y) < 0.01
            }))
            mouseRelease(stage, from.x + 30, from.y)
            tryVerify(() => !ghost.visible)
            compare(iconShadows(dock).length, 2)
        }
    }
}
