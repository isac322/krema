// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami

// One option of a visual picker: a rounded thumbnail tile with the label and
// description centered below it. The selected option gets an accent ring
// around the tile, a checkmark and a stronger label; hover raises the tile.
// Exposed to assistive technology as a radio button named after `text`. Cards
// sharing a parent are auto-exclusive. The owner binds `checked` to the setting with a
// Binding element (re-applied whenever the setting changes, also after a
// click toggled the card) and writes the setting in onChosen, which only
// fires for available cards.
//
//     ChoiceCard {
//         id: alwaysCard
//         text: i18n("Always visible")
//         Binding { target: alwaysCard; property: "checked"; value: DockSettings.visibilityMode === 0 }
//         onChosen: DockSettings.visibilityMode = 0
//         DesktopStage { anchors.fill: parent }   // tile content
//     }
//
// Children fill the tile and are clipped to its rounded corners. Cards of one
// picker row should share `previewHeight` so their tiles have one aspect.
QQC2.AbstractButton {
    id: card

    /// Secondary line under the label; also the accessible description.
    property string description
    /// False dims the card, blocks selection and shows `unavailableReason`.
    property bool available: true
    /// The card is a setting of its own, switched on and off by a click and
    /// exposed as a check box, instead of one of several options. `checked`
    /// is the requested state in onChosen.
    property bool toggle: false
    /// The card does something instead, and is exposed as a button.
    property bool isButton: false
    /// Name of the setting for SettingsPage.highlightSetting().
    readonly property string settingName: toggle || isButton ? text : ""
    property string unavailableReason
    /// Height of the thumbnail tile; children of the card fill it.
    property real previewHeight: Kirigami.Units.gridUnit * 4
    /// Corner of the tile that holds the checkmark (Qt.TopLeftCorner, ...).
    /// Choose one the preview leaves free.
    property int badgeCorner: Qt.TopLeftCorner
    /// The preview may animate: only the tile being looked at, and only if
    /// animations are enabled.
    readonly property bool previewActive: available && (hovered || visualFocus) && Kirigami.Units.longDuration > 0

    default property alias previewData: previewArea.data

    /// The user selected this card (click, Space, Return or AT-SPI action).
    signal chosen()

    readonly property real ringWidth: 2
    // Space between the tile edge and the selection ring.
    readonly property real ringGap: 3
    readonly property real tileRadius: 12
    readonly property bool raised: hovered && available && enabled && !down
    readonly property bool _usable: available && enabled
    // The Theme colours of a disabled item are already faded; the window's
    // content is never disabled. Labels of an unusable card keep half their
    // strength, and only its picture fades.
    readonly property color _windowTextColor: Window.contentItem
        ? Window.contentItem.Kirigami.Theme.textColor : Kirigami.Theme.textColor
    readonly property color labelColor: _usable ? Kirigami.Theme.textColor
        : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, _windowTextColor, 0.5)
    readonly property color secondaryTextColor: _usable
        ? Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)
        : labelColor
    readonly property color accentColor: _usable ? Kirigami.Theme.highlightColor
        : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, _windowTextColor, 0.35)

    // An auto-exclusive card cannot be unchecked by clicking it again, which
    // keeps the owner's Binding on `checked` intact.
    checkable: available && !isButton
    // Checking a card makes it checkable, and the setting can name an option that
    // is unavailable: a click must not take the mark back to it later.
    onCheckableChanged: if (checkable && !available) checkable = Qt.binding(() => available && !isButton)
    autoExclusive: !toggle && !isButton
    activeFocusOnTab: true
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true

    implicitWidth: Kirigami.Units.gridUnit * 8
    implicitHeight: column.implicitHeight

    // Cards of one picker row share the tallest card's height, with their
    // tiles and labels aligned to the top.
    Layout.fillWidth: true
    Layout.fillHeight: true

    Accessible.role: isButton ? Accessible.Button : toggle ? Accessible.CheckBox : Accessible.RadioButton
    Accessible.name: text
    Accessible.description: available ? description : unavailableReason
    Accessible.checkable: !isButton
    Accessible.checked: checked
    Accessible.onPressAction: card.activate()
    Accessible.onToggleAction: card.activate()

    function activate() {
        if (card.available) {
            if (!isButton) card.checked = !toggle || !card.checked
            card.chosen()
        }
    }

    onClicked: if (available) chosen()
    Keys.onReturnPressed: card.activate()
    Keys.onEnterPressed: card.activate()

    QQC2.ToolTip.visible: !available && hovered && unavailableReason.length > 0
    QQC2.ToolTip.text: unavailableReason
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

    background: null

    contentItem: ColumnLayout {
        id: column
        spacing: Kirigami.Units.smallSpacing

        Item {
            id: tileFrame
            Layout.fillWidth: true
            Layout.preferredHeight: card.previewHeight + 2 * (card.ringWidth + card.ringGap)

            scale: card.down && card.available ? 0.98 : 1
            transform: Translate {
                y: card.raised ? -2 : 0
                Behavior on y {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
            }
            Behavior on scale {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }

            // Soft shadow of the raised tile.
            Kirigami.ShadowedRectangle {
                anchors.fill: previewArea
                radius: card.tileRadius
                color: Kirigami.Theme.backgroundColor
                shadow.size: Kirigami.Units.largeSpacing * 1.5
                shadow.yOffset: 3
                shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.3)
                opacity: card.raised ? 1 : 0
                visible: opacity > 0
                Behavior on opacity {
                    NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
                }
            }

            // Selection ring (accent) or keyboard focus ring (focus color).
            Rectangle {
                anchors.fill: parent
                radius: card.tileRadius + card.ringWidth + card.ringGap
                color: Qt.alpha(Kirigami.Theme.highlightColor, 0)
                visible: card.checked || card.visualFocus
                border.width: card.ringWidth
                border.color: card.visualFocus ? Kirigami.Theme.focusColor : card.accentColor
            }

            Item {
                id: previewArea
                anchors.fill: parent
                anchors.margins: card.ringWidth + card.ringGap
                opacity: card._usable ? 1 : 0.5

                layer.enabled: true
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: tileMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }

                // Tile ground under the preview.
                Rectangle {
                    anchors.fill: parent
                    color: Kirigami.Theme.alternateBackgroundColor
                }
            }

            Rectangle {
                id: tileMask
                anchors.fill: previewArea
                radius: card.tileRadius
                visible: false
                layer.enabled: true
            }

            // Hairline edge so light tiles stay defined on light cards.
            Rectangle {
                anchors.fill: previewArea
                radius: card.tileRadius
                color: Qt.alpha(Kirigami.Theme.backgroundColor, 0)
                border.width: 1
                border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
            }

            // Checkmark of the selected card; an empty ring says that a toggle
            // card can be checked.
            Rectangle {
                readonly property real inset: 6
                readonly property bool atRight: card.badgeCorner === Qt.TopRightCorner || card.badgeCorner === Qt.BottomRightCorner
                readonly property bool atBottom: card.badgeCorner === Qt.BottomLeftCorner || card.badgeCorner === Qt.BottomRightCorner

                x: previewArea.x + (atRight ? previewArea.width - width - inset : inset)
                y: previewArea.y + (atBottom ? previewArea.height - height - inset : inset)
                visible: card.checked || card.toggle
                width: 18
                height: 18
                radius: 9
                color: card.checked ? card.accentColor : Kirigami.Theme.backgroundColor
                border.width: 1
                border.color: card.checked ? Kirigami.Theme.backgroundColor : card.secondaryTextColor

                Shape {
                    anchors.fill: parent
                    visible: card.checked
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: card._usable ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.backgroundColor
                        strokeWidth: 2
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M 5.5 9.3 L 8 11.8 L 12.7 6.6" }
                    }
                }
            }
        }

        QQC2.Label {
            Layout.fillWidth: true
            text: card.text
            color: card.labelColor
            font.weight: card.checked ? Font.DemiBold : Font.Normal
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            Accessible.ignored: true
        }

        QQC2.Label {
            id: descriptionLabel
            Layout.fillWidth: true
            visible: text.length > 0
            text: card.available ? card.description : card.unavailableReason
            font: Kirigami.Theme.smallFont
            color: card.secondaryTextColor
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
