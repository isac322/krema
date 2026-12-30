// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * The popup of a folder in the dock: a fan, a grid or a list.
 *
 * Loaded into a layer-shell surface with keyboard focus (StackPopupController,
 * here DockStack). The surface spans the screen beside the dock and takes input
 * at inputRect only, so the popup changes its size without a step.
 */
Item {
    id: root

    // C++ singletons of this dock: DockStack, DockView

    // Read by the controller to place the popup.
    readonly property int preferredWidth: Math.ceil(asFan ? fan.implicitWidth : grid.implicitWidth)
    readonly property int preferredHeight: Math.ceil(asFan ? fan.implicitHeight : grid.implicitHeight)
    readonly property int shadowExtent: 1 << 20 // the whole screen beside the dock
    readonly property int dockGap: Kirigami.Units.largeSpacing
    readonly property int closeDuration: asFan ? Kirigami.Units.longDuration : Kirigami.Units.shortDuration
    readonly property rect inputRect: asFan
        ? Qt.rect(popupRect.x + fan.area.x, popupRect.y + fan.area.y, fan.area.width, fan.area.height)
        : popupRect

    readonly property var contents: DockStack.contents
    readonly property size room: DockStack.room
    readonly property rect popupRect: DockStack.popupRect

    // FolderStacks.View: 0 automatic, 1 fan, 2 grid, 3 list. Settled when the
    // folder is known; it does not change while files come and go.
    property bool asFan: false
    readonly property bool asList: DockStack.view === 3
    function _settleView() {
        asFan = !DockView.isVertical && contents.depth === 0 && contents.count > 0
            && (DockStack.view === 1 || (DockStack.view === 0 && contents.count <= fan.capacity))
    }

    /// The selected row, -1 for none. In a fan the row after the last one shown
    /// is the way to the file manager.
    property int current: -1
    onCurrentChanged: _choose()
    /// Which file that is: it stays selected wherever it goes, and no other one
    /// is instead of it.
    property string _chosen: ""
    /// The way to the file manager is selected. It stays so when files arrive
    /// and one of them gets its row.
    property bool managerSelected: false
    onAsFanChanged: {
        if (asFan || !managerSelected) return
        managerSelected = false
        current = -1
    }
    // Not fan.shown, which can be behind while the entries change.
    function _managerRow() { return Math.min(contents.count, fan.capacity) }
    function _choose() {
        managerSelected = asFan && current === _managerRow()
        _chosen = managerSelected ? "" : contents.token(current)
    }
    readonly property int lastRow: asFan ? fan.shown : contents.count - 1

    /// The folder takes long enough to tell.
    property bool late: false
    Timer {
        interval: 150
        running: DockStack.open && root.contents.loading
        onRunningChanged: if (running) root.late = false
        onTriggered: root.late = true
    }
    readonly property bool shown: DockStack.revealed && !_dragging && (late || _known)
    property bool _known: false
    property int _depth: 0

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    // Queued: width, height and the input region change together.
    onPreferredWidthChanged: Qt.callLater(_place)
    onPreferredHeightChanged: Qt.callLater(_place)
    onInputRectChanged: Qt.callLater(_place)

    function _place() { DockStack.placeAgain() }

    Connections {
        target: root.contents
        function onEntered(row) {
            root._settleView()
            root._typed = ""
            // Going in or back leaves something selected, opening does not.
            root.current = root._depth > 0 || root.contents.depth > 0 ? row : -1
            root._choose() // the same row can be another file
            root._depth = root.contents.depth
            if (row > 0) grid.show(row)
            else grid.showFirst()
            root._known = true
        }
        function onStateChanged() {
            if (!root.contents.loading) root.late = false
            if (root.contents.problem.length > 0) {
                root.asFan = false
                root._known = true
            }
        }
        function onChanged() {
            if (root.contents.count === 0) root.asFan = false
            if (root.managerSelected) {
                root.current = root._managerRow()
                return
            }
            const row = root.contents.rowOf(root._chosen)
            root.current = root.asFan && row >= root._managerRow() ? -1 : row
        }
    }
    Connections {
        target: DockStack
        function onOpenChanged() {
            if (DockStack.open) root.forceActiveFocus()
        }
        function onItemChanged() {
            if (DockStack.itemId === "") return
            root._dragging = false // opened again before it was hidden
            root._known = false
            root._depth = 0
            root.asFan = false
            root.current = -1
            root._choose()
            root._pointer = Qt.point(-1, -1)
        }
        // Out of the way of what is below; the dock takes files as well.
        function onDragStarted() { root._dragging = true }
        function onHidden() {
            if (DockStack.open) return
            root._dragging = false
            root._known = false
        }
    }

    // --- Actions ---

    function activate(row) {
        if (row < 0 || !DockStack.open) return
        if (row === current && managerSelected) DockStack.openInFileManager()
        else DockStack.activate(contents.token(row))
    }
    function back() {
        return contents.back()
    }

    // Entries moving under a resting pointer do not take the selection.
    property point _pointer: Qt.point(-1, -1)
    function hover(row, pointer) {
        if (Math.abs(pointer.x - _pointer.x) < 1 && Math.abs(pointer.y - _pointer.y) < 1) return
        _pointer = pointer
        current = row
    }

    property bool _dragging: false
    function dragOut(token, picture, hotSpot) {
        const spot = Qt.point(Math.max(0, Math.min(picture.width, hotSpot.x)), Math.max(0, Math.min(picture.height, hotSpot.y)))
        DockView.grabItemImage(picture, image => DockStack.dragOut(token, image, spot))
    }

    // --- Keyboard ---

    property string _typed: ""
    Timer {
        id: typingPause
        interval: 1000
        onTriggered: root._typed = ""
    }

    function select(row) {
        if (lastRow < 0) return
        current = Math.max(0, Math.min(lastRow, row))
        if (!asFan) grid.show(current)
        const name = managerSelected ? i18nc("@action:button", "Open in File Manager")
                                                    : contents.entry(current).display
        Accessible.announce(i18n("%1, %2 of %3", name, current + 1, lastRow + 1), Accessible.Polite)
    }

    focus: true
    Keys.onPressed: event => {
        const mirror = LayoutMirroring.enabled ? -1 : 1
        const line = asFan ? 1 : grid.columns
        const start = current < 0
        event.accepted = true
        switch (event.key) {
        case Qt.Key_Escape:
            DockStack.close()
            return
        case Qt.Key_Backspace:
            back()
            return
        case Qt.Key_Return:
        case Qt.Key_Enter:
            activate(current)
            return
        case Qt.Key_Home:
            select(0)
            return
        case Qt.Key_End:
            select(lastRow)
            return
        case Qt.Key_PageUp:
            select(current - line * (asFan ? 5 : grid.pageRows))
            return
        case Qt.Key_PageDown:
            select(start ? 0 : current + line * (asFan ? 5 : grid.pageRows))
            return
        case Qt.Key_Left:
        case Qt.Key_Right: {
            const forward = (event.key === Qt.Key_Right ? 1 : -1) * mirror
            if ((event.modifiers & Qt.AltModifier) || (asList && forward < 0))  {
                if (forward < 0) back()
            } else if (asList) {
                if (contents.entry(current).isDir) activate(current)
            } else if (!asFan) {
                select(start ? 0 : current + forward)
            }
            return
        }
        case Qt.Key_Up:
        case Qt.Key_Down: {
            // A fan at the bottom grows upwards.
            const down = (event.key === Qt.Key_Down) === (!asFan || fan.downwards)
            if (start) select(0)
            else if (current + (down ? line : -line) >= 0) select(current + (down ? line : -line))
            return
        }
        }
        if (event.text.length === 0 || event.text < " " || (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
            event.accepted = false
            return
        }
        // Typing a name goes to it; the same letter again goes on to the next.
        const again = _typed === event.text
        _typed = again ? _typed : _typed + event.text
        typingPause.restart()
        const found = contents.find(_typed, _typed.length === 1 ? current + 1 : Math.max(0, current))
        if (found >= 0 && found <= lastRow) select(found)
    }

    // --- Picture ---

    // 0 = closed, 1 = open
    property real reveal: shown ? 1 : 0
    Behavior on reveal {
        enabled: !root._dragging
        NumberAnimation {
            duration: root.shown ? Kirigami.Units.longDuration : root.closeDuration
            easing.type: root.shown ? Easing.OutCubic : Easing.InCubic
        }
    }

    // Beside the entries.
    MouseArea {
        x: root.inputRect.x
        y: root.inputRect.y
        width: root.inputRect.width
        height: root.inputRect.height
        onClicked: DockStack.close()
    }

    StackGrid {
        id: grid
        popup: root
        asList: root.asList
        x: root.popupRect.x
        y: root.popupRect.y
        width: root.popupRect.width
        height: root.popupRect.height
        visible: !root.asFan && (DockStack.open || root.reveal > 0)
        opacity: root.reveal
        // Grows out of the dock.
        transform: Translate {
            readonly property real distance: (1 - root.reveal) * Kirigami.Units.gridUnit
            x: DockView.edge === 2 ? -distance : DockView.edge === 3 ? distance : 0
            y: DockView.edge === 0 ? -distance : DockView.edge === 1 ? distance : 0
        }
        Accessible.role: Accessible.PopupMenu
        Accessible.name: root.contents.title
    }
    StackFan {
        id: fan
        popup: root
        x: root.popupRect.x
        y: root.popupRect.y
        width: root.popupRect.width
        height: root.popupRect.height
        visible: root.asFan && (DockStack.open || root.reveal > 0)
        progress: root.reveal
        // Near the left end of the screen the names have room on the right only.
        mirrored: DockStack.anchor < nameWidth + iconSize
        anchor: DockStack.anchor - x
        Accessible.role: Accessible.PopupMenu
        Accessible.name: root.contents.title
    }
}
