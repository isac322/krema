// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.components as Components
import org.kde.kirigamiaddons.delegates as Delegates
import org.kde.kirigamiaddons.formcard as FormCard

// FormComboBoxDelegate in Dialog mode with working keyboard navigation.
// Upstream kirigami-addons' default Dialog leaves focus off its ListView, so
// Up/Down, Return, and Escape do nothing after opening the dialog with Space.
FormCard.FormComboBoxDelegate {
    id: controlRoot

    displayMode: FormCard.FormComboBoxDelegate.Dialog

    dialogDelegate: Delegates.RoundedItemDelegate {
        required property var model
        required property var modelData
        required property int index

        implicitWidth: ListView.view ? ListView.view.width : Kirigami.Units.gridUnit * 16
        text: controlRoot.textRole.length > 0 ? model[controlRoot.textRole] : modelData
        highlighted: ListView.isCurrentItem

        Layout.topMargin: index === 0 ? Math.round(Kirigami.Units.smallSpacing / 2) : 0

        onClicked: {
            controlRoot.activated(index)
            controlRoot.closeDialog()
        }
    }

    dialog: QQC2.Dialog {
        id: dialog

        x: Math.round((parent.width - width) / 2)
        y: Math.round((parent.height - height) / 2)
        z: Kirigami.OverlayZStacking.z

        title: controlRoot.text
        implicitWidth: Math.min(parent.width - Kirigami.Units.gridUnit * 2, Kirigami.Units.gridUnit * 22)
        parent: controlRoot.QQC2.Overlay.overlay
        background: Components.DialogRoundedBackground {}

        implicitHeight: Math.min(
            Math.max(implicitBackgroundHeight + topInset + bottomInset,
                     contentHeight + topPadding + bottomPadding
                     + (implicitHeaderHeight > 0 ? implicitHeaderHeight + spacing : 0)
                     + (implicitFooterHeight > 0 ? implicitFooterHeight + spacing : 0)),
            parent.height - Kirigami.Units.gridUnit * 2)

        modal: true
        focus: true
        padding: 0
        closePolicy: QQC2.Popup.CloseOnEscape | QQC2.Popup.CloseOnPressOutside

        onOpened: {
            listView.currentIndex = Math.max(0, controlRoot.currentIndex)
            listView.forceActiveFocus(Qt.PopupFocusReason)
        }

        onClosed: {
            if (controlRoot.visible) {
                controlRoot.forceActiveFocus(Qt.PopupFocusReason)
            }
            destroy()
        }

        header: Kirigami.Heading {
            text: dialog.title
            elide: QQC2.Label.ElideRight
            leftPadding: Kirigami.Units.largeSpacing
            rightPadding: Kirigami.Units.largeSpacing
            topPadding: Kirigami.Units.largeSpacing
            bottomPadding: Kirigami.Units.largeSpacing
        }

        contentItem: ColumnLayout {
            spacing: 0

            Kirigami.Separator {
                visible: !listView.atYBeginning
                Layout.fillWidth: true
            }

            QQC2.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 2

                Component.onCompleted: {
                    if (background) {
                        background.visible = false
                    }
                }

                ListView {
                    id: listView
                    objectName: "selectionList"

                    clip: true
                    focus: true
                    model: controlRoot.model
                    delegate: controlRoot.dialogDelegate
                    currentIndex: controlRoot.currentIndex
                    keyNavigationEnabled: false

                    Keys.onUpPressed: event => {
                        if (currentIndex > 0) {
                            currentIndex -= 1
                        }
                        event.accepted = true
                    }

                    Keys.onDownPressed: event => {
                        if (currentIndex < count - 1) {
                            currentIndex += 1
                        }
                        event.accepted = true
                    }

                    Keys.onReturnPressed: event => {
                        if (currentIndex >= 0 && currentIndex < count) {
                            controlRoot.activated(currentIndex)
                        }
                        controlRoot.closeDialog()
                        event.accepted = true
                    }

                    Keys.onEnterPressed: event => {
                        if (currentIndex >= 0 && currentIndex < count) {
                            controlRoot.activated(currentIndex)
                        }
                        controlRoot.closeDialog()
                        event.accepted = true
                    }

                    Keys.onSpacePressed: event => {
                        if (currentIndex >= 0 && currentIndex < count) {
                            controlRoot.activated(currentIndex)
                        }
                        controlRoot.closeDialog()
                        event.accepted = true
                    }

                    Keys.onEscapePressed: event => {
                        controlRoot.closeDialog()
                        event.accepted = true
                    }
                }
            }
        }
    }
}
