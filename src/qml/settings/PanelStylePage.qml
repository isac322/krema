// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.formcard as FormCard
import com.bhyoo.krema 1.0

SettingsPage {
    id: page
    title: i18n("Panel Style")
    subtitle: i18n("Background style, opacity, tint and dock sections")

    // Background style indices (BackgroundStyleType): 0 Panel Inherit,
    // 1 Transparent, 2 Tinted, 3 Acrylic.
    readonly property var styleNames: [
        i18n("Panel Inherit"),
        i18n("Transparent"),
        i18n("Tinted"),
        i18n("Acrylic")
    ]
    readonly property var styleDescriptions: [
        i18n("Matches the Plasma panel"),
        i18n("No background"),
        i18n("Custom color overlay"),
        i18n("Frosted glass blur")
    ]

    // --- Stage: the desktop with the dock in its current style ---

    stage: Component {
        Item {
            implicitHeight: stage.implicitHeight

            DesktopStage {
                id: stage

                readonly property real coverUnit: Math.max(width / screenSize.width, height / screenSize.height)

                anchors.fill: parent
                active: page.windowActive
                // Zoomed in a little around the dock, shrunk when a large
                // dock would not fit along its edge.
                unit: Math.max(coverUnit, Math.min(framingUnit,
                    0.85 * (dock.vertical ? height : width) / dock.restLengthReal))

                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Dock preview")
                Accessible.description: i18n("Sample dock showing the panel background style, opacity and tint")

                MiniDock {
                    id: dock
                    unit: stage.unit
                    edge: stage.edge
                    backdrop: stage.backdrop
                    active: stage.active
                }
            }
        }
    }

    // Picker thumbnail: the desktop cropped around a dock drawn in one
    // background style. MiniDock renders Panel Inherit and Acrylic as
    // blurred wallpaper under a tinted panel, so `backdrop` is required.
    component StyleTile: DesktopStage {
        id: tile

        property int styleIndex: 0

        readonly property real coverUnit: Math.max(width / screenSize.width, height / screenSize.height)

        anchors.fill: parent
        elevated: false
        radius: 0
        active: page.windowActive
        // Fit the resting dock along the edge and the zoomed icons across it.
        unit: Math.max(coverUnit, Math.min(
            0.85 * (styleDock.vertical ? height : width) / styleDock.restLengthReal,
            0.7 * (styleDock.vertical ? width : height)
                / (styleDock.iconSize * Math.max(1.0, styleDock.maxZoomFactor) + 2 * Kirigami.Units.largeSpacing + 8)))
        Accessible.ignored: true

        MiniDock {
            id: styleDock
            unit: tile.unit
            edge: tile.edge
            backdrop: tile.backdrop
            active: tile.active
            backgroundStyle: tile.styleIndex
        }
    }

    // --- Style card picker ---
    FormCard.FormHeader {
        title: i18n("Background")
    }

    FormCard.FormCard {
        FormCard.AbstractFormDelegate {
            id: stylePicker
            background: null
            // The cards are the focusable controls; the wrapper only groups them.
            focusPolicy: Qt.NoFocus
            Accessible.role: Accessible.Grouping
            Accessible.name: i18n("Style")

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    text: i18n("Style")
                    wrapMode: Text.Wrap
                    color: stylePicker.enabled ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
                    Accessible.ignored: true
                }

                GridLayout {
                    Layout.fillWidth: true
                    columns: Math.max(1, Math.min(4, Math.floor(width / (Kirigami.Units.gridUnit * 9))))
                    columnSpacing: Kirigami.Units.largeSpacing
                    rowSpacing: Kirigami.Units.largeSpacing

                    Repeater {
                        model: 4

                        ChoiceCard {
                            id: styleCard
                            required property int index

                            Layout.fillWidth: true
                            text: page.styleNames[index]
                            description: page.styleDescriptions[index]
                            available: SettingsWindow.isStyleAvailable(index)
                            unavailableReason: i18n("Unavailable: not supported in this session")
                            previewHeight: Kirigami.Units.gridUnit * 4.5

                            Binding {
                                target: styleCard
                                property: "checked"
                                value: DockSettings.backgroundStyle === styleCard.index
                            }
                            onChosen: DockSettings.backgroundStyle = index

                            StyleTile {
                                styleIndex: styleCard.index
                            }
                        }
                    }
                }
            }
        }
    }

    // --- Controls for the selected style (none for Transparent) ---
    FormCard.FormCard {
        visible: DockSettings.backgroundStyle !== 1

        // Opacity (hidden for Transparent only)
        SliderDelegate {
            text: i18n("Opacity")
            from: 0; to: 100; stepSize: 5
            value: Math.round(DockSettings.backgroundOpacity * 100)
            valueText: i18nc("@label percentage", "%1%", value)
            onMoved: (value) => DockSettings.backgroundOpacity = value / 100
        }

        FormCard.FormDelegateSeparator {
            visible: DockSettings.backgroundStyle === 2  // Tinted
        }

        // Use system color (Tinted only)
        FormCard.FormSwitchDelegate {
            visible: DockSettings.backgroundStyle === 2
            text: i18n("Use system color")
            description: i18n("Use the system header color instead of a custom tint color")
            checked: DockSettings.useSystemColor
            onToggled: DockSettings.useSystemColor = checked
        }

        FormCard.FormDelegateSeparator {
            visible: DockSettings.backgroundStyle === 2 && !DockSettings.useSystemColor
        }

        // Tint color (Tinted with custom color)
        FormCard.AbstractFormDelegate {
            id: tintDelegate
            visible: DockSettings.backgroundStyle === 2 && !DockSettings.useSystemColor
            background: null
            // The swatch is the focusable, accessible control; clicking the
            // row opens the same dialog.
            focusPolicy: Qt.NoFocus
            Accessible.ignored: true
            onClicked: tintSwatch.clicked()
            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.Label {
                    Layout.fillWidth: true
                    text: i18n("Tint color")
                    elide: Text.ElideRight
                    color: tintDelegate.enabled ? Kirigami.Theme.textColor : Kirigami.Theme.disabledTextColor
                    Accessible.ignored: true
                }

                ColorSwatchButton {
                    id: tintSwatch
                    accessibleName: i18n("Tint color")
                    dialogTitle: i18n("Choose tint color")
                    color: DockSettings.tintColor
                    onPicked: (color) => DockSettings.tintColor = color.toString()
                }
            }
        }

        FormCard.FormDelegateSeparator {
            // Use accent color: Panel Inherit, Acrylic, or Tinted + system color
            visible: DockSettings.backgroundStyle !== 2 || DockSettings.useSystemColor
        }

        FormCard.FormSwitchDelegate {
            visible: DockSettings.backgroundStyle !== 1
                     && (DockSettings.backgroundStyle !== 2 || DockSettings.useSystemColor)
            text: i18n("Use accent color")
            description: i18n("Use the system accent color instead of the default panel color")
            checked: DockSettings.useAccentColor
            onToggled: DockSettings.useAccentColor = checked
        }
    }

    // --- Dock Sections ---
    FormCard.FormHeader {
        title: i18n("Dock Sections")
    }

    FormCard.FormCard {
        FormCard.AbstractFormDelegate {
            background: null
            hoverEnabled: false
            focusPolicy: Qt.NoFocus

            contentItem: Item {
                implicitHeight: sectionsStage.implicitHeight

                DesktopStage {
                    id: sectionsStage
                    readonly property real coverUnit: Math.max(width / screenSize.width, height / screenSize.height)
                    anchors.fill: parent
                    maximumHeight: Kirigami.Units.gridUnit * 8.5
                    active: page.windowActive
                    unit: Math.max(coverUnit, Math.min(framingUnit,
                        0.88 * (sectionsDock.vertical ? height : width) / sectionsDock.restLengthReal))

                    Accessible.role: Accessible.Graphic
                    Accessible.name: i18n("Dock sections preview")

                    MiniDock {
                        id: sectionsDock
                        unit: sectionsStage.unit
                        edge: 1
                        backdrop: sectionsStage.backdrop
                        active: sectionsStage.active
                        showSections: true
                        interactive: true
                    }
                }

                // Quick interactive toggles on the stage so users can toggle
                // each dock section directly while hovering the miniature dock.
                Rectangle {
                    anchors.top: parent.top
                    anchors.right: parent.right
                    anchors.margins: Kirigami.Units.largeSpacing
                    implicitWidth: sectionPillsRow.implicitWidth + Kirigami.Units.smallSpacing * 2
                    implicitHeight: sectionPillsRow.implicitHeight + Kirigami.Units.smallSpacing
                    radius: height / 2
                    Kirigami.Theme.colorSet: Kirigami.Theme.Window
                    Kirigami.Theme.inherit: false
                    color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.92)
                    border.width: 1
                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)

                    RowLayout {
                        id: sectionPillsRow
                        anchors.centerIn: parent
                        spacing: Kirigami.Units.smallSpacing / 2

                        Repeater {
                            model: [
                                { key: "split", label: i18nc("@action:button", "Split") },
                                { key: "recent", label: i18nc("@action:button", "Recent") },
                                { key: "minimized", label: i18nc("@action:button", "Minimized") },
                                { key: "trash", label: i18nc("@action:button", "Trash") },
                            ]
                            delegate: QQC2.AbstractButton {
                                id: sectionPill
                                required property var modelData
                                checkable: true
                                checked: modelData.key === "split" ? DockSettings.separateLaunchers
                                    : modelData.key === "recent" ? DockSettings.showRecentApps
                                    : modelData.key === "minimized" ? DockSettings.showMinimizedWindows
                                    : DockSettings.showTrash
                                implicitWidth: pillLabel.implicitWidth + Kirigami.Units.mediumSpacing * 2
                                implicitHeight: pillLabel.implicitHeight + Kirigami.Units.smallSpacing
                                Accessible.name: modelData.label
                                onToggled: {
                                    if (modelData.key === "split") DockSettings.separateLaunchers = checked
                                    else if (modelData.key === "recent") DockSettings.showRecentApps = checked
                                    else if (modelData.key === "minimized") DockSettings.showMinimizedWindows = checked
                                    else if (modelData.key === "trash") DockSettings.showTrash = checked
                                }
                                background: Rectangle {
                                    radius: height / 2
                                    color: sectionPill.checked
                                        ? Qt.alpha(Kirigami.Theme.highlightColor, sectionPill.hovered ? 0.28 : 0.20)
                                        : (sectionPill.hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.08) : "transparent")
                                    border.width: sectionPill.checked ? 1 : 0
                                    border.color: Kirigami.Theme.highlightColor
                                }
                                contentItem: QQC2.Label {
                                    id: pillLabel
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    text: sectionPill.modelData.label
                                    font.pointSize: Kirigami.Theme.smallFont.pointSize
                                    color: sectionPill.checked ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor
                                    Accessible.ignored: true
                                }
                            }
                        }
                    }
                }
            }
        }

        FormCard.FormDelegateSeparator {}

        FormCard.FormSwitchDelegate {
            text: i18n("Separate pinned and running apps")
            description: i18n("Keep pinned apps before a divider and unpinned running apps after it")
            checked: DockSettings.separateLaunchers
            onToggled: DockSettings.separateLaunchers = checked
        }

        FormCard.FormDelegateSeparator {}

        FormCard.FormSwitchDelegate {
            text: i18n("Show recent apps")
            description: i18n("Keep recently closed apps in the middle section after running apps")
            checked: DockSettings.showRecentApps
            onToggled: DockSettings.showRecentApps = checked
        }

        FormCard.FormDelegateSeparator { visible: DockSettings.showRecentApps }

        SliderDelegate {
            visible: DockSettings.showRecentApps
            text: i18n("Recent apps")
            description: i18n("Apps shown in the recent section, including running unpinned apps")
            from: 1; to: 10; stepSize: 1
            value: DockSettings.recentAppsCount
            valueText: String(value)
            onMoved: (value) => DockSettings.recentAppsCount = value
        }

        FormCard.FormDelegateSeparator { visible: DockSettings.showRecentApps }

        FormCard.AbstractFormDelegate {
            id: excludedAppsDelegate
            visible: DockSettings.showRecentApps
            background: null
            hoverEnabled: false
            focusPolicy: Qt.NoFocus
            Accessible.role: Accessible.Grouping
            Accessible.name: i18n("Excluded from recent apps")

            property bool excludedExpanded: false
            property bool detectingWindow: false
            property string detectStatus: ""

            function appendPattern(rawText) {
                let raw = rawText.trim().replace(/^applications:/i, "").replace(/\.desktop$/i, "").trim()
                if (raw.length === 0)
                    return false
                let copy = DockSettings.recentAppsExcluded.slice()
                if (!copy.some(p => p.toLowerCase() === raw.toLowerCase())) {
                    copy.push(raw)
                    DockSettings.recentAppsExcluded = copy
                    return true
                }
                return false
            }

            function addPattern() {
                appendPattern(excludedInput.text)
                excludedInput.clear()
            }

            Connections {
                target: DockRecents
                function onWindowAppIdDetected(appId, caption) {
                    excludedAppsDelegate.detectingWindow = false
                    const added = excludedAppsDelegate.appendPattern(appId)
                    excludedAppsDelegate.detectStatus = added
                        ? (caption.length > 0 ? i18n("Added %1 (%2)", appId, caption) : i18n("Added %1", appId))
                        : i18n("%1 is already excluded", appId)
                }
                function onWindowDetectFailed(reason) {
                    excludedAppsDelegate.detectingWindow = false
                    excludedAppsDelegate.detectStatus = reason
                }
            }

            contentItem: ColumnLayout {
                spacing: excludedAppsDelegate.excludedExpanded ? Kirigami.Units.smallSpacing : 0

                QQC2.AbstractButton {
                    id: excludedDisclosureButton
                    Layout.fillWidth: true
                    implicitHeight: disclosureRow.implicitHeight + Kirigami.Units.smallSpacing
                    Accessible.name: i18n("Excluded from recent apps")
                    Accessible.role: Accessible.Button
                    onClicked: excludedAppsDelegate.excludedExpanded = !excludedAppsDelegate.excludedExpanded

                    background: Rectangle {
                        radius: Kirigami.Units.smallSpacing
                        color: excludedDisclosureButton.hovered ? Qt.alpha(Kirigami.Theme.textColor, 0.05) : "transparent"
                    }

                    contentItem: RowLayout {
                        id: disclosureRow
                        spacing: Kirigami.Units.smallSpacing

                        Kirigami.Icon {
                            implicitWidth: Kirigami.Units.iconSizes.small
                            implicitHeight: implicitWidth
                            source: excludedAppsDelegate.excludedExpanded ? "go-down" : "go-next"
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            QQC2.Label {
                                Layout.fillWidth: true
                                text: i18n("Excluded from recent apps")
                                wrapMode: Text.Wrap
                            }
                            QQC2.Label {
                                Layout.fillWidth: true
                                text: i18n("System alerts, settings windows, and background helpers hidden from the recent section")
                                font: Kirigami.Theme.smallFont
                                color: page.secondaryTextColor
                                wrapMode: Text.Wrap
                            }
                        }

                        QQC2.Label {
                            text: i18np("%1 item", "%1 items", DockSettings.recentAppsExcluded.length)
                            font: Kirigami.Theme.smallFont
                            color: page.secondaryTextColor
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: excludedAppsDelegate.excludedExpanded
                    spacing: Kirigami.Units.smallSpacing

                    Flow {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing

                        Repeater {
                            model: DockSettings.recentAppsExcluded
                            delegate: Rectangle {
                                id: excludedChip
                                required property string modelData
                                required property int index
                                readonly property string friendlyName: DockRecents.appDisplayName(modelData)

                                implicitWidth: chipRow.implicitWidth + Kirigami.Units.smallSpacing * 2
                                implicitHeight: chipRow.implicitHeight + Kirigami.Units.smallSpacing
                                radius: height / 2
                                color: Kirigami.Theme.alternateBackgroundColor
                                border.width: 1
                                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.14)

                                RowLayout {
                                    id: chipRow
                                    anchors.centerIn: parent
                                    spacing: Kirigami.Units.smallSpacing / 2

                                    Kirigami.Icon {
                                        implicitWidth: Kirigami.Units.iconSizes.small
                                        implicitHeight: implicitWidth
                                        source: DockRecents.appIconName(excludedChip.modelData)
                                    }

                                    QQC2.Label {
                                        text: excludedChip.friendlyName && excludedChip.friendlyName !== excludedChip.modelData
                                            ? excludedChip.friendlyName + " (" + excludedChip.modelData + ")"
                                            : excludedChip.modelData
                                        font: Kirigami.Theme.smallFont
                                    }

                                    QQC2.ToolButton {
                                        implicitWidth: Kirigami.Units.iconSizes.small
                                        implicitHeight: Kirigami.Units.iconSizes.small
                                        icon.name: "list-remove"
                                        display: QQC2.AbstractButton.IconOnly
                                        text: i18n("Remove %1", excludedChip.modelData)
                                        QQC2.ToolTip.text: text
                                        QQC2.ToolTip.visible: hovered
                                        onClicked: {
                                            let copy = DockSettings.recentAppsExcluded.slice()
                                            copy.splice(excludedChip.index, 1)
                                            DockSettings.recentAppsExcluded = copy
                                        }
                                    }
                                }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing

                        QQC2.TextField {
                            id: excludedInput
                            Layout.fillWidth: true
                            placeholderText: i18n("Add app ID or pattern (e.g. org.kde.kdialog or kcm_*)")
                            Accessible.name: i18n("App ID or pattern to exclude")
                            onAccepted: excludedAppsDelegate.addPattern()
                        }

                        QQC2.Button {
                            text: i18n("Exclude")
                            icon.name: "list-add"
                            enabled: excludedInput.text.trim().length > 0
                            onClicked: excludedAppsDelegate.addPattern()
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing

                        QQC2.Button {
                            text: excludedAppsDelegate.detectingWindow
                                ? i18n("Click any window…")
                                : i18n("Detect Window Property")
                            icon.name: "crosshairs"
                            enabled: !excludedAppsDelegate.detectingWindow
                            onClicked: {
                                excludedAppsDelegate.detectingWindow = true
                                excludedAppsDelegate.detectStatus = ""
                                DockRecents.detectWindowAppId()
                            }
                        }

                        QQC2.Label {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: excludedAppsDelegate.detectStatus
                            font: Kirigami.Theme.smallFont
                            color: page.secondaryTextColor
                            elide: Text.ElideRight
                        }

                        Item {
                            Layout.fillWidth: excludedAppsDelegate.detectStatus.length === 0
                        }

                        QQC2.ToolButton {
                            text: i18n("Reset defaults")
                            icon.name: "edit-undo"
                            onClicked: DockSettings.recentAppsExcluded = DockRecents.defaultExcludedApps()
                        }
                    }
                }
            }
        }

        FormCard.FormDelegateSeparator {}

        FormCard.FormSwitchDelegate {
            text: i18n("Show minimized windows")
            description: i18n("Show each minimized window as a live thumbnail before the Trash")
            checked: DockSettings.showMinimizedWindows
            onToggled: DockSettings.showMinimizedWindows = checked
        }

        FormCard.FormDelegateSeparator { visible: DockSettings.showMinimizedWindows }

        RowLayout {
            Layout.fillWidth: true
            visible: DockSettings.showMinimizedWindows
            spacing: 0

            SliderDelegate {
                Layout.fillWidth: true
                text: i18n("Snapshot badge size")
                description: i18n("App icon size on a minimized window thumbnail, relative to icon size")
                from: 20; to: 50; stepSize: 1
                value: DockSettings.snapshotBadgeSize
                valueText: i18nc("@label percentage of the icon size", "%1%", value)
                onMoved: (value) => DockSettings.snapshotBadgeSize = value
            }

            // Enlarged live preview of the minimized-window tile and its corner badge.
            Rectangle {
                Layout.rightMargin: Kirigami.Units.largeSpacing * 2
                Layout.alignment: Qt.AlignVCenter
                implicitWidth: Kirigami.Units.gridUnit * 3.5
                implicitHeight: implicitWidth
                radius: Kirigami.Units.cornerRadius * 2
                color: Kirigami.Theme.alternateBackgroundColor
                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Minimized snapshot badge preview")

                Item {
                    anchors.centerIn: parent
                    width: parent.width - Kirigami.Units.smallSpacing * 2
                    height: width

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: parent.height * 0.72
                        radius: Math.max(3, width * 0.08)
                        color: Kirigami.Theme.backgroundColor
                        border.width: 1
                        border.color: Qt.alpha(Kirigami.Theme.textColor, 0.22)
                        clip: true

                        Rectangle {
                            anchors.top: parent.top
                            anchors.left: parent.left
                            anchors.right: parent.right
                            height: Math.max(4, parent.height * 0.24)
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
                        }
                        Column {
                            anchors.fill: parent
                            anchors.topMargin: Math.max(6, parent.height * 0.34)
                            anchors.margins: Math.max(3, parent.width * 0.1)
                            spacing: Math.max(2, parent.height * 0.09)
                            Rectangle {
                                width: parent.width * 0.65
                                height: Math.max(2, parent.height * 0.13)
                                radius: height / 2
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.24)
                            }
                            Rectangle {
                                width: parent.width * 0.85
                                height: Math.max(2, parent.height * 0.13)
                                radius: height / 2
                                color: Qt.alpha(Kirigami.Theme.textColor, 0.16)
                            }
                        }
                    }

                    Kirigami.Icon {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        width: Math.max(8, parent.width * DockSettings.snapshotBadgeSize / 100)
                        height: width
                        source: "org.kde.dolphin"
                        fallback: "system-file-manager"
                    }
                }
            }
        }

        FormCard.FormDelegateSeparator {}

        FormCard.FormSwitchDelegate {
            text: i18n("Show Trash")
            description: i18n("Show the Trash icon in the trailing section at the end of the dock")
            checked: DockSettings.showTrash
            onToggled: DockSettings.showTrash = checked
        }

        FormCard.FormDelegateSeparator { visible: DockSettings.showTrash }

        RowLayout {
            Layout.fillWidth: true
            visible: DockSettings.showTrash
            spacing: 0

            FormCard.FormComboBoxDelegate {
                id: trashIconThemeRow
                Layout.fillWidth: true
                text: i18n("Trash icon")
                description: i18n("Icon theme used for the Trash icon")
                displayMode: FormCard.FormComboBoxDelegate.Dialog
                readonly property var themes: DockSections.trashIconThemes()
                model: [i18n("Krema (Default)"), i18n("Follow the system icon theme")].concat(themes.map(t => t.name))
                currentIndex: {
                    if (DockSettings.trashIconTheme === "krema")
                        return 0
                    if (DockSettings.trashIconTheme === "")
                        return 1
                    let i = themes.findIndex(t => t.id === DockSettings.trashIconTheme)
                    return i < 0 ? 1 : i + 2
                }
                onActivated: function(index) {
                    if (index === 0)
                        DockSettings.trashIconTheme = "krema"
                    else if (index === 1)
                        DockSettings.trashIconTheme = ""
                    else
                        DockSettings.trashIconTheme = themes[index - 2].id
                }
            }

            // Live empty and full Trash icon artwork for the chosen theme.
            Row {
                Layout.rightMargin: Kirigami.Units.largeSpacing * 2
                Layout.alignment: Qt.AlignVCenter
                spacing: Kirigami.Units.smallSpacing
                Accessible.role: Accessible.Graphic
                Accessible.name: i18n("Trash icon preview")

                Repeater {
                    model: [
                        { full: false, label: i18nc("@label empty trash icon", "Empty") },
                        { full: true, label: i18nc("@label full trash icon", "Full") }
                    ]
                    delegate: ColumnLayout {
                        required property var modelData
                        spacing: 2

                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            implicitWidth: Kirigami.Units.gridUnit * 2.4
                            implicitHeight: implicitWidth
                            radius: Kirigami.Units.cornerRadius * 2
                            color: Kirigami.Theme.alternateBackgroundColor

                            Kirigami.Icon {
                                anchors.centerIn: parent
                                width: parent.width - Kirigami.Units.smallSpacing * 2
                                height: width
                                source: DockSections.trashIconForTheme(DockSettings.trashIconTheme, modelData.full)
                                fallback: modelData.full ? "user-trash-full" : "user-trash"
                            }
                        }

                        QQC2.Label {
                            Layout.alignment: Qt.AlignHCenter
                            text: modelData.label
                            font.pointSize: Kirigami.Theme.smallFont.pointSize
                            color: page.secondaryTextColor
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
}
