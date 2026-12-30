// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami

// Root of every settings page: a fixed header, the `stage` holding the page's
// primary settings and, below it, the scrolling groups (default children).
// Scrolling the groups shrinks the stage to a compact preview that stays
// pinned, so stages lay themselves out from their current size. See
// docs/settings-redesign-prd.md for the contract.
QQC2.Page {
    id: page

    /// One short sentence under the title.
    property string subtitle
    /// kcfg names of the page's settings: the scope of "Restore Defaults".
    property var settingKeys: []
    /// Short coaching line on the stage, shown until the first interaction.
    property string hint
    /// Optional switch turning the page's feature on and off.
    property Component mainSwitch: null
    property real stageHeight: Kirigami.Units.gridUnit * 20
    /// The most of the page that the stage takes, and its height once the
    /// groups are scrolled.
    property real stageShare: 0.55
    property real compactStageHeight: Kirigami.Units.gridUnit * 11
    property Component stage: null
    /// Rows of the inspector: { key, label, from, to, step, decimals, scale,
    /// suffix, enabled, disabledReason, description }.
    property var exactValues: []
    /// Settings whose control is hidden in some configurations: name ->
    /// { group, text }. While the control is hidden, a search for it marks
    /// `group` (a control or group name) and shows `text`, the reason.
    property var hiddenSettingHints: ({})
    /// The control of a setting is about to be looked for: unfold it now.
    signal highlightRequested(string name)
    /// Undo or redo is about to change settings (kcfg names) of this page.
    signal historyStepping(var keys)
    default property alias content: groups.data

    readonly property alias stageItem: stageLoader.item
    /// Height the hint takes at the stage's bottom. Constant after the hint
    /// has faded, so a stage inset by it does not move.
    readonly property real hintInset: hint.length > 0 ? hintPill.height + 2 * Kirigami.Units.largeSpacing : 0
    readonly property bool exactValuesShown: _window?.exactValuesShown ?? false
    /// The window is shown and not minimized: stage animations may run
    /// (a minimized window keeps animations ticking).
    readonly property bool windowActive: Window.window ? Window.window.visible && Window.window.visibility !== Window.Minimized : false
    readonly property color secondaryTextColor: Kirigami.ColorUtils.linearInterpolation(
        Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)

    readonly property var _window: Window.window
    readonly property Item _focusItem: Window.activeFocusItem

    readonly property real _columnWidth: Math.max(0, Math.min(Kirigami.Units.gridUnit * 46, body.width - Kirigami.Units.gridUnit * 3))
    /// Height of the stage while the page is not scrolled.
    readonly property real fullStageHeight: stage === null ? 0
        : Math.round(Math.min(stageHeight, Math.max(Kirigami.Units.gridUnit * 13, flick.height * stageShare)))
    readonly property real _compactStageHeight: Math.min(fullStageHeight, compactStageHeight)

    readonly property bool _inspectorOpen: exactValuesShown && exactValues.length > 0
    /// Width of the Exact Values inspector.
    readonly property real inspectorWidth: Kirigami.Units.gridUnit * 16
    // The page never gets narrower for the inspector: it takes the width the
    // window gained for it, or what a wide window has to spare beside the
    // full column, and covers the page with the rest.
    readonly property real _inspectorReserve: {
        if (exactValues.length === 0) {
            return 0
        }
        if (_window?.inspectorGrown) {
            return _window.inspectorRoom
        }
        return Math.max(0, Math.min(inspectorWidth, width - Kirigami.Units.gridUnit * 49)) * _inspectorProgress
    }
    property real _inspectorProgress: _inspectorOpen ? 1 : 0
    Behavior on _inspectorProgress {
        // A window that changes its width with the inspector is the motion.
        enabled: !(page._window?.inspectorGrown ?? false)
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
    }

    readonly property int _settingsRevision: SettingsWindow.revision
    property bool _completed: false
    property bool _interacted: false
    on_SettingsRevisionChanged: {
        if (_completed) {
            _interacted = true
        }
    }
    Component.onCompleted: _completed = true

    /// Focuses the inspector field of a DockSettings property. The window's
    /// focusExactValue() opens the inspector first.
    function focusExactValue(key) {
        inspector.focusField(key)
    }

    /// Scrolls to the control of the setting called @p name (its accessible
    /// name) and pulses a ring around it once. A hidden control is replaced
    /// by its entry in hiddenSettingHints; a setting that lives on the stage
    /// without a handle of its own marks the stage.
    function highlightSetting(name) {
        highlightRequested(name)
        pulse.stop()
        _highlightName = name
        _highlightTarget = null
        _highlightReason = ""
        highlightSteps.restart()
    }

    property string _highlightName
    property Item _highlightTarget: null
    property string _highlightReason

    // A page just opened is laid out by its first frames, and scrolling
    // changes the stage's size: look for the control, then measure it.
    FrameAnimation {
        id: highlightSteps

        onTriggered: {
            if (currentFrame === 2) {
                let target = page._settingItem(page._highlightName)
                const hidden = target ? undefined : page.hiddenSettingHints[page._highlightName]
                if (hidden) {
                    target = page._settingItem(hidden.group)
                    page._highlightReason = hidden.text
                }
                page._highlightTarget = target ?? (page.stage !== null ? stageFrame : null)
                if (!page._highlightTarget) {
                    stop()
                } else if (page._isInGroups(page._highlightTarget)) {
                    page.reveal(page._highlightTarget)
                } else {
                    flick.contentY = 0
                }
            } else if (currentFrame >= 4) {
                stop()
                if (page._highlightTarget) {
                    highlight.surround(page._highlightTarget)
                    pulse.restart()
                    if (page._highlightReason.length > 0) {
                        reasonLabel.Accessible.announce(page._highlightReason)
                    }
                }
            }
        }
    }

    // Matches the names the components are given. Reading Accessible.name of
    // arbitrary items would add each of them to the accessibility tree.
    function _settingItem(name) {
        const tests = [
            item => item instanceof SettingRow && item.text === name,
            item => item.settingName === name || (item instanceof ChoiceRow && item.name === name),
            item => item instanceof SettingsGroup && item.title === name
        ]
        for (const test of tests) {
            const found = _findItem(groups, test) ?? _findItem(stageLoader, test)
            if (found) {
                return found
            }
        }
        const pageSwitch = mainSwitchLoader.item
        if (pageSwitch && pageSwitch.Accessible.name === name) {
            return pageSwitch
        }
        return null
    }

    function _findItem(item, test) {
        if (!item.visible) {
            return null
        }
        if (test(item)) {
            return item
        }
        for (let i = 0; i < item.children.length; ++i) {
            const found = _findItem(item.children[i], test)
            if (found) {
                return found
            }
        }
        return null
    }

    function _isInGroups(item) {
        let ancestor = item
        while (ancestor && ancestor !== groups) {
            ancestor = ancestor.parent
        }
        return ancestor !== null
    }

    /// Scrolls an item of the groups into the part below the stage.
    function reveal(item) {
        const margin = Kirigami.Units.gridUnit
        const top = groups.y + item.mapToItem(groups, 0, 0).y
        const highest = top - _compactStageHeight - margin
        const lowest = top + item.height + margin - flick.height
        const limit = Math.max(0, flick.contentHeight - flick.height)
        flick.contentY = Math.max(0, Math.min(limit, highest, Math.max(lowest, flick.contentY)))
    }

    // Keyboard focus moving to a control outside the visible part scrolls it
    // into view; a press never does, the control is under the pointer.
    on_FocusItemChanged: {
        if (_focusItem && !pointer.active && _isInGroups(_focusItem)) {
            reveal(_focusItem)
        }
    }

    padding: 0
    // The window paints the background.
    background: null

    Item {
        id: body

        anchors.fill: parent
        anchors.rightMargin: page._inspectorReserve

        // Breeze moves the window on presses nothing accepts. Below the
        // header a near miss of a handle must not do that.
        MouseArea {
            anchors.top: flick.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
        }

        ColumnLayout {
            id: pageHeader

            anchors.top: parent.top
            anchors.topMargin: Kirigami.Units.gridUnit
            anchors.horizontalCenter: parent.horizontalCenter
            width: page._columnWidth
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    Layout.fillWidth: true
                    level: 1
                    text: page.title
                    elide: Text.ElideRight
                    // Explicit, so the title reads as the page title in every style.
                    font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.6
                    font.weight: Font.Bold
                    color: Kirigami.Theme.textColor
                }

                Loader {
                    id: mainSwitchLoader
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    active: page.mainSwitch !== null
                    visible: active
                    sourceComponent: page.mainSwitch
                }

                HeaderButton {
                    id: undoButton
                    visible: page.settingKeys.length > 0
                    enabled: SettingsWindow.canUndo
                    text: i18nc("@action:button", "Undo")
                    icon.name: "edit-undo-symbolic"
                    hoverText: {
                        const title = page._titleOfKeys(SettingsWindow.undoKeys)
                        return title.length > 0 ? i18nc("@info:tooltip %1 is a settings page", "Undo change in %1", title) : text
                    }
                    onClicked: page._window.undoChange()
                }

                HeaderButton {
                    visible: page.settingKeys.length > 0
                    enabled: SettingsWindow.canRedo
                    text: i18nc("@action:button", "Redo")
                    icon.name: "edit-redo-symbolic"
                    hoverText: {
                        const title = page._titleOfKeys(SettingsWindow.redoKeys)
                        return title.length > 0 ? i18nc("@info:tooltip %1 is a settings page", "Redo change in %1", title) : text
                    }
                    onClicked: page._window.redoChange()
                }

                // The theme's reset icon is Undo's arrow with a bar, so this
                // button draws its own. Without a text or an icon the style
                // paints the button's frame only.
                HeaderButton {
                    implicitWidth: undoButton.implicitWidth
                    implicitHeight: undoButton.implicitHeight
                    visible: page.settingKeys.length > 0
                    // The revision is read to evaluate this again after a change.
                    enabled: page._settingsRevision >= 0 && !SettingsWindow.isDefault(page.settingKeys)
                    Accessible.name: i18nc("@action:button", "Restore Defaults")
                    hoverText: i18nc("@info:tooltip", "Restore this page's defaults")
                    onClicked: SettingsWindow.restoreDefaults(page.settingKeys)

                    // A circle running back to its start, around a dot.
                    Shape {
                        id: resetArrow

                        readonly property real radius: Kirigami.Units.iconSizes.smallMedium * 0.32
                        readonly property real tip: width / 2 - radius * Math.SQRT1_2
                        readonly property real barb: radius * 0.6

                        anchors.centerIn: parent
                        width: Kirigami.Units.iconSizes.smallMedium
                        height: width
                        preferredRendererType: Shape.CurveRenderer

                        ShapePath {
                            strokeColor: Kirigami.Theme.textColor
                            strokeWidth: 1.25
                            fillColor: "transparent"
                            PathAngleArc {
                                centerX: resetArrow.width / 2
                                centerY: resetArrow.height / 2
                                radiusX: resetArrow.radius
                                radiusY: resetArrow.radius
                                startAngle: 225
                                sweepAngle: 300
                            }
                        }
                        ShapePath {
                            strokeColor: Kirigami.Theme.textColor
                            strokeWidth: 1.25
                            fillColor: "transparent"
                            joinStyle: ShapePath.MiterJoin
                            startX: resetArrow.tip
                            startY: resetArrow.tip - resetArrow.barb
                            PathLine { x: resetArrow.tip; y: resetArrow.tip }
                            PathLine { x: resetArrow.tip + resetArrow.barb; y: resetArrow.tip }
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: 3
                            height: 3
                            radius: 1.5
                            color: Kirigami.Theme.textColor
                        }
                    }
                }

                HeaderButton {
                    id: exactValuesButton
                    visible: page.exactValues.length > 0
                    text: i18n("Exact Values")
                    icon.name: "configure-symbolic"
                    display: QQC2.AbstractButton.TextBesideIcon
                    hoverText: i18nc("@info:tooltip", "Show the numbers (Ctrl+E)")
                    checkable: true
                    checked: page.exactValuesShown
                    onToggled: {
                        const shown = exactValuesButton.checked
                        exactValuesButton.checked = Qt.binding(() => page.exactValuesShown)
                        page._setExactValuesShown(shown)
                    }
                }
            }

            QQC2.Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: page.subtitle
                wrapMode: Text.Wrap
                color: page.secondaryTextColor
            }
        }

        // Tab follows the order of declaration, so the stage comes before the
        // groups and is raised above them with z.

        // Hides the groups passing under the pinned stage and keeps the
        // pointer from reaching them; the wheel still scrolls.
        Rectangle {
            z: 1
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: flick.top
            anchors.bottom: stageFrame.bottom
            anchors.bottomMargin: -Kirigami.Units.largeSpacing
            visible: page.stage !== null
            color: Kirigami.Theme.backgroundColor

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                hoverEnabled: true
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
                opacity: flick.contentY > page.fullStageHeight - page._compactStageHeight ? 1 : 0
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration }
                }
            }
        }

        Item {
            id: stageFrame

            readonly property real radius: 14

            z: 1

            anchors.top: flick.top
            anchors.horizontalCenter: parent.horizontalCenter
            width: page._columnWidth
            height: Math.max(page._compactStageHeight, page.fullStageHeight - Math.max(0, Math.round(flick.contentY)))
            visible: page.stage !== null

            Kirigami.ShadowedRectangle {
                anchors.fill: parent
                radius: stageFrame.radius
                color: Kirigami.Theme.alternateBackgroundColor
                shadow.size: Kirigami.Units.gridUnit * 0.75
                shadow.yOffset: 2
                shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4.0), 0.3)
            }

            Item {
                anchors.fill: parent
                layer.enabled: stageFrame.visible
                layer.effect: MultiEffect {
                    autoPaddingEnabled: false
                    maskEnabled: true
                    maskSource: stageMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }

                Loader {
                    id: stageLoader
                    anchors.fill: parent
                    active: page.stage !== null
                    sourceComponent: page.stage
                }
            }

            Rectangle {
                id: stageMask
                anchors.fill: parent
                radius: stageFrame.radius
                visible: false
                layer.enabled: true
            }

            Rectangle {
                anchors.fill: parent
                radius: stageFrame.radius
                color: "transparent"
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
            }

            Rectangle {
                id: hintPill

                readonly property bool shown: page.hint.length > 0 && !page._interacted && flick.contentY <= 0

                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Kirigami.Units.largeSpacing
                width: Math.min(hintLabel.implicitWidth + Kirigami.Units.largeSpacing * 3, parent.width - Kirigami.Units.gridUnit * 2)
                height: hintLabel.implicitHeight + Kirigami.Units.smallSpacing * 2
                radius: height / 2
                color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.82)
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.1)
                opacity: shown ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.longDuration }
                }

                QQC2.Label {
                    id: hintLabel
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - Kirigami.Units.largeSpacing * 2)
                    text: page.hint
                    elide: Text.ElideRight
                    font: Kirigami.Theme.smallFont
                    color: Kirigami.Theme.textColor
                }
            }
        }

        // The stage lies over the top of the scrolling area: the content
        // starts below the full stage and pushes it together while scrolling.
        Flickable {
            id: flick

            anchors.top: pageHeader.bottom
            anchors.topMargin: Kirigami.Units.gridUnit
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            clip: true
            contentWidth: width
            contentHeight: groups.y + groups.height + Kirigami.Units.gridUnit * 2
            boundsBehavior: Flickable.StopAtBounds
            // Mouse drags belong to the handles and tracks.
            interactive: Kirigami.Settings.hasTransientTouchInput

            QQC2.ScrollBar.vertical: scrollBar

            Kirigami.WheelHandler {
                target: flick
            }

            ColumnLayout {
                id: groups
                x: Math.round((flick.width - width) / 2)
                y: page.stage === null ? 0 : page.fullStageHeight + Kirigami.Units.gridUnit
                width: page._columnWidth
                spacing: Math.round(Kirigami.Units.gridUnit * 1.25)
            }
        }

        QuietScrollBar {
            id: scrollBar
            anchors.top: stageFrame.bottom
            anchors.right: parent.right
            anchors.bottom: parent.bottom
        }

        // Ring around the setting a search result points at.
        Rectangle {
            id: highlight

            function surround(item) {
                const margin = Kirigami.Units.smallSpacing
                // Inside the scrolling content it moves with the setting.
                parent = page._isInGroups(item) ? flick.contentItem : body
                const area = item.mapToItem(parent, 0, 0, item.width, item.height)
                x = area.x - margin
                y = area.y - margin
                width = area.width + 2 * margin
                height = area.height + 2 * margin
            }

            z: 1
            visible: opacity > 0
            opacity: 0
            radius: 12
            color: Qt.alpha(Kirigami.Theme.highlightColor, 0.12)
            border.width: 2
            border.color: Kirigami.Theme.highlightColor

            // Why the setting itself is not there, on the ring's lower edge.
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.bottom
                width: reasonLabel.width + Kirigami.Units.largeSpacing * 3
                height: reasonLabel.height + Kirigami.Units.smallSpacing * 2
                radius: Math.min(height / 2, 12)
                visible: page._highlightReason.length > 0
                color: Kirigami.Theme.backgroundColor
                border.width: 1
                border.color: Kirigami.Theme.highlightColor

                QQC2.Label {
                    id: reasonLabel
                    anchors.centerIn: parent
                    // A stage handle's ring is narrower than a line of text.
                    width: Math.min(implicitWidth, Math.max(highlight.width, Kirigami.Units.gridUnit * 16) - Kirigami.Units.gridUnit * 3)
                    text: page._highlightReason
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    color: Kirigami.Theme.textColor
                }
            }

            SequentialAnimation {
                id: pulse

                onStopped: highlight.opacity = 0

                NumberAnimation {
                    target: highlight
                    property: "opacity"
                    to: 1
                    duration: Kirigami.Units.longDuration
                    easing.type: Easing.OutCubic
                }
                // Long enough to read the reason, if there is one.
                PauseAnimation { duration: page._highlightReason.length > 0 ? 4000 : 900 }
                NumberAnimation {
                    target: highlight
                    property: "opacity"
                    to: 0
                    duration: Kirigami.Units.veryLongDuration
                    easing.type: Easing.InOutQuad
                }
            }
        }
    }

    ExactValuesPanel {
        id: inspector
        x: page.width - width * page._inspectorProgress
        width: page.inspectorWidth
        height: page.height
        visible: page._inspectorOpen || page._inspectorProgress > 0
        exactValues: page.exactValues
        onCloseRequested: page._setExactValuesShown(false)
    }

    // On top of everything, so its passive grab sees every press before the
    // control below takes it.
    Item {
        anchors.fill: parent

        PointHandler {
            id: pointer
            acceptedButtons: Qt.AllButtons
            onActiveChanged: {
                if (active) {
                    page._interacted = true
                }
            }
        }
    }

    function _titleOfKeys(keys) {
        return _window?.pageTitleForKeys ? _window.pageTitleForKeys(keys) : ""
    }

    function _setExactValuesShown(shown) {
        if (_window?.setExactValuesShown) {
            _window.setExactValuesShown(shown)
        }
    }

    component HeaderButton: QQC2.ToolButton {
        property string hoverText: text

        display: QQC2.AbstractButton.IconOnly
        Accessible.name: text
        Accessible.description: hoverText !== text ? hoverText : ""
        QQC2.ToolTip.text: hoverText
        QQC2.ToolTip.visible: hovered && hoverText.length > 0
        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
}
