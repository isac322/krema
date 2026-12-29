// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "menurows.js" as MenuRows
import "../panelshape.js" as PanelShape

// The right-click menu of an app of the user's dock, for the Right-Click Menu
// page. Its groups are dragged to their place or out of the menu; a click
// selects one, and the page shows its entries. MenuLayout has the rows, made
// like those of the real menu. Nothing is written before a group is let go, so
// a drag is one change.
DesktopStage {
    id: stage

    /// Height of the stage while the page is not scrolled. The size of the
    /// text comes from it, so that scrolling the page does not change it.
    property real fullHeight: height
    /// Its height once the page is scrolled.
    property real compactHeight: 0
    /// Id of the group whose entries the page shows, or "".
    property string selected
    /// Id of a group that is looked at outside of the stage, or "".
    property string pointed

    edge: 1
    active: false

    readonly property var _apps: (SettingsWindow.previewApps ?? []).slice(0, 5)
    readonly property int _appIndex: Math.floor(_apps.length / 2)
    readonly property var app: {
        const app = _apps[_appIndex] ?? { name: i18nc("@label name of an example app", "App"), icon: "application-x-executable", launcher: -1 }
        // The address, without the activities it is pinned for.
        const launcher = DockSettings.pinnedLaunchers[app.launcher] ?? ""
        return { name: app.name, icon: app.icon, launcher: launcher.split("\n").pop() }
    }

    readonly property var groups: MenuLayout.groups
    function groupOf(id) { return groups.find(group => group.id === id) ?? null }

    // --- Rows ---

    readonly property var _rows: { groups; return MenuLayout.picture([], app) }
    // The places of a drag are those of the menu it began in.
    on_RowsChanged: if (held && !MenuRows.isSame(held.menu, _rows)) cancelDrag()
    readonly property var _shownIds: groups.map(group => group.id).filter(id => _rows.some(row => row.group === id))

    // The examples give way first when there is little room. A selected group
    // shows all of its own.
    readonly property int _alike: [3, 2].find(count => MenuRows.place(MenuRows.shortened(_rows, count, "")).height * _smallest <= _room) ?? 1
    function _short(rows) { return MenuRows.shortened(rows, _alike, selected) }

    readonly property var _order: !held ? null
        : dragOutside ? _shownIds.filter(id => id !== held.id)
                      : MenuRows.movedTo(_shownIds, held.id, _dragIndex)
    readonly property var _shownRows: _short(_order === null ? _rows : _order.length > 0 ? MenuLayout.picture(_order, app) : _rows.filter(row => row.kind === "title"))
    readonly property var layout: MenuRows.place(_shownRows)

    // --- Size ---

    // Never smaller than the small font of the desktop; what does not fit
    // then is scrolled.
    readonly property real _largest: Math.round(metrics.height * 1.5)
    readonly property real _smallest: Math.min(_largest, Math.round(smallMetrics.height * 1.38))
    readonly property real _room: fullHeight - _dockHeight - Kirigami.Units.largeSpacing
    readonly property real _rowSize: {
        // Whatever is selected.
        const rows = MenuRows.shortened(_rows, _alike, "")
        return Math.max(_smallest, Math.min(_largest, Math.floor(_room / MenuRows.place(rows).height)))
    }
    readonly property int _pixelSize: Math.max(smallText.fontInfo.pixelSize, Math.round(defaultText.fontInfo.pixelSize * _rowSize / Math.max(1, _largest)))
    FontMetrics { id: metrics; font: Kirigami.Theme.defaultFont }
    FontMetrics { id: smallMetrics; font: Kirigami.Theme.smallFont }
    // For their sizes in pixels only: the type FontInfo needs Qt 6.9.
    Text { id: defaultText; visible: false; font: Kirigami.Theme.defaultFont }
    Text { id: smallText; visible: false; font: Kirigami.Theme.smallFont }

    readonly property real _iconSize: Kirigami.Units.iconSizes.large * 0.75
    readonly property real _dockHeight: Math.round(_iconSize * 1.4) + Kirigami.Units.smallSpacing * 1.5

    // --- What is drawn ---

    // All parts of the menu take their place from here, and the menu stands on
    // the dock, so that nothing can come apart.
    readonly property var drawn: _progress < 1 ? MenuRows.between(_from, _to, _progress) : _to
    property var _from: null
    property var _to: layout // replaced on the first change
    property real _progress: 1
    Glide { id: progressGlide; target: stage; property: "_progress"; to: 1 }
    onLayoutChanged: {
        if (MenuRows.isSame(_to, layout)) return
        if (_glides) {
            _from = drawn
            _progress = 0
            progressGlide.restart()
        }
        _to = layout
    }

    // --- Scrolling ---

    // How far the scene is moved down from standing on the lower edge. The
    // selected group stays in the middle, as far as there is something to see.
    readonly property real _overflow: Math.max(0, drawn.height * _rowSize + _dockHeight + Kirigami.Units.largeSpacing - height)
    readonly property real _offset: held ? Math.max(0, Math.min(_overflow, _heldOffset))
                                         : Math.max(0, Math.min(_overflow, _rest + _scrolled + _lag))
    readonly property real _rest: {
        const block = drawn.blocks[pointed] ?? drawn.blocks[selected]
        // A group that was just switched off leaves its place in view.
        if (pointed.length > 0 && !drawn.blocks[pointed]) return _lastRest
        if (!block) return 0
        const above = _dockHeight + (drawn.height - block.y) * _rowSize
        // With its submenu.
        const top = submenu.visible ? Math.max(above, height - submenu.y) : above
        const bottom = submenu.visible ? Math.min(above - block.height * _rowSize, height - submenu.y - submenu.height) : above - block.height * _rowSize
        return (top + bottom) / 2 - height / 2
    }
    property real _lastRest: 0
    on_RestChanged: _lastRest = _rest
    property real _scrolled: 0
    // The more the page is scrolled, the less counts what was scrolled here
    // before: the small stage shows the selected group.
    property real _lastHeight: 0
    onHeightChanged: {
        if (height < _lastHeight) _scrolled *= Math.max(0, height - compactHeight) / Math.max(1, _lastHeight - compactHeight)
        _lastHeight = height
    }
    /// Scrolls until the stage shows all of a group.
    function _reveal(id) {
        const block = layout.blocks[id]
        if (!block || held) return
        const bottom = height - _dockHeight - (layout.height - block.y - block.height) * _rowSize + _offset
        const top = bottom - block.height * _rowSize
        // By no more than that: the group stays under the pointer.
        if (top < 0) _slide(() => scrollBy(-top))
        else if (bottom > height) _slide(() => scrollBy(height - bottom))
    }
    property real _heldOffset: 0
    property real _lag: 0
    Glide { id: lagGlide; target: stage; property: "_lag"; to: 0 }
    /// Scrolls; false when there is nothing more in that direction.
    function scrollBy(distance) {
        const rest = Math.max(0, Math.min(_overflow, _rest))
        const next = Math.max(0, Math.min(_overflow, _offset + distance))
        if (Math.abs(next - _offset) < 0.5) return false
        if (held) _heldOffset = next
        else _scrolled = next - _rest
        return true
    }
    function select(id) { if (id !== selected) _slide(() => { _scrolled = 0; selected = id }) }
    function point(id) { if (id !== pointed) _slide(() => { _scrolled = 0; pointed = id }) }
    /// What `change` does to the place of the scene happens over a moment.
    function _slide(change) {
        const before = _offset
        lagGlide.stop()
        _lag = 0
        change()
        if (!_glides) return
        _lag = before - _offset
        lagGlide.restart()
    }
    onGroupsChanged: if (selected.length > 0 && !(groupOf(selected)?.enabled ?? false)) select("")

    // --- Changes ---

    function _announce(text) { menu.Accessible.announce(text, Accessible.Polite) }

    function remove(id) {
        const title = groupOf(id).title
        MenuLayout.setEnabled(id, false)
        _announce(i18n("Removed %1", title))
    }
    function canStep(id, steps) {
        const place = _shownIds.indexOf(id) + steps
        return _shownIds.includes(id) && place >= 0 && place < _shownIds.length
    }
    function step(id, steps) {
        if (!canStep(id, steps)) return
        const place = _shownIds.indexOf(id) + steps
        _moveTo(id, place)
        _announce(i18n("Moved %1 to position %2", groupOf(id).title, place + 1))
    }
    function _moveTo(id, place) {
        const all = groups.map(group => group.id)
        const index = MenuRows.indexAmong(all, MenuRows.movedTo(_shownIds, id, place), id)
        if (index !== all.indexOf(id)) MenuLayout.moveGroup(id, index)
    }
    /// The next group in the menu, or the first one.
    function _neighbor(id, steps) {
        return id.length > 0 ? _shownIds[_shownIds.indexOf(id) + steps] ?? "" : _shownIds[0] ?? ""
    }

    // --- Dragging ---

    /// { id, rows, height: in rows, menu: all rows } while a group is in the hand.
    property var held: null
    property var _slip: ({ rows: [], height: 0 }) // the same, kept while it fades
    property bool dragOutside: false
    property int _dragIndex: 0
    property point dragPoint // middle of the held group, on the stage
    property var _dragPlaces: [] // of its middle from the lower end of the menu, in rows

    function _drag(id, point) {
        if (!held) {
            progressGlide.stop()
            _progress = 1
            lagGlide.stop()
            _heldOffset = _offset
            _lag = 0
            const block = layout.blocks[id]
            const rows = _shownRows.filter(row => row.group === id)
            _dragPlaces = _shownIds.map((other, index) => {
                const placed = MenuRows.place(_short(MenuLayout.picture(MenuRows.movedTo(_shownIds, id, index), app)))
                return placed.height - placed.blocks[id].y - block.height / 2
            })
            _dragIndex = _shownIds.indexOf(id)
            held = _slip = { id: id, rows: rows, height: block.height, menu: _rows }
        }
        dragPoint = point
        const aside = Math.abs(point.x - menu.x - menu.width / 2) / menu.width
        dragOutside = aside > (dragOutside ? 0.45 : 0.6)
        const place = (menu.y + menu.height - point.y) / _rowSize
        let closest = 0
        _dragPlaces.forEach((other, index) => {
            if (Math.abs(other - place) < Math.abs(_dragPlaces[closest] - place)) closest = index
        })
        _dragIndex = closest
    }
    function cancelDrag() {
        held = null
        dragOutside = false
    }
    function _drop() {
        const id = held.id
        const place = _dragIndex
        const outside = dragOutside
        _scrolled = _offset - _rest
        landing.start(outside)
        cancelDrag()
        if (outside) remove(id)
        else _moveTo(id, place)
    }

    component Glide: NumberAnimation { duration: Kirigami.Units.shortDuration * 1.5; easing.type: Easing.OutCubic }
    // Nothing glides into its first place.
    property bool _glides: false
    Timer { interval: 50; running: stage.width > 0; onTriggered: stage._glides = true }

    Item {
        id: view

        // Belongs to the miniature screen, of which the stage shows a part.
        x: -stage.desktop.x
        y: -stage.desktop.y
        width: stage.width
        height: stage.height

        // Everything of the picture is in here.
        Item {
            id: scene

            width: parent.width
            height: parent.height
            y: stage._offset

            // --- The dock ---
            Rectangle {
                id: panel

                readonly property color base: DockSettings.backgroundStyle === 2 && !DockSettings.useSystemColor ? DockSettings.tintColor
                    : DockSettings.useAccentColor && DockSettings.backgroundStyle !== 4 ? SettingsWindow.accentPanelColor : SettingsWindow.systemPanelColor
                readonly property color ink: Kirigami.ColorUtils.brightnessForColor(base) === Kirigami.ColorUtils.Dark ? "white" : "black"

                anchors.horizontalCenter: parent.horizontalCenter
                y: parent.height - height - Kirigami.Units.smallSpacing
                width: icons.width + stage._iconSize * 0.5
                height: Math.round(stage._iconSize * 1.4)
                radius: Math.min(height / 2, stage._iconSize / DockSettings.iconSize
                    * PanelShape.pictureRadius(DockSettings.backgroundStyle, DockSettings.cornerRadius, DockSettings.iconSize + 2 * Kirigami.Units.largeSpacing))
                color: Qt.alpha(base, Math.max(0.75, DockSettings.backgroundOpacity))
                border.width: 1
                border.color: Qt.alpha(ink, 0.15)

                Row {
                    id: icons
                    anchors.centerIn: parent
                    spacing: stage._iconSize * 0.25
                    Repeater {
                        model: stage._apps
                        Kirigami.Icon {
                            id: appIcon
                            required property var modelData
                            required property int index
                            readonly property bool isExample: index === stage._appIndex
                            width: stage._iconSize
                            height: width
                            source: modelData.icon
                            fallback: modelData.fallback ?? "application-x-executable"
                            opacity: isExample ? 1 : 0.6
                            Row {
                                visible: appIcon.isExample
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: parent.height + 1
                                spacing: 3
                                Repeater {
                                    model: 2
                                    Rectangle { width: 4; height: 4; radius: 2; color: Qt.alpha(panel.ink, 0.8) }
                                }
                            }
                        }
                    }
                }
            }

            // --- The menu ---
            Kirigami.ShadowedRectangle {
                id: menu

                readonly property real wantedWidth: {
                    let widest = stage._rowSize * 7
                    for (let i = 0; i < rowRepeater.count; ++i) widest = Math.max(widest, rowRepeater.itemAt(i)?.wantedWidth ?? 0)
                    return Math.ceil(widest)
                }

                Kirigami.Theme.inherit: false
                Kirigami.Theme.colorSet: Kirigami.Theme.Window
                Accessible.role: Accessible.Grouping
                Accessible.name: i18n("Groups in the menu")
                anchors.horizontalCenter: parent.horizontalCenter
                y: panel.y - height - Kirigami.Units.smallSpacing / 2
                width: Math.min(wantedWidth, stage.width * 0.4)
                height: stage.drawn.height * stage._rowSize
                radius: 5
                color: Kirigami.Theme.backgroundColor
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
                shadow.size: Kirigami.Units.gridUnit
                shadow.yOffset: 3
                shadow.color: Qt.rgba(0, 0, 0, 0.45)

                // --- Groups: marks and hands ---
                Repeater {
                    id: groupRepeater
                    model: groupKeys

                    Rectangle {
                        id: block

                        required property string key
                        readonly property string groupId: key
                        readonly property var group: stage.groupOf(key) ?? { title: "", note: "" }
                        readonly property var place: stage.drawn.blocks[key] ?? { y: 0, height: 0 }
                        readonly property bool isSelected: stage.selected === key
                        readonly property bool hovered: blockMouse.containsMouse && !stage.held
                        readonly property bool isLooked: hovered || stage.pointed === key
                        onHoveredChanged: if (hovered) stage._reveal(key)

                        x: 3
                        y: place.y * stage._rowSize
                        width: menu.width - 6
                        height: place.height * stage._rowSize
                        // Hidden, it would lose the pointer that drags it.
                        visible: height > 0 || stage.held?.id === key
                        radius: 4
                        color: Qt.alpha(Kirigami.Theme.highlightColor, stage.held?.id === key ? 0 : isSelected ? 0.22 : isLooked ? 0.12 : 0)
                        border.width: activeFocus || isSelected ? 2 : isLooked || stage.held?.id === key ? 1 : 0
                        border.color: activeFocus ? Kirigami.Theme.focusColor : Qt.alpha(Kirigami.Theme.highlightColor, stage.held?.id === key ? 0.6 : 1)
                        Behavior on color { ColorAnimation { duration: Kirigami.Units.shortDuration } }

                        activeFocusOnTab: stage._focusKey === key
                        onActiveFocusChanged: {
                            if (!activeFocus) {
                                if (stage.held?.id === key) stage.cancelDrag()
                                return
                            }
                            stage._focusKey = key
                            if (!blockMouse.pressed) stage._reveal(key)
                        }

                        Accessible.role: Accessible.Button
                        Accessible.name: group.title
                        Accessible.description: [group.note, isSelected ? i18n("Its entries are shown below") : "",
                                                 i18n("Alt with an arrow key moves it, Delete removes it.")].filter(text => text.length > 0).join(". ")
                        Accessible.focusable: true
                        Accessible.onPressAction: toggle()

                        function toggle() { stage.select(isSelected ? "" : key) }

                        Keys.onShortcutOverride: event => event.accepted = stage.held !== null && event.key === Qt.Key_Escape
                        Keys.onPressed: event => {
                            const steps = event.key === Qt.Key_Down ? 1 : event.key === Qt.Key_Up ? -1 : 0
                            if (event.key === Qt.Key_Escape && stage.held) stage.cancelDrag()
                            else if (steps !== 0 && event.modifiers & (Qt.AltModifier | Qt.ControlModifier)) stage.step(key, steps)
                            else if (steps !== 0) stage._focusNext(key, steps)
                            else if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) toggle()
                            else if (event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace) stage.remove(key)
                            else return
                            event.accepted = true
                        }

                        MouseArea {
                            id: blockMouse

                            property point grab // from the middle of the group
                            property point pressPoint
                            property bool dragging: false

                            anchors.fill: parent
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: stage.held ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            onPressed: mouse => {
                                block.forceActiveFocus(Qt.MouseFocusReason)
                                pressPoint = mapToItem(view, mouse.x, mouse.y)
                                grab = Qt.point(mouse.x - width / 2, mouse.y - height / 2)
                                dragging = false
                            }
                            onPositionChanged: mouse => {
                                if (!pressed) return
                                const point = mapToItem(view, mouse.x, mouse.y)
                                if (!dragging) {
                                    if (Math.hypot(point.x - pressPoint.x, point.y - pressPoint.y) < Application.styleHints.startDragDistance) return
                                    dragging = true
                                } else if (!stage.held) {
                                    return // canceled
                                }
                                stage._drag(block.key, Qt.point(point.x - grab.x, point.y - grab.y))
                            }
                            onReleased: {
                                if (stage.held) stage._drop()
                                else if (!dragging) block.toggle()
                            }
                            onCanceled: if (stage.held) stage.cancelDrag()
                        }
                    }
                }

                // --- Rows ---
                Repeater {
                    id: rowRepeater
                    model: rowKeys
                    MenuRow {
                        id: menuRow
                        required property string key
                        readonly property var _kept: ({})
                        row: _kept.row = stage._byKey[key] ?? _kept.row
                        size: stage._rowSize
                        pixelSize: stage._pixelSize
                        y: (stage.drawn.y[key] ?? 0) * size
                        width: menu.width
                        // In the hand it is on the slip.
                        visible: stage.held?.id !== row.group || row.group === ""
                        open: submenu.visible && row.key === submenu.parentKey
                        NumberAnimation on opacity { from: stage._glides ? 0 : 1; to: 1; duration: Kirigami.Units.longDuration }
                    }
                }
            }

            // --- The submenu of the group that is looked at ---
            MenuSlip {
                id: submenu

                readonly property var parentRow: stage._shownRows.find(row => row.group === stage._looked && (row.more?.length ?? 0) > 0) ?? null
                readonly property string parentKey: parentRow?.key ?? ""
                readonly property real _top: (stage.drawn.y[parentKey] ?? 0) * stage._rowSize + menu.y

                visible: parentRow !== null && !stage.held
                rows: parentRow?.more ?? []
                size: stage._rowSize
                maximumWidth: (stage.width - menu.width) / 2 - Kirigami.Units.largeSpacing
                x: LayoutMirroring.enabled ? menu.x - width + 2 : menu.x + menu.width - 2
                // Beside its row, but on the screen. Both belong to the menu: a
                // place on the stage would slide along it while the page scrolls.
                y: Math.min(_top - size * 0.2, panel.y + panel.height - height)
            }

            // --- What the group in question is ---
            StagePill {
                id: callout

                readonly property string subject: stage.held ? "" : stage._looked
                readonly property var group: stage.groupOf(subject) ?? { title: "", note: "" }
                readonly property var place: stage.drawn.blocks[subject] ?? { y: 0, height: 0 }
                readonly property bool isSelected: stage.selected === subject
                readonly property real room: menu.x - 2 * Kirigami.Units.largeSpacing
                readonly property real _middle: menu.y + (place.y + place.height / 2) * stage._rowSize

                visible: subject.length > 0 && stage.drawn.blocks[subject] !== undefined
                x: LayoutMirroring.enabled ? menu.x + menu.width + Kirigami.Units.largeSpacing : menu.x - width - Kirigami.Units.largeSpacing
                y: Math.max(menu.y, Math.min(panel.y + panel.height - height, _middle - height / 2))
                width: Math.min(room, calloutColumn.implicitWidth + Kirigami.Units.largeSpacing * 2)
                height: calloutColumn.implicitHeight + Kirigami.Units.smallSpacing * 2
                radius: 8

                ColumnLayout {
                    id: calloutColumn
                    anchors.fill: parent
                    anchors.margins: Kirigami.Units.smallSpacing
                    anchors.leftMargin: Kirigami.Units.largeSpacing
                    anchors.rightMargin: Kirigami.Units.largeSpacing
                    spacing: 0
                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.maximumWidth: callout.room - Kirigami.Units.largeSpacing * 2
                        text: callout.group.title
                        textFormat: Text.PlainText
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Accessible.ignored: true
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.maximumWidth: callout.room - Kirigami.Units.largeSpacing * 2
                        visible: text.length > 0
                        text: callout.group.note
                        wrapMode: Text.Wrap
                        font: Kirigami.Theme.smallFont
                        opacity: 0.8
                        Accessible.ignored: true
                    }
                    RowLayout {
                        visible: callout.isSelected
                        Layout.leftMargin: -Kirigami.Units.smallSpacing
                        spacing: 0
                        StageButton {
                            enabled: stage.canStep(callout.subject, -1)
                            text: i18nc("@action:button", "Move up")
                            icon.name: "go-up-symbolic"
                            onClicked: stage.step(callout.subject, -1)
                        }
                        StageButton {
                            enabled: stage.canStep(callout.subject, 1)
                            text: i18nc("@action:button", "Move down")
                            icon.name: "go-down-symbolic"
                            onClicked: stage.step(callout.subject, 1)
                        }
                        StageButton {
                            text: i18nc("@action:button", "Remove from the menu")
                            icon.name: "list-remove-symbolic"
                            onClicked: stage.remove(callout.subject)
                        }
                    }
                }
            }
        }

        // The wheel moves the menu while there is more of it, then the page.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.NoButton
            enabled: stage._overflow > 0 && stage.height >= stage.fullHeight - 1
            onWheel: wheel => wheel.accepted = stage.scrollBy(wheel.angleDelta.y / 2)
        }
        Timer {
            readonly property int direction: stage.held === null || stage.dragOutside ? 0
                : stage.dragPoint.y < stage._rowSize * 1.5 ? 1
                : stage.dragPoint.y > stage.height - stage._rowSize * 1.5 ? -1 : 0
            interval: 16
            repeat: true
            running: direction !== 0 && stage._overflow > 0
            onTriggered: if (stage.scrollBy(direction * stage._rowSize * 0.2)) stage._drag(stage.held.id, stage.dragPoint)
        }

        // --- Scroll buttons ---
        Repeater {
            model: [
                { direction: 1, text: i18nc("@action:button", "Scroll up"), icon: "go-up-symbolic" },
                { direction: -1, text: i18nc("@action:button", "Scroll down"), icon: "go-down-symbolic" }
            ]
            StagePill {
                id: scrollPill
                required property var modelData
                visible: !stage.held && (modelData.direction > 0 ? stage._offset < stage._overflow - 1 : stage._offset > 1)
                anchors.right: parent.right
                anchors.rightMargin: Kirigami.Units.smallSpacing
                y: modelData.direction > 0 ? Kirigami.Units.smallSpacing : parent.height - height - Kirigami.Units.smallSpacing
                width: scrollButton.implicitWidth
                height: width
                StageButton {
                    id: scrollButton
                    anchors.fill: parent
                    text: scrollPill.modelData.text
                    icon.name: scrollPill.modelData.icon
                    onClicked: stage.scrollBy(scrollPill.modelData.direction * stage.height * 0.6)
                }
            }
        }

        // --- The group in the hand ---
        Kirigami.ShadowedRectangle {
            id: slip

            readonly property var _places: MenuRows.place(stage._slip.rows)

            Kirigami.Theme.inherit: false
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            visible: stage.held !== null || landing.running
            x: stage.held ? stage.dragPoint.x - width / 2 : landing.x
            y: stage.held ? stage.dragPoint.y - height / 2 : landing.y
            width: menu.width
            height: stage._slip.height * stage._rowSize
            opacity: stage.held ? (stage.dragOutside ? 0.7 : 0.97) : landing.opacity
            radius: 5
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Kirigami.Theme.highlightColor
            shadow.size: Kirigami.Units.gridUnit
            shadow.yOffset: 4
            shadow.color: Qt.rgba(0, 0, 0, 0.5)
            Repeater {
                model: stage._slip.rows
                MenuRow {
                    required property var modelData
                    row: modelData
                    size: stage._rowSize
                    pixelSize: stage._pixelSize
                    y: ((slip._places.y[modelData.key] ?? 0) - MenuRows.PADDING) * size
                    width: slip.width
                }
            }
        }
        // Let go, it fades where it was held; the row under it is at its place.
        QtObject {
            id: landing
            property real x: 0
            property real y: 0
            property real opacity: 0
            readonly property bool running: fade.running
            function start(outside) {
                x = slip.x
                y = slip.y
                fade.from = outside ? 0.7 : 0.5
                fade.restart()
            }
            readonly property NumberAnimation _fade: NumberAnimation {
                id: fade
                target: landing
                property: "opacity"
                to: 0
                duration: Kirigami.Units.shortDuration * 1.5
            }
        }
        StagePill {
            visible: stage.held !== null && stage.dragOutside
            x: Math.max(4, Math.min(parent.width - width - 4, stage.dragPoint.x - width / 2))
            y: Math.max(4, slip.y - height - 6)
            width: dragLabel.implicitWidth + Kirigami.Units.largeSpacing * 2
            height: dragLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
            QQC2.Label {
                id: dragLabel
                anchors.centerIn: parent
                text: i18nc("@info a group dragged out of the menu", "Remove")
                font: Kirigami.Theme.smallFont
            }
        }
    }

    // --- Delegates ---

    /// The group that is hovered, focused or selected, in this order.
    readonly property string _looked: {
        for (let i = 0; i < groupRepeater.count; ++i) {
            const block = groupRepeater.itemAt(i)
            if (block?.hovered) return block.key
        }
        return layout.blocks[pointed] ? pointed : selected
    }
    property string _focusKey
    function _focusNext(key, steps) {
        const next = _neighbor(key, steps)
        for (let i = 0; i < groupRepeater.count; ++i) {
            const block = groupRepeater.itemAt(i)
            if (block.key !== next) continue
            block.forceActiveFocus(Qt.TabFocusReason)
            if (selected.length > 0) select(next)
        }
    }

    // Keyed, so that a row glides to its new place whatever changed.
    ListModel { id: rowKeys }
    ListModel { id: groupKeys }
    property var _byKey: ({})
    function _sync(model, wanted) {
        for (let i = model.count - 1; i >= 0; --i) if (!wanted.includes(model.get(i).key)) model.remove(i)
        wanted.forEach((key, index) => {
            let from = index
            while (from < model.count && model.get(from).key !== key) ++from
            if (from >= model.count) model.insert(index, { key: key })
            else if (from !== index) model.move(from, index, 1)
        })
    }
    on_ShownRowsChanged: _syncRows()
    on_ShownIdsChanged: _syncGroups()
    function _syncRows() {
        // The group in the hand keeps its delegate, which has the pointer.
        const byKey = {}
        for (const row of _shownRows) byKey[row.key] = row
        _byKey = byKey
        _sync(rowKeys, _shownRows.map(row => row.key))
    }
    function _syncGroups() {
        _sync(groupKeys, _shownIds)
        if (!_shownIds.includes(_focusKey)) _focusKey = _shownIds[0] ?? ""
    }
    Component.onCompleted: {
        _syncRows()
        _syncGroups()
    }
}
