// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * App menu popup: search field, categories and the application grid.
 *
 * Loaded into a layer-shell surface with keyboard focus (AppMenuController).
 * The search field keeps the focus while the arrow keys move the selection in
 * the grid, so typing always searches.
 */
Item {
    id: root

    // C++ singletons of this dock: AppMenu, DockView

    // Read by AppMenuController to place the surface.
    readonly property int preferredWidth: Kirigami.Units.gridUnit * 40
    // Five full rows of applications
    readonly property int preferredHeight: searchField.implicitHeight + grid.cellHeight * 5
        + Kirigami.Units.largeSpacing * 3 + popup.border.width * 2
    readonly property int shadowExtent: Kirigami.Units.gridUnit
    readonly property int dockGap: Kirigami.Units.largeSpacing
    // The surface is unmapped after this time.
    readonly property int closeDuration: Kirigami.Units.shortDuration

    readonly property bool searching: searchField.query.length > 0
    // The selection was moved by key: it may scroll the grid. A hovered cell
    // never does, the grid would move away under the pointer.
    property bool keyboardSelection: true
    // Delegates beyond the visible rows wait until the menu is on screen.
    property bool settled: false

    LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    function reset() {
        searchField.clear()
        AppMenu.model.category = 0
        selectFirst()
        categoryList.positionViewAtBeginning()
    }

    function selectFirst() {
        grid.currentIndex = grid.count > 0 ? 0 : -1
        grid.positionViewAtBeginning()
    }

    function select(index) {
        if (grid.count === 0) return
        keyboardSelection = true
        grid.currentIndex = Math.max(0, Math.min(grid.count - 1, index))
        announceSelection()
    }

    function announceSelection() {
        const item = grid.currentItem
        if (item)
            Accessible.announce(i18n("%1, %2 of %3", item.display, grid.currentIndex + 1, grid.count), Accessible.Polite)
    }

    function launch(index) {
        if (index < 0 || !AppMenu.open) return
        const item = grid.itemAtIndex(index)
        if (item)
            Accessible.announce(i18n("Starting %1", item.display), Accessible.Assertive)
        AppMenu.launch(index)
    }

    function showContextMenu(index, x, y) {
        if (index >= 0)
            AppMenu.showContextMenu(index, x, y)
    }

    function selectCategory(index) {
        searchField.clear()
        AppMenu.model.category = Math.max(0, Math.min(categoryList.count - 1, index))
    }

    // Keys shared by the search field and the category list.
    function handleKey(event) {
        if (event.key === Qt.Key_Escape) {
            // As in Plasma's launcher: a search is cleared first
            if (searching)
                searchField.clear()
            else if (!AppMenu.mayMissSearch())
                AppMenu.close()
        } else {
            return false
        }
        event.accepted = true
        return true
    }

    // Shortcuts, as the text field would open its own menu for these keys.
    Shortcut {
        sequences: ["Menu", "Shift+F10"]
        enabled: AppMenu.open
        onActivated: {
            const item = grid.currentItem
            if (item && !AppMenu.mayMissSearch()) {
                const pos = item.mapToItem(root, item.width / 2, item.height / 2)
                root.showContextMenu(grid.currentIndex, pos.x, pos.y)
            }
        }
    }

    Connections {
        target: AppMenu
        function onOpenChanged() {
            if (!AppMenu.open) return
            // Opened again while still closing, it was never hidden.
            root.reset()
            searchField.forceActiveFocus()
        }
        // Prepared while hidden, so that the next open has nothing to do.
        function onHidden() { root.reset() }
        function onRevealedChanged() {
            if (AppMenu.revealed)
                root.settled = true
        }
    }

    Connections {
        target: AppMenu.model
        function onModelReset() {
            root.keyboardSelection = true
            root.selectFirst()
        }
    }

    Component.onCompleted: {
        searchField.forceActiveFocus()
        selectFirst()
    }

    Kirigami.ShadowedRectangle {
        id: popup

        Kirigami.Theme.colorSet: Kirigami.Theme.Window
        Kirigami.Theme.inherit: false

        // 0 = closed, 1 = open
        property real reveal: AppMenu.revealed ? 1.0 : 0.0
        Behavior on reveal {
            NumberAnimation {
                id: revealAnimation
                duration: AppMenu.revealed ? Kirigami.Units.longDuration : root.closeDuration
                easing.type: AppMenu.revealed ? Easing.OutCubic : Easing.InCubic
            }
        }
        x: AppMenu.popupRect.x
        y: AppMenu.popupRect.y
        width: AppMenu.popupRect.width
        height: AppMenu.popupRect.height
        radius: Math.min(DockSettings.cornerRadius, Kirigami.Units.gridUnit)
        color: Kirigami.Theme.backgroundColor
        border.width: 1
        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.2)
        shadow.size: root.shadowExtent
        shadow.yOffset: 2
        shadow.color: Qt.alpha("black", 0.35)

        // Grows out of the dock.
        opacity: reveal
        transform: Translate {
            readonly property real distance: (1 - popup.reveal) * Kirigami.Units.gridUnit
            x: DockView.edge === 2 ? -distance : DockView.edge === 3 ? distance : 0
            y: DockView.edge === 0 ? -distance : DockView.edge === 1 ? distance : 0
        }

        Accessible.role: Accessible.PopupMenu
        Accessible.name: i18n("App Menu")

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: Kirigami.Units.largeSpacing + popup.border.width
            spacing: Kirigami.Units.largeSpacing

            Kirigami.SearchField {
                id: searchField
                objectName: "appMenuSearchField"

                // Text still being composed by an input method searches too.
                readonly property string query: text.slice(0, cursorPosition) + preeditText + text.slice(cursorPosition)
                onQueryChanged: AppMenu.model.searchText = query

                // Blinks for a while after the last edit, then rests lit: an
                // open but unused menu draws nothing.
                property bool cursorLit: true
                property int blinks: 0
                function wakeCursor() {
                    blinks = 0
                    cursorLit = true
                    if (cursorBlink.running) cursorBlink.restart()
                }
                onCursorRectangleChanged: wakeCursor()
                onCursorVisibleChanged: wakeCursor()
                cursorDelegate: Rectangle {
                    width: 1
                    color: searchField.color
                    visible: searchField.cursorVisible && searchField.cursorLit
                }
                Timer {
                    id: cursorBlink
                    interval: Application.styleHints.cursorFlashTime / 2
                    running: AppMenu.open && searchField.cursorVisible && interval > 0 && searchField.blinks < 20
                    repeat: true
                    onTriggered: {
                        searchField.blinks++
                        searchField.cursorLit = searchField.blinks % 2 === 0
                    }
                }

                Layout.fillWidth: true
                placeholderText: i18n("Search applications…")
                Accessible.name: i18n("Search applications")
                autoAccept: false
                // Always focused: no Ctrl+F hint
                focusSequence: ""
                QQC2.ToolTip.visible: false
                background: Rectangle {
                    radius: height / 2
                    color: Qt.alpha(Kirigami.Theme.textColor, searchField.hovered ? 0.1 : 0.07)
                    border.width: searchField.activeFocus ? 2 : 0
                    border.color: Kirigami.Theme.focusColor
                }

                Keys.onPressed: event => {
                    if (root.handleKey(event)) return
                    // Selecting text and moving by word stay with the field
                    if (event.modifiers & ~Qt.KeypadModifier) return
                    const forward = LayoutMirroring.enabled ? -1 : 1
                    const page = Math.max(1, Math.floor(grid.height / grid.cellHeight)) * grid.columns
                    const current = grid.currentIndex
                    switch (event.key) {
                    case Qt.Key_Left:
                        root.select(current - forward)
                        break
                    case Qt.Key_Right:
                        root.select(current + forward)
                        break
                    case Qt.Key_Up:
                        if (current >= grid.columns)
                            root.select(current - grid.columns)
                        break
                    case Qt.Key_Down:
                        // Into a shorter last row as well
                        if (Math.floor(current / grid.columns) < Math.floor((grid.count - 1) / grid.columns))
                            root.select(current + grid.columns)
                        break
                    case Qt.Key_PageUp:
                        root.select(current - page)
                        break
                    case Qt.Key_PageDown:
                        root.select(current + page)
                        break
                    case Qt.Key_Home:
                        if (root.searching) return
                        root.select(0)
                        break
                    case Qt.Key_End:
                        if (root.searching) return
                        root.select(grid.count - 1)
                        break
                    case Qt.Key_Return:
                    case Qt.Key_Enter:
                        if (!AppMenu.mayMissSearch())
                            root.launch(current)
                        break
                    case Qt.Key_Tab:
                        categoryList.forceActiveFocus(Qt.TabFocusReason)
                        break
                    default:
                        return
                    }
                    event.accepted = true
                }
                Keys.onBacktabPressed: categoryList.forceActiveFocus(Qt.BacktabFocusReason)
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: Kirigami.Units.largeSpacing

                QQC2.ScrollView {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                    Layout.fillHeight: true
                    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                    ListView {
                        id: categoryList
                        clip: true
                        model: AppMenu.model.categories
                        // Searching looks through all applications
                        currentIndex: root.searching ? 0 : AppMenu.model.category
                        keyNavigationEnabled: false
                        highlightMoveDuration: Kirigami.Units.shortDuration
                        Accessible.role: Accessible.List
                        Accessible.name: i18n("Categories")

                        Keys.onPressed: event => {
                            if (root.handleKey(event)) return
                            switch (event.key) {
                            case Qt.Key_Up:
                                root.selectCategory(currentIndex - 1)
                                break
                            case Qt.Key_Down:
                                root.selectCategory(currentIndex + 1)
                                break
                            case Qt.Key_Home:
                                root.selectCategory(0)
                                break
                            case Qt.Key_End:
                                root.selectCategory(count - 1)
                                break
                            case Qt.Key_Tab:
                            case Qt.Key_Backtab:
                            case Qt.Key_Return:
                            case Qt.Key_Enter:
                            case Qt.Key_Left:
                            case Qt.Key_Right:
                                searchField.forceActiveFocus(Qt.TabFocusReason)
                                break
                            default:
                                // Typing searches from here as well
                                if (event.text.length === 0 || event.text < " "
                                        || (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)))
                                    return
                                searchField.forceActiveFocus()
                                searchField.insert(searchField.length, event.text)
                            }
                            event.accepted = true
                        }

                        delegate: Item {
                            id: category
                            required property var modelData
                            required property int index
                            readonly property bool selected: ListView.isCurrentItem

                            width: ListView.view.width
                            height: Math.round(Kirigami.Units.gridUnit * 1.8)

                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.name
                            Accessible.selectable: true
                            Accessible.selected: selected
                            Accessible.focusable: true
                            Accessible.focused: selected && categoryList.activeFocus
                            Accessible.onPressAction: root.selectCategory(index)

                            Kirigami.Theme.colorSet: selected ? Kirigami.Theme.Selection : Kirigami.Theme.Window
                            Kirigami.Theme.inherit: false

                            Rectangle {
                                anchors.fill: parent
                                anchors.topMargin: 1
                                anchors.bottomMargin: 1
                                radius: Kirigami.Units.cornerRadius
                                color: category.selected ? Kirigami.Theme.backgroundColor
                                    : Qt.alpha(Kirigami.Theme.textColor, categoryMouse.containsMouse ? 0.07 : 0)
                                border.width: category.selected && categoryList.activeFocus ? 2 : 0
                                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.8)
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Kirigami.Units.largeSpacing
                                anchors.rightMargin: Kirigami.Units.largeSpacing
                                spacing: Kirigami.Units.largeSpacing

                                Kirigami.Icon {
                                    Layout.preferredWidth: Kirigami.Units.iconSizes.smallMedium
                                    Layout.preferredHeight: Kirigami.Units.iconSizes.smallMedium
                                    source: category.modelData.icon
                                    fallback: "applications-other"
                                    animated: false
                                    Accessible.ignored: true
                                }
                                QQC2.Label {
                                    Layout.fillWidth: true
                                    text: category.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    Accessible.ignored: true
                                }
                            }

                            MouseArea {
                                id: categoryMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: {
                                    root.selectCategory(category.index)
                                    searchField.forceActiveFocus()
                                }
                            }
                        }
                    }
                }

                Kirigami.Separator {
                    Layout.fillHeight: true
                }

                QQC2.ScrollView {
                    id: gridScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                    GridView {
                        id: grid
                        objectName: "appMenuGrid"

                        // Leaves room for the scroll bar also while there is
                        // none: cells keep their place from search to search.
                        readonly property real usableWidth: gridScroll.width - gridScroll.QQC2.ScrollBar.vertical.implicitWidth
                        readonly property int columns: Math.max(1, Math.floor(usableWidth / (Kirigami.Units.gridUnit * 5.4)))

                        clip: true
                        model: AppMenu.model
                        cellWidth: Math.floor(usableWidth / columns)
                        cellHeight: Kirigami.Units.iconSizes.large + labelMetrics.height * 2 + Kirigami.Units.largeSpacing * 3
                        reuseItems: true
                        cacheBuffer: root.settled ? cellHeight * 2 : 0
                        keyNavigationEnabled: false
                        highlightFollowsCurrentItem: root.keyboardSelection
                        highlightMoveDuration: Kirigami.Units.shortDuration
                        boundsBehavior: Flickable.StopAtBounds
                        Accessible.role: Accessible.List
                        Accessible.name: i18n("Applications")

                        // Last pointer position over the grid: cells moving
                        // under a resting pointer must not take the selection.
                        property point pointerPos: Qt.point(-1, -1)

                        delegate: Item {
                            id: app
                            required property int index
                            required property string display
                            required property string iconName
                            required property string description
                            readonly property bool current: GridView.isCurrentItem

                            width: grid.cellWidth
                            height: grid.cellHeight

                            Accessible.role: Accessible.ListItem
                            Accessible.name: display
                            Accessible.description: description
                            Accessible.selectable: true
                            Accessible.selected: current
                            Accessible.focusable: true
                            Accessible.focused: current && searchField.activeFocus
                            Accessible.onPressAction: root.launch(index)

                            Rectangle {
                                anchors.fill: parent
                                anchors.margins: 2
                                radius: Kirigami.Units.cornerRadius
                                visible: app.current
                                color: Qt.alpha(Kirigami.Theme.highlightColor, appMouse.pressed ? 0.4 : 0.22)
                                border.width: 1
                                border.color: Qt.alpha(Kirigami.Theme.highlightColor, 0.7)
                            }

                            Kirigami.Icon {
                                id: appIcon
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: Kirigami.Units.largeSpacing
                                width: Kirigami.Units.iconSizes.large
                                height: width
                                source: app.iconName
                                fallback: "application-x-executable"
                                animated: false
                                Accessible.ignored: true
                            }

                            QQC2.Label {
                                anchors {
                                    left: parent.left
                                    right: parent.right
                                    top: appIcon.bottom
                                    margins: Kirigami.Units.smallSpacing * 1.5
                                }
                                text: app.display
                                textFormat: Text.PlainText
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                                Accessible.ignored: true
                            }

                            MouseArea {
                                id: appMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                function takeSelection() {
                                    root.keyboardSelection = false
                                    grid.currentIndex = app.index
                                }
                                onPositionChanged: mouse => {
                                    const pos = mapToItem(gridScroll, mouse.x, mouse.y)
                                    if (Math.abs(pos.x - grid.pointerPos.x) < 1 && Math.abs(pos.y - grid.pointerPos.y) < 1) return
                                    grid.pointerPos = pos
                                    takeSelection()
                                }
                                onPressed: takeSelection()
                                onClicked: mouse => {
                                    if (mouse.button === Qt.RightButton) {
                                        const pos = mapToItem(root, mouse.x, mouse.y)
                                        root.showContextMenu(app.index, pos.x, pos.y)
                                    } else {
                                        root.launch(app.index)
                                    }
                                }
                            }
                        }

                        FontMetrics {
                            id: labelMetrics
                            font: Kirigami.Theme.defaultFont
                        }

                        Kirigami.PlaceholderMessage {
                            parent: gridScroll
                            anchors.centerIn: parent
                            width: parent.width - Kirigami.Units.gridUnit * 4
                            visible: grid.count === 0
                            icon.name: "edit-none"
                            text: i18n("No matching applications")
                        }
                    }
                }
            }
        }
    }
}
