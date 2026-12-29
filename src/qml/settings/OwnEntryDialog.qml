// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Makes or changes an entry of the user's own in the right-click menu: a name,
// an icon and the app or the command that it starts.
QQC2.Popup {
    id: dialog

    property string _id
    property bool _runsCommand: false
    property string _launcher
    // Chosen by the user; until then the app has one.
    property string _icon
    readonly property var _app: _launcher.length > 0 ? SettingsWindow.installedApp(_launcher) : null
    readonly property string _shownIcon: _icon || (_runsCommand ? "" : _app?.icon ?? "") || "system-run"
    readonly property string _error: _runsCommand && commandField.text.trim().length > 0 ? MenuLayout.commandError(commandField.text) : ""
    readonly property bool _isComplete: nameField.text.trim().length > 0
        && (_runsCommand ? commandField.text.trim().length > 0 && _error.length === 0 : _launcher.length > 0)

    /// With an entry of MenuLayout's group "own", or null for a new one.
    function edit(entry) {
        const own = entry?.own ?? {}
        _id = entry?.id ?? ""
        _launcher = own.launcher ?? ""
        _icon = own.icon ?? ""
        _runsCommand = (own.command ?? "").length > 0
        nameField.text = own.name ?? ""
        commandField.text = own.command ?? ""
        open()
    }
    function _save() {
        if (!_isComplete) return
        const own = {
            name: nameField.text.trim(),
            icon: _shownIcon,
            launcher: _runsCommand ? "" : _launcher,
            command: _runsCommand ? commandField.text.trim() : ""
        }
        if (_id.length > 0) MenuLayout.changeOwn(_id, own)
        else MenuLayout.addOwn(own)
        close()
    }

    parent: QQC2.Overlay.overlay
    x: Math.round((parent.width - width) / 2)
    y: Math.round((parent.height - height) / 2)
    width: Kirigami.Units.gridUnit * 25
    padding: Kirigami.Units.gridUnit
    modal: true
    focus: true
    onOpened: (_runsCommand ? commandField : appButton).forceActiveFocus(Qt.PopupFocusReason)

    Connections {
        target: MenuLayout
        enabled: dialog.visible
        function onIconChosen(name) { dialog._icon = name }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.Heading {
            id: heading
            level: 2
            text: dialog._id.length > 0 ? i18nc("@title:window", "Change Entry") : i18nc("@title:window", "New Entry")
        }

        // The entry as it will be in the menu.
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: preview.height + Kirigami.Units.gridUnit
            radius: 8
            color: Qt.alpha(Kirigami.Theme.textColor, 0.06)
            MenuSlip {
                id: preview
                anchors.centerIn: parent
                size: Math.round(Kirigami.Units.gridUnit * 1.6)
                maximumWidth: parent.width - Kirigami.Units.gridUnit
                rows: [{ key: "own", kind: "entry", group: "own", icon: dialog._shownIcon, text: nameField.text.trim() || nameField.placeholderText }]
            }
        }

        ChoiceRow {
            name: i18nc("@label kind of a menu entry", "What it does")
            columns: 2
            ChoiceCard {
                id: appCard
                text: i18nc("@option:radio kind of a menu entry", "Open an app")
                previewHeight: Kirigami.Units.gridUnit * 2.6
                onChosen: dialog._runsCommand = false
                Binding { target: appCard; property: "checked"; value: !dialog._runsCommand }
                Row {
                    anchors.centerIn: parent
                    spacing: Kirigami.Units.smallSpacing
                    Repeater {
                        model: (SettingsWindow.previewApps ?? []).slice(0, 3)
                        Kirigami.Icon {
                            required property var modelData
                            width: Kirigami.Units.iconSizes.smallMedium
                            height: width
                            source: modelData.icon
                            fallback: modelData.fallback ?? "application-x-executable"
                        }
                    }
                }
            }
            ChoiceCard {
                id: commandCard
                text: i18nc("@option:radio kind of a menu entry", "Run a command")
                previewHeight: appCard.previewHeight
                onChosen: {
                    dialog._runsCommand = true
                    commandField.forceActiveFocus(Qt.OtherFocusReason)
                }
                Binding { target: commandCard; property: "checked"; value: dialog._runsCommand }
                QQC2.Label {
                    anchors.centerIn: parent
                    text: ">_"
                    font: Kirigami.Theme.fixedWidthFont
                    Accessible.ignored: true
                }
            }
        }

        QQC2.Button {
            id: appButton
            visible: !dialog._runsCommand
            Layout.fillWidth: true
            text: dialog._app ? dialog._app.name : i18nc("@action:button", "Choose an app...")
            icon.name: dialog._app ? dialog._app.icon : "list-add-symbolic"
            onClicked: picker.visible ? picker.close() : picker.open()
            AppPicker {
                id: picker
                onPicked: launcher => {
                    const before = dialog._app?.name ?? ""
                    dialog._launcher = launcher
                    if (nameField.text.length === 0 || nameField.text === before) nameField.text = dialog._app.name
                }
            }
        }

        ColumnLayout {
            visible: dialog._runsCommand
            spacing: Kirigami.Units.smallSpacing
            QQC2.TextField {
                id: commandField
                Layout.fillWidth: true
                font: Kirigami.Theme.fixedWidthFont
                placeholderText: i18nc("@info:placeholder an example command", "konsole --workdir ~")
                Accessible.name: i18nc("@label:textbox a shell command, noun", "Command")
                onAccepted: dialog._save()
            }
            RowLayout {
                spacing: Kirigami.Units.smallSpacing
                QQC2.Label {
                    text: i18nc("@label followed by buttons that put text into a command", "Insert")
                    font: Kirigami.Theme.smallFont
                    opacity: 0.7
                }
                Repeater {
                    model: [
                        { text: i18nc("@action:button identifier of an app", "App ID"), token: MenuLayout.appToken },
                        { text: i18nc("@action:button", "Process ID"), token: MenuLayout.processToken }
                    ]
                    QQC2.Button {
                        required property var modelData
                        text: modelData.text
                        icon.name: "list-add-symbolic"
                        font: Kirigami.Theme.smallFont
                        onClicked: {
                            const start = commandField.selectionStart
                            commandField.remove(start, commandField.selectionEnd)
                            commandField.insert(start, modelData.token)
                            commandField.forceActiveFocus(Qt.OtherFocusReason)
                        }
                    }
                }
            }
            QQC2.Label {
                Layout.fillWidth: true
                text: dialog._error || (commandField.text.includes(MenuLayout.processToken)
                    ? i18n("With the process ID, the entry shows only while the app runs")
                    : i18n("The app is the one whose menu is open"))
                color: dialog._error.length > 0 ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
                opacity: dialog._error.length > 0 ? 1 : 0.7
                font: Kirigami.Theme.smallFont
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            spacing: Kirigami.Units.smallSpacing
            QQC2.Button {
                implicitWidth: nameField.implicitHeight
                implicitHeight: nameField.implicitHeight
                Accessible.name: i18nc("@action:button", "Choose an icon")
                QQC2.ToolTip.text: Accessible.name
                QQC2.ToolTip.visible: hovered
                QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                onClicked: MenuLayout.chooseIcon(dialog._shownIcon, Window.window)
                Kirigami.Icon {
                    anchors.centerIn: parent
                    width: Kirigami.Units.iconSizes.small
                    height: width
                    source: dialog._shownIcon
                    fallback: "application-x-executable"
                }
            }
            QQC2.TextField {
                id: nameField
                Layout.fillWidth: true
                placeholderText: dialog._app && !dialog._runsCommand ? dialog._app.name : i18nc("@label:textbox name of a menu entry", "Name")
                Accessible.name: i18nc("@label:textbox name of a menu entry", "Name")
                onAccepted: dialog._save()
            }
        }

        RowLayout {
            Layout.topMargin: Kirigami.Units.smallSpacing
            Item { Layout.fillWidth: true }
            QQC2.Button {
                text: i18nc("@action:button", "Cancel")
                icon.name: "dialog-cancel-symbolic"
                onClicked: dialog.close()
            }
            QQC2.Button {
                enabled: dialog._isComplete
                text: dialog._id.length > 0 ? i18nc("@action:button", "Save") : i18nc("@action:button", "Add")
                icon.name: "dialog-ok-apply-symbolic"
                onClicked: dialog._save()
            }
        }
    }
}
