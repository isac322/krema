// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."
import "dockapps.js" as DockApps
import "dockitems.js" as DockItems
import "../dividers.js" as Dividers
import "../panelshape.js" as PanelShape

// The dock with the user's pinned apps, for the Dock Items page. Items are
// dragged to their place or off the dock, a click between two zones adds or
// removes the divider there, and pulling at its space sets the margin. Nothing
// is written before a dragged item is let go, so a drag is one change.
//
// A new kind of item needs an entry in `zones` and, unless its place is fixed,
// in places() of dockitems.js.
DesktopStage {
    id: stage

    /// Room at the bottom for the page's hint.
    property real bottomInset: 0

    readonly property var zones: {
        const apps = SettingsWindow.dockApps ?? []
        const urls = DockSettings.pinnedLaunchers
        const item = (kind, app, key, url = "") => ({
            key: kind + ":" + key, kind: kind, icon: app.icon, fallback: app.fallback, name: app.name ?? "", url: url
        })
        const seen = {}
        const pinned = apps.filter(app => app.launcher >= 0).map(app => {
            const url = String(urls[app.launcher] ?? app.launcher)
            seen[url] = (seen[url] ?? 0) + 1 // a config can have the same app twice
            return item("pinned", app, seen[url] > 1 ? url + "\n" + seen[url] : url, url)
        })
        const running = apps.filter(app => app.launcher < 0).map(app => item("running", app, app.icon))
        const recent = DockSettings.showRecentApps
            ? DockApps.recents(apps, DockSettings.recentAppsCount).map((app, index) => item("recent", app, index)) : []
        const player = DockSettings.backgroundPlayers
            ? [item("player", { icon: "applications-multimedia", fallback: "multimedia-player" }, "")] : []
        const result = { lead: [], pinned: pinned, running: running.concat(recent, player),
                         end: DockModel.stacks.items.map(stack => Object.assign(
                             item("stack", { icon: stack.icon, fallback: stack.isFolder ? "folder" : "unknown", name: stack.name }, stack.key), stack,
                             { key: "stack:" + stack.key })) }
        if (DockSettings.showMinimizedWindows) {
            const app = running[0] ?? pinned[0]
            result.end.push(item("window", { icon: app?.icon ?? "org.kde.konsole", fallback: app?.fallback ?? "utilities-terminal" }, ""))
        }
        if (DockSettings.showTrash && SettingsWindow.trashAvailable) {
            const trash = item("trash", { icon: "user-trash", fallback: "user-trash", name: i18n("Trash") }, "")
            if (DockSettings.trashSlot < 0)
                result.end.push(trash)
            else
                pinned.splice(Math.min(DockSettings.trashSlot, pinned.length), 0, trash)
        }
        if (DockSettings.appMenuEnabled) {
            const menu = item("menu", { icon: "applications-all", fallback: "start-here-kde", name: i18n("App menu") }, "")
            result[DockSettings.appMenuPosition === 0 ? "lead" : "end"].push(menu)
        }
        return result
    }
    // As shown: with the dragged item where it would be dropped.
    readonly property var shownZones: !dragged ? zones : dragOutside ? DockItems.without(zones, dragged.key)
        : dragPlace ? DockItems.withItemAt(zones, dragged, dragPlace) : zones

    property var dragged: null
    property var dragPlace: null
    property var _dragPlaces: [] // { place, x: centre of the item there, before scrolling }
    property bool dragOutside: false
    property point dragPoint // centre of the dragged icon
    onZonesChanged: {
        // The item may be gone, or its places are others.
        if (dragged) cancelDrag()
        _syncKeys()
    }
    Component.onCompleted: _syncKeys()

    readonly property bool hasLaunchersDivider: DockSettings.separateLaunchers && layout.dividers.launchers !== null
    readonly property bool hasRestDivider: DockSettings.separateRest && layout.dividers.rest !== null

    readonly property real _side: Kirigami.Units.largeSpacing * 2
    readonly property real _spacing: Math.max(0.05, Math.min(0.5, DockSettings.iconSpacing / DockSettings.iconSize))
    readonly property var _whole: _measured(shownZones, {})
    readonly property var layout: _placed(_whole)

    // A dock with more items than fit is scrolled.
    readonly property real _room: width - 2 * _side
    readonly property real _overflow: Math.max(0, _whole.length - _room)
    readonly property real _offset: Math.min(_scroll, _overflow)
    property real _scroll: 0
    function _scrollBy(distance) {
        _slide(() => { _scroll = Math.max(0, Math.min(_overflow, _offset + distance)) })
    }

    // What is drawn. All parts of the dock take their place and size from here,
    // so that none is ahead of another when items come and go, change places or
    // get smaller. The stage only changes the size of an icon and the start of
    // the panel: that applies at once.
    readonly property var drawn: _progress < 1 ? DockItems.between(_from, _to, _progress) : _to
    readonly property var _target: DockItems.onPanel(layout)
    property var _from: null
    property var _to: _target // replaced on the first change
    property real _progress: 1
    Glide { id: progressGlide; target: stage; property: "_progress"; to: 1 }
    function _settle() {
        progressGlide.stop()
        _progress = 1
    }
    on_TargetChanged: {
        if (_pulled || !_glides) {
            _settle()
        } else if (!DockItems.isSame(_to, _target)) {
            _from = drawn
            _progress = 0
            progressGlide.restart()
        }
        _to = _target
    }

    // The dock moves over the stage as one. What `change` does to its place
    // happens over a moment, by a distance that goes back to 0.
    property real _lag: 0
    Glide { id: lagGlide; target: stage; property: "_lag"; to: 0 }
    function _slide(change) {
        const from = panel.x
        change()
        if (!_glides || panel.x === from) return
        _lag += from - panel.x
        lagGlide.restart()
    }
    /// Scrolls until the stage shows all of what is at `x`, beside its buttons.
    function _reveal(x, extent) {
        const inset = Kirigami.Units.gridUnit * 2
        if (_overflow <= 0) return
        if (x < inset) _scrollBy(x - inset)
        else if (x + extent > width - inset) _scrollBy(x + extent - width + inset)
    }
    function _revealItem(key) {
        if (layout.x[key] !== undefined) _reveal(_side + layout.x[key], layout.size)
    }

    /// While its margin is pulled, a divider keeps its place, { name, line };
    /// the dock is centered again after it.
    property var _pulled: null
    function _holdDivider(name) {
        const space = layout.dividers[name]
        _pulled = { name: name, line: space.x + space.width / 2 }
    }
    function _releaseDivider() {
        if (_pulled) _slide(() => { _pulled = null })
    }

    /// Layout of `zones`, with other margins than set where given.
    function _arranged(zones, margins) {
        return _placed(_measured(zones, margins))
    }
    function _placed(layout) {
        const space = _pulled ? layout.dividers[_pulled.name] : null
        const distance = space ? _pulled.line - space.x - space.width / 2 : -_offset
        return distance !== 0 ? DockItems.shifted(layout, distance) : layout
    }
    function _measured(zones, margins) {
        return DockItems.arrange(zones, {
            launchers: DockSettings.separateLaunchers ? margins.launchers ?? Dividers.launchersMargin(DockSettings) : -1,
            rest: DockSettings.separateRest ? margins.rest ?? Dividers.restMargin(DockSettings) : -1
        }, _room, Kirigami.Units.iconSizes.large, _spacing)
    }

    /// The folder whose options the page shows: the one used last, or else the
    /// first. Null without folders.
    readonly property var folder: {
        const folders = zones.end.filter(item => item.isFolder)
        return folders.find(item => item.key === _folderKey) ?? folders[0] ?? null
    }
    property string _folderKey
    /// Shows a folder that was just added, by its key in FolderStacks.
    function chooseFolder(key) {
        _folderKey = "stack:" + key
        _revealItem(_folderKey)
    }

    // --- Changes ---

    function _write(zones) {
        const before = Array.from(DockSettings.pinnedLaunchers)
        const launchers = DockItems.launchers(zones)
        const slot = DockItems.trashSlot(zones, before, DockSettings.trashSlot)
        if (launchers.join("\n") !== before.join("\n"))
            DockSettings.pinnedLaunchers = launchers
        if (DockSettings.trashSlot !== slot)
            DockSettings.trashSlot = slot
        const stacks = zones.end.filter(item => item.kind === "stack").map(item => item.entry)
        if (stacks.join("\n") !== DockModel.stacks.items.map(item => item.entry).join("\n"))
            DockSettings.dockFolders = stacks
        if (DockSettings.appMenuEnabled) {
            const position = zones.lead.length > 0 ? 0 : 1
            if (DockSettings.appMenuPosition !== position)
                DockSettings.appMenuPosition = position
        }
    }

    function _announce(text) {
        dockRow.Accessible.announce(text, Accessible.Polite)
    }

    function canRemove(item) {
        return item.kind !== "running"
    }

    function remove(item) {
        const removed = item.name.length > 0 ? i18n("Removed %1", item.name) : ""
        switch (item.kind) {
        case "pinned":
        case "stack": // only the item: what it stands for stays on the disk
            _write(DockItems.without(zones, item.key))
            break
        case "trash":
            DockSettings.showTrash = false
            break
        case "menu":
            DockSettings.appMenuEnabled = false
            break
        case "recent":
            DockSettings.showRecentApps = false
            break
        case "player":
            DockSettings.backgroundPlayers = false
            break
        case "window":
            DockSettings.showMinimizedWindows = false
            break
        }
        if (removed.length > 0) _announce(removed)
    }

    /// Whether `item` has a place `steps` places further.
    function canStep(item, steps) {
        const places = DockItems.places(zones, item)
        const place = DockItems.placeOf(zones, item) + steps
        return places.length > 0 && place >= 0 && place < places.length
    }

    function step(item, steps) {
        if (!canStep(item, steps)) return
        const moved = DockItems.withItemAt(zones, item, DockItems.places(zones, item)[DockItems.placeOf(zones, item) + steps])
        _write(moved)
        _revealItem(item.key)
        _announce(i18n("Moved %1 to position %2", item.name, DockItems.items(moved).findIndex(other => other.key === item.key) + 1))
    }

    function _drag(item, point) {
        if (!dragged) {
            // The places are those of the icons at rest.
            _settle()
            lagGlide.stop()
            _lag = 0
            // Nothing but the scrolling changes them before the item is let go.
            _dragPlaces = DockItems.places(zones, item).map(place => {
                const moved = _measured(DockItems.withItemAt(zones, item, place), {})
                return { place: place, x: moved.x[item.key] + moved.size / 2 }
            })
        }
        dragged = item
        dragPoint = point
        const distance = Math.max(panel.y - point.y, point.y - panel.y - panel.height)
        // An app can be dropped at the ends, so it takes more there, as in the
        // dock. The others belong there, so going past an end keeps them. A dock
        // longer than the stage scrolls instead.
        const start = _side + layout.start
        const aside = item.kind !== "pinned" || _overflow > 0 ? 0 : Math.max(start - point.x, point.x - start - layout.length)
        dragOutside = canRemove(item)
            && (distance > layout.size * (dragOutside ? 0.1 : 0.35) || aside > layout.size * (dragOutside ? 0.7 : 1))
        dragPlace = DockItems.closest(_dragPlaces, point.x - _side + _offset, candidate => candidate.x)?.place ?? null
    }

    function cancelDrag() {
        dragged = null
        dragPlace = null
        dragOutside = false
    }

    function _drop() {
        const item = dragged
        const outside = dragOutside
        const zones = shownZones
        cancelDrag()
        if (outside) remove(item)
        else _write(zones)
    }

    // --- Dividers ---

    function setMargin(name, percent) {
        if (!DockSettings.dividerMarginsSeparate)
            DockSettings.dividerMargin = percent
        else if (name === "launchers")
            DockSettings.launchersDividerMargin = percent
        else
            DockSettings.restDividerMargin = percent
    }

    /// An end of the space of a divider, with a margin of `percent`.
    function marginEdge(name, percent, side) {
        const common = !DockSettings.dividerMarginsSeparate
        const space = _arranged(zones, {
            launchers: common || name === "launchers" ? percent : undefined,
            rest: common || name === "rest" ? percent : undefined
        }).dividers[name]
        return space ? _side + space.x + (side < 0 ? 0 : space.width) : 0
    }

    // --- Delegates ---

    // Keyed, so that an item glides to its new place whatever changed.
    ListModel { id: keys }

    property var _byKey: ({})

    function _syncKeys() {
        const byKey = {}
        for (const item of DockItems.items(zones)) byKey[item.key] = item
        _byKey = byKey
        const wanted = Object.keys(byKey)
        for (let i = keys.count - 1; i >= 0; --i)
            if (!wanted.includes(keys.get(i).key)) keys.remove(i)
        wanted.forEach((key, index) => {
            let from = index
            while (from < keys.count && keys.get(from).key !== key) ++from
            if (from >= keys.count) keys.insert(index, { key: key })
            else if (from !== index) keys.move(from, index, 1)
        })
        if (!wanted.includes(currentKey)) currentKey = wanted[0] ?? ""
    }
    /// The item that Tab reaches; the arrow keys go on from there.
    property string currentKey
    readonly property Item _focusedItem: {
        const item = Window.activeFocusItem
        return item && item.dockItem !== undefined && item.itemsStage === stage ? item : null
    }

    function _focusNext(key, steps) {
        const order = DockItems.items(zones).map(item => item.key)
        const next = order[order.indexOf(key) + steps]
        for (let i = 0; next !== undefined && i < repeater.count; ++i) {
            const item = repeater.itemAt(i)
            if (item.key === next) item.forceActiveFocus(Qt.TabFocusReason)
        }
    }

    edge: 1
    active: false

    component MarginHandle: StageHandle {
        id: marginHandle

        required property string divider
        readonly property real margin: divider === "launchers" ? Dividers.launchersMargin(DockSettings) : Dividers.restMargin(DockSettings)
        property bool shown: false

        settingName: !DockSettings.dividerMarginsSeparate ? i18n("Space around dividers")
            : divider === "launchers" ? i18n("Space around the divider after pinned apps") : i18n("Space around the divider before the end")
        exactKey: !DockSettings.dividerMarginsSeparate ? "dividerMargin"
            : divider === "launchers" ? "launchersDividerMargin" : "restDividerMargin"
        suffix: i18nc("@label unit, percent of the icon size", "%")
        visible: shown && !stage.dragged
        // Makes way for the bar of the focused item, but Tab still gets here.
        opacity: itemBar.visible && !active ? 0 : 1
        value: margin
        minimumValue: 0
        maximumValue: 100
        stepSize: 1
        valueText: value <= 8 ? i18nc("@info space around a divider", "Tight") : value <= 20 ? i18nc("@info space around a divider", "Narrow")
            : value <= 40 ? i18nc("@info space around a divider", "Comfortable") : i18nc("@info space around a divider", "Wide")
        kind: StageHandle.HorizontalGrip
        path: percent => Qt.point(stage.marginEdge(divider, percent, 1), 0)
        readonly property var place: stage.drawn.dividers[divider]
        centerX: panel.x + (place ? place.x + place.width : 0) * stage.drawn.size
        centerY: panel.y - 16
        onMoved: percent => {
            stage.setMargin(divider, Math.round(percent))
            keepVisible()
        }
        onActiveFocusChanged: keepVisible()
        function keepVisible() { if (activeFocus && !pressed) stage._reveal(stage.marginEdge(divider, margin, 1) - width / 2, width) }
        // Its own drag; the space between the zones holds the divider itself.
        onPressedChanged: {
            if (!pressed) stage._releaseDivider()
            else if (!stage._pulled) stage._holdDivider(divider)
        }
    }

    Item {
        id: dockRow

        // Room for a handle above the panel, and for captions and a handle below.
        readonly property real above: 38
        readonly property real below: Kirigami.Units.gridUnit * 2 + Kirigami.Units.smallSpacing

        // Belongs to the miniature screen, of which the stage shows a part.
        x: -stage.desktop.x
        y: -stage.desktop.y
        width: stage.width
        height: stage.height
        Accessible.role: Accessible.Grouping
        Accessible.name: i18n("Items in the dock")

        // The dock. Its icons, labels and dividers are inside it, at the places
        // of `drawn`, so that nothing the stage does can take them apart.
        Rectangle {
            id: panel

            readonly property color base: DockSettings.backgroundStyle === 2 && !DockSettings.useSystemColor ? DockSettings.tintColor
                : DockSettings.useAccentColor && DockSettings.backgroundStyle !== 4 ? SettingsWindow.accentPanelColor
                : DockSettings.backgroundStyle === 3 ? SettingsWindow.acrylicPanelColor : SettingsWindow.systemPanelColor
            readonly property bool isDark: Kirigami.ColorUtils.brightnessForColor(base) === Kirigami.ColorUtils.Dark
            readonly property color ink: isDark ? "white" : "black"

            x: stage._side + stage.drawn.start + stage._lag
            y: Math.round(Math.max(dockRow.above, (parent.height - stage.bottomInset - height - dockRow.above - dockRow.below) / 2 + dockRow.above))
            width: stage.drawn.length * stage.drawn.size
            height: Math.round(stage.drawn.size * 1.4)
            radius: Math.min(height / 2, stage.drawn.size / DockSettings.iconSize
                * PanelShape.pictureRadius(DockSettings, DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing))
            // Never fainter than what is on it needs.
            color: Qt.alpha(base, Math.max(0.75, DockSettings.backgroundOpacity))
            border.width: 1
            border.color: Qt.alpha(ink, 0.15)

            // --- Captions ---
            Repeater {
                model: [
                    { zone: "pinned", text: i18nc("@label part of the dock", "Pinned") },
                    { zone: "running", text: i18nc("@label part of the dock", "Running") },
                    { zone: "end", text: i18nc("@label part of the dock", "End") }
                ]

                StagePill {
                    id: caption

                    required property var modelData
                    readonly property var place: stage.drawn.zones[modelData.zone]

                    // In the middle of what the stage shows of its zone.
                    readonly property real _start: (place?.x ?? 0) * stage.drawn.size
                    readonly property real _end: _start + (place?.width ?? 0) * stage.drawn.size
                    readonly property real _from: stage._overflow > 0 ? Math.max(stage._side - panel.x, _start) : _start
                    readonly property real _to: stage._overflow > 0 ? Math.min(stage.width - stage._side - panel.x, _end) : _end

                    visible: place !== null && _to > _from
                    x: Math.round((_from + _to) / 2 - width / 2)
                    y: panel.height + Kirigami.Units.smallSpacing * 2
                    width: captionLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
                    height: captionLabel.implicitHeight + Kirigami.Units.smallSpacing
                    QQC2.Label {
                        id: captionLabel
                        anchors.centerIn: parent
                        text: caption.modelData.text
                        font: Kirigami.Theme.smallFont
                    }
                }
            }

            // --- Spaces between the zones ---
            Repeater {
                model: ["launchers", "rest"]

                Item {
                    id: space

                    required property string modelData
                    readonly property var place: stage.drawn.dividers[modelData]
                    readonly property bool divided: modelData === "launchers" ? DockSettings.separateLaunchers : DockSettings.separateRest
                    /// Accessible name, also of the card below the stage.
                    readonly property string name: modelData === "launchers" ? i18n("Divider after pinned apps") : i18n("Divider before the end")

                    function toggle() {
                        if (modelData === "launchers") DockSettings.separateLaunchers = !divided
                        else DockSettings.separateRest = !divided
                    }
                    onActiveFocusChanged: {
                        const target = stage.layout.dividers[modelData]
                        if (activeFocus && target) stage._reveal(stage._side + target.x, target.width)
                    }

                    visible: place !== null && !stage.dragged
                    x: (place ? place.x + place.width / 2 : 0) * stage.drawn.size - width / 2
                    // With little or no margin it takes its part of the icons beside it.
                    width: Math.max((place?.width ?? 0) * stage.drawn.size, Math.min(18, stage.drawn.size * 0.375))
                    z: 2
                    height: panel.height
                    activeFocusOnTab: true

                    Accessible.role: Accessible.CheckBox
                    Accessible.name: name
                    Accessible.description: divided ? i18n("Press to remove the divider") : i18n("Press to add a divider")
                    Accessible.checkable: true
                    Accessible.checked: divided
                    Accessible.focusable: true
                    Accessible.onPressAction: toggle()
                    Accessible.onToggleAction: toggle()
                    Keys.onPressed: event => {
                        if (event.key !== Qt.Key_Space && event.key !== Qt.Key_Return && event.key !== Qt.Key_Enter) return
                        toggle()
                        event.accepted = true
                    }

                    readonly property bool hot: spaceMouse.containsMouse || spaceMouse.pulling || activeFocus

                    Rectangle {
                        anchors.fill: parent
                        anchors.topMargin: 3
                        anchors.bottomMargin: 3
                        radius: 4
                        color: Qt.alpha(Kirigami.Theme.highlightColor, space.hot ? 0.3 : 0)
                        border.width: space.activeFocus ? 2 : 0
                        border.color: Kirigami.Theme.focusColor
                    }
                    // The divider, or where one would be.
                    Rectangle {
                        visible: space.divided
                        anchors.centerIn: parent
                        width: 1
                        height: stage.drawn.size
                        color: Dividers.ink(panel.isDark)
                    }
                    Column {
                        visible: !space.divided
                        anchors.centerIn: parent
                        spacing: 3
                        Repeater {
                            model: Math.max(0, Math.floor(stage.drawn.size / 6))
                            Rectangle { width: 1; height: 3; color: Qt.alpha(panel.ink, 0.35) }
                        }
                    }
                    // Says that a click does something, also before the pointer is there.
                    StagePill {
                        visible: !space.divided || spaceMouse.containsMouse && !spaceMouse.pulling
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        color: space.hot ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
                        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.35)

                        Rectangle {
                            anchors.centerIn: parent
                            width: 8
                            height: 2
                            color: space.hot ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        Rectangle {
                            visible: !space.divided
                            anchors.centerIn: parent
                            width: 2
                            height: 8
                            color: space.hot ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                    }

                    // A click adds or removes the divider. Pulling it apart sets the
                    // margin; the end next to the pointer follows it.
                    MouseArea {
                        id: spaceMouse

                        property bool pulling: false
                        property real pressX: 0
                        property real pressMargin: 0
                        property real pressEdge: 0
                        property int side: 1
                        readonly property StageHandle handle: DockSettings.dividerMarginsSeparate && space.modelData === "rest"
                            || !launchersHandle.shown ? restHandle : launchersHandle

                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: space.divided && pulling ? Qt.SizeHorCursor : Qt.PointingHandCursor
                        onPressed: mouse => {
                            pressX = mapToItem(dockRow, mouse.x, 0).x
                            side = mouse.x < width / 2 ? -1 : 1
                            pressMargin = space.modelData === "launchers" ? Dividers.launchersMargin(DockSettings) : Dividers.restMargin(DockSettings)
                            pressEdge = stage.marginEdge(space.modelData, pressMargin, side)
                        }
                        onPositionChanged: mouse => {
                            const x = mapToItem(dockRow, mouse.x, 0).x
                            if (!pressed || !space.divided) return
                            if (!pulling) {
                                if (Math.abs(x - pressX) < Application.styleHints.startDragDistance) return
                                pulling = true
                                stage._holdDivider(space.modelData)
                                handle.grab()
                            }
                            if (!handle.pressed) return // Escape
                            const percents = Array.from({ length: 101 }, (_, percent) => percent)
                            stage.setMargin(space.modelData, DockItems.closest(percents, pressEdge + x - pressX,
                                percent => stage.marginEdge(space.modelData, percent, side)))
                        }
                        onReleased: {
                            if (!pulling) {
                                space.toggle()
                                return
                            }
                            pulling = false
                            handle.release()
                            stage._releaseDivider()
                        }
                        onCanceled: {
                            if (pulling) handle.release()
                            pulling = false
                            stage._releaseDivider()
                        }
                        QQC2.ToolTip.text: space.divided ? i18n("Click to remove the divider, pull to change the space around it") : i18n("Click to add a divider")
                        QQC2.ToolTip.visible: containsMouse && !pressed
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    }
                }
            }

            // --- Items ---
            Repeater {
                id: repeater
                model: keys

                Item {
                    id: slot

                    required property string key
                    readonly property Item itemsStage: stage
                    /// The item, kept while its delegate goes away.
                    readonly property var dockItem: _kept.item = stage._byKey[key] ?? _kept.item
                    readonly property var _kept: ({})
                    readonly property bool held: stage.dragged?.key === key
                    readonly property bool isMovable: DockItems.places(stage.zones, dockItem).length > 0
                    readonly property string label: dockItem.name || (dockItem.kind === "recent" ? i18n("Recent app")
                        : dockItem.kind === "player" ? i18nc("@label an app that plays media", "Player")
                        : dockItem.kind === "window" ? i18nc("@label an item in the dock", "Minimized window") : "")
                    readonly property string note: {
                        switch (dockItem.kind) {
                        case "running": return i18n("An example. Running apps come and go here.")
                        case "recent": return i18n("Always behind the running apps")
                        case "player": return i18n("Always behind the other apps")
                    case "window": return i18n("Always behind the apps, one for each minimized window")
                        }
                        return ""
                    }

                    width: stage.drawn.size
                    height: width
                    // Held, it is under the pointer; let go, it comes to its place
                    // from there. `away` is that distance, in icons.
                    readonly property point _home: Qt.point(stage.drawn.x[key] ?? 0, 0)
                    readonly property point _pointed: Qt.point((stage.dragPoint.x - panel.x) / width - 0.5,
                                                               (stage.dragPoint.y - panel.y - panel.height / 2) / height)
                    property point away: Qt.point(0, 0)
                    onHeldChanged: {
                        awayGlide.stop()
                        away = held ? Qt.point(0, 0) : Qt.point(_pointed.x - _home.x, _pointed.y)
                        if (!held) awayGlide.start()
                    }
                    PropertyAnimation {
                        id: awayGlide
                        target: slot
                        property: "away"
                        to: Qt.point(0, 0)
                        duration: Kirigami.Units.shortDuration
                        easing.type: Easing.OutCubic
                    }
                    readonly property real place: held ? _pointed.x : _home.x + away.x
                    readonly property real lift: held ? _pointed.y : away.y
                    x: place * width
                    y: (panel.height - height) / 2 + lift * height
                    z: held ? 5 : activeFocus ? 1 : 0
                    opacity: held && stage.dragOutside ? 0.6 : 1
                    activeFocusOnTab: stage.currentKey === key
                    onActiveFocusChanged: {
                        if (!activeFocus) return
                        stage.currentKey = key
                        if (dockItem.isFolder) stage._folderKey = key
                        stage._revealItem(key)
                    }


                    Accessible.role: Accessible.Button
                    Accessible.name: label
                    Accessible.description: note.length > 0 ? note
                        : dockItem.kind === "pinned" ? i18n("Pinned app. Ctrl with an arrow key moves it, Delete removes it.")
                        : i18n("Ctrl with an arrow key moves it, Delete removes it.")
                    Accessible.focusable: true
                    Accessible.onPressAction: forceActiveFocus(Qt.OtherFocusReason)

                    Keys.onShortcutOverride: event => event.accepted = held && event.key === Qt.Key_Escape
                    Keys.onPressed: event => {
                        const steps = event.key === Qt.Key_Right ? 1 : event.key === Qt.Key_Left ? -1 : 0
                        if (event.key === Qt.Key_Escape && held) stage.cancelDrag()
                        else if (steps !== 0 && event.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)) stage.step(dockItem, steps)
                        else if (steps !== 0) stage._focusNext(key, steps)
                        else if ((event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) && stage.canRemove(dockItem)) stage.remove(dockItem)
                        else return
                        event.accepted = true
                    }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -3
                        radius: 6
                        color: Qt.alpha(panel.ink, slotMouse.containsMouse && !stage.dragged ? 0.1 : 0)
                        border.width: slot.activeFocus && !slot.held ? 2 : 0
                        border.color: Kirigami.Theme.focusColor
                    }
                    // Its options are below the stage.
                    Rectangle {
                        visible: stage.folder?.key === slot.key && !slot.held
                        anchors.fill: parent
                        anchors.margins: -3
                        radius: 6
                        color: Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
                    }
                    Kirigami.Icon {
                        anchors.fill: parent
                        visible: slot.dockItem.kind !== "window"
                        source: slot.dockItem.icon ?? ""
                        fallback: slot.dockItem.fallback ?? "application-x-executable"
                        opacity: slot.dockItem.kind === "running" || slot.dockItem.kind === "recent" ? 0.75 : 1
                    }
                    WindowSample {
                        anchors.fill: parent
                        visible: slot.dockItem.kind === "window"
                        icon: slot.dockItem.icon ?? ""
                        fallback: slot.dockItem.fallback ?? ""
                    }
                    Rectangle {
                        visible: slot.dockItem.kind === "running"
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height + 2
                        width: 4
                        height: 4
                        radius: 2
                        color: Qt.alpha(panel.ink, 0.8)
                    }
                    SpeakerBadge {
                        visible: slot.dockItem.kind === "player"
                        look: Decorations.audio
                        iconWidth: slot.width
                        x: parent.width - width
                    }

                    MouseArea {
                        id: slotMouse

                        property point grab // from the icon's centre
                        property point pressPoint
                        property bool dragging: false

                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        enabled: !stage.dragged || slot.held
                        cursorShape: slot.held ? Qt.ClosedHandCursor : stage.canRemove(slot.dockItem) ? Qt.OpenHandCursor : Qt.ArrowCursor
                        onPressed: mouse => {
                            slot.forceActiveFocus(Qt.MouseFocusReason)
                            pressPoint = mapToItem(dockRow, mouse.x, mouse.y)
                            grab = Qt.point(mouse.x - width / 2, mouse.y - height / 2)
                            dragging = false
                        }
                        onPositionChanged: mouse => {
                            if (!pressed) return
                            const point = mapToItem(dockRow, mouse.x, mouse.y)
                            if (!dragging) {
                                if (!stage.canRemove(slot.dockItem)
                                        || Math.hypot(point.x - pressPoint.x, point.y - pressPoint.y) < Application.styleHints.startDragDistance) return
                                dragging = true
                            } else if (!slot.held) {
                                return // canceled
                            }
                            stage._drag(slot.dockItem, Qt.point(point.x - grab.x, point.y - grab.y))
                        }
                        onReleased: if (slot.held) stage._drop()
                        onCanceled: if (slot.held) stage.cancelDrag()
                    }
                }
            }

        }

        // The handles stay out of the dock, as it moves under them during a
        // drag, but have their place from it.

        // --- Margins ---
        MarginHandle {
            id: launchersHandle
            divider: "launchers"
            shown: stage.hasLaunchersDivider
        }
        MarginHandle {
            id: restHandle
            divider: "rest"
            shown: stage.hasRestDivider && (DockSettings.dividerMarginsSeparate || !stage.hasLaunchersDivider)
        }

        // --- Number of recent apps: the last one is the handle ---
        StageHandle {
            function endAt(count) {
                const recent = stage.zones.running.find(item => item.kind === "recent")
                if (!recent) return 0
                const others = stage.zones.running.filter(item => item.kind !== "recent")
                const first = stage.zones.running.indexOf(recent)
                const apps = Array.from({ length: count }, (_, index) => ({ key: "recent:" + index, kind: "recent" }))
                const layout = stage._arranged(Object.assign({}, stage.zones, {
                    running: others.slice(0, first).concat(apps, others.slice(first))
                }), {})
                return stage._side + layout.x["recent:" + (count - 1)] + layout.size
            }

            settingName: i18n("Recent apps to keep")
            exactKey: "recentAppsCount"
            visible: DockSettings.showRecentApps && !stage.dragged
            value: DockSettings.recentAppsCount
            minimumValue: 1
            maximumValue: 10
            stepSize: 1
            valueText: value <= 1 ? i18nc("@info how many closed apps stay in the dock", "Only the last one")
                : value < 5 ? i18nc("@info how many closed apps stay in the dock", "A few")
                : value < 8 ? i18nc("@info how many closed apps stay in the dock", "Several")
                : i18nc("@info how many closed apps stay in the dock", "Many")
            kind: StageHandle.HorizontalGrip
            bubbleBelow: true
            path: count => Qt.point(endAt(count), 0)
            // The end of the last one as it is drawn.
            centerX: panel.x + ((stage.drawn.x["recent:" + (DockSettings.recentAppsCount - 1)] ?? 0) + 1) * stage.drawn.size
            centerY: panel.y + panel.height + 14
            onMoved: count => {
                DockSettings.recentAppsCount = Math.round(count)
                keepVisible()
            }
            onActiveFocusChanged: keepVisible()
            // Not under the pointer, which would lose it.
            function keepVisible() { if (activeFocus && !pressed) stage._reveal(endAt(DockSettings.recentAppsCount) - width / 2, width) }
        }

        // --- Scrolling ---

        WheelHandler {
            enabled: stage._overflow > 0
            orientation: Qt.Horizontal
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: event => stage._scrollBy(-event.angleDelta.x / 2)
        }
        Timer {
            interval: Kirigami.Units.shortDuration
            repeat: true
            readonly property int direction: stage.dragged === null || stage.dragOutside ? 0
                : stage.dragPoint.x < stage._side + stage.layout.size && stage._offset > 0 ? -1
                : stage.dragPoint.x > stage.width - stage._side - stage.layout.size && stage._offset < stage._overflow ? 1 : 0
            running: direction !== 0
            onTriggered: {
                stage._scrollBy(direction * stage.layout.size)
                stage._drag(stage.dragged, stage.dragPoint)
            }
        }
        Repeater {
            model: [
                { direction: -1, text: i18nc("@action:button", "Scroll left"), icon: "go-previous-symbolic" },
                { direction: 1, text: i18nc("@action:button", "Scroll right"), icon: "go-next-symbolic" }
            ]

            StagePill {
                id: scrollPill

                required property var modelData

                visible: !stage.dragged && (modelData.direction < 0 ? stage._offset > 0.5 : stage._offset < stage._overflow - 0.5)
                z: 4
                x: modelData.direction < 0 ? 4 : parent.width - width - 4
                y: panel.y + (panel.height - height) / 2
                width: scrollButton.implicitWidth
                height: width

                StageButton {
                    id: scrollButton
                    anchors.fill: parent
                    text: scrollPill.modelData.text
                    icon.name: scrollPill.modelData.icon
                    onClicked: stage._scrollBy(scrollPill.modelData.direction * stage._room * 0.7)
                }
            }
        }

        // --- What can be done with the focused item ---
        StagePill {
            id: itemBar

            readonly property var item: stage._focusedItem?.dockItem ?? null

            visible: item !== null && !stage.dragged
            z: 6
            x: Math.max(4, Math.min(parent.width - width - 4, (stage._focusedItem ? panel.x + stage._focusedItem.x + stage._focusedItem.width / 2 : 0) - width / 2))
            y: panel.y - height - 5
            width: barRow.implicitWidth + Kirigami.Units.largeSpacing * 1.5
            height: Math.max(barRow.implicitHeight, Kirigami.Units.gridUnit * 1.5) + 2

            RowLayout {
                id: barRow
                anchors.centerIn: parent
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 14
                    text: stage._focusedItem?.note || (stage._focusedItem?.label ?? "")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    font: Kirigami.Theme.smallFont
                    Accessible.ignored: true
                }
                StageButton {
                    visible: stage._focusedItem?.isMovable ?? false
                    enabled: visible && itemBar.item !== null && stage.canStep(itemBar.item, -1)
                    text: i18nc("@action:button", "Move left")
                    icon.name: "go-previous-symbolic"
                    onClicked: stage.step(itemBar.item, -1)
                }
                StageButton {
                    visible: stage._focusedItem?.isMovable ?? false
                    enabled: visible && itemBar.item !== null && stage.canStep(itemBar.item, 1)
                    text: i18nc("@action:button", "Move right")
                    icon.name: "go-next-symbolic"
                    onClicked: stage.step(itemBar.item, 1)
                }
                StageButton {
                    visible: itemBar.item !== null && stage.canRemove(itemBar.item)
                    text: i18nc("@action:button", "Remove from the dock")
                    icon.name: "list-remove-symbolic"
                    onClicked: stage.remove(itemBar.item)
                }
            }
        }
        // The dragged item is off the dock, or has a place of its own.
        StagePill {
            readonly property bool fixed: stage.dragged !== null && !stage.dragOutside && stage.dragPlace === null

            visible: stage.dragOutside || fixed
            z: 6
            x: Math.max(4, Math.min(parent.width - width - 4, stage.dragPoint.x - width / 2))
            y: Math.max(4, stage.dragPoint.y - stage.layout.size / 2 - height - 6)
            width: dragLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
            height: dragLabel.implicitHeight + Kirigami.Units.smallSpacing * 2

            QQC2.Label {
                id: dragLabel
                anchors.centerIn: parent
                text: parent.fixed ? stage._focusedItem?.note ?? "" : i18nc("@info an item dragged off the dock", "Remove")
                font: Kirigami.Theme.smallFont
            }
        }
    }

    // Nothing glides into its first place.
    property bool _glides: false
    Timer {
        interval: 50
        running: stage.width > 0
        onTriggered: stage._glides = true
    }
    component Glide: NumberAnimation {
        duration: Kirigami.Units.shortDuration
        easing.type: Easing.OutCubic
    }
}
