// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

// How the selected decoration looks: style first, then background, colors and
// size; font, weight and alignment wait behind "More".
SettingsGroup {
    id: root

    /// { kind, name, about } of the decoration.
    required property var part
    /// The example app's icon.
    required property string iconSource
    required property string iconFallback

    readonly property int kind: part.kind
    readonly property var decoration: Decorations.at(kind)
    readonly property bool textual: decoration.style === Decoration.Number
    readonly property bool dot: kind === Decoration.Badge && !textual
    readonly property bool onBackground: decoration.background !== Decoration.NoBackground
    property bool expanded: false

    readonly property var _palette: ["#e93a40", "#f67400", { color: "#fdbc4b", name: i18nc("@item color", "Yellow") }, "#27ae60", "#1d99f3", "#9b59b6", "#31363b", "#fcfcfc"]

    readonly property var _styles: [
        { value: Decoration.Dots, text: i18nc("@option:radio style of a badge", "Dots"), about: i18n("One per window, up to three") },
        { value: Decoration.Bar, text: i18nc("@option:radio style of a badge", "Bar"), about: i18nc("@info style of a badge: the bar fills", "Fills up") },
        { value: Decoration.Number, text: i18nc("@option:radio style of a badge", "Number"),
          about: kind === Decoration.Windows ? i18n("Counts every window") : kind === Decoration.Progress ? i18n("Percent done") : "" },
        { value: Decoration.Dot, text: i18nc("@option:radio style of a badge", "Dot"), about: i18nc("@info style of a badge: a dot", "Without the count") },
        { value: Decoration.Icon, text: i18nc("@option:radio style of a badge", "Icon"), about: i18n("Whatever the app reports") },
        { value: Decoration.Urgent, text: i18nc("@option:radio style of a badge", "Only when urgent"), about: i18n("When the app calls for you") }
    ].filter(option => decoration.allowsStyle(option.value))

    // By itself: `decoration.style` notifies of every change, and new cards
    // would take the keyboard focus from the one just chosen.
    readonly property int _style: decoration.style
    readonly property var _backgrounds: [
        { value: Decoration.NoBackground, text: i18nc("@option:radio background of a badge", "None") },
        { value: Decoration.Pill, text: i18nc("@option:radio background of a badge", "Pill") },
        { value: Decoration.Circle, text: i18nc("@option:radio background of a badge", "Circle") }
    ].filter(option => _style >= 0 && decoration.allowsBackground(option.value))

    title: part.name
    description: decoration.shown ? part.about : i18n("Hidden. Bring it back on the picture above, or here.")

    // The app icon with only this decoration, `variant` applied to it.
    component Picture: Item {
        id: picture

        property var variant: ({})
        property real cell: Math.round(Math.min(width, height) * 0.66)
        // Something urgent: what "Only when urgent" is about.
        readonly property bool urgent: variant.style === Decoration.Urgent

        function refresh() {
            const target = option.at(root.kind)
            target.spec = root.decoration.spec
            target.shown = true
            for (const name in variant) target[name] = variant[name]
        }
        onVariantChanged: refresh()
        Component.onCompleted: refresh()

        Connections {
            target: root.decoration
            function onChanged() { picture.refresh() }
        }
        Connections {
            target: root
            function onDecorationChanged() { picture.refresh() }
        }

        DecorationSet { id: option }

        Item {
            anchors.centerIn: parent
            width: picture.cell
            height: width

            Kirigami.Icon {
                anchors.fill: parent
                roundToIconSize: false
                source: root.iconSource
                fallback: root.iconFallback
                opacity: 0.55
            }
            SampleDecorations {
                look: option
                only: root.kind
                urgentOnly: picture.urgent
                cell: picture.cell
            }
        }
    }

    component VariantCard: ChoiceCard {
        id: card

        required property string property
        required property var value

        previewHeight: Kirigami.Units.gridUnit * 5
        onChosen: root.decoration[property] = value

        Binding {
            target: card
            property: "checked"
            value: root.decoration[card.property] === card.value
        }

        Picture {
            anchors.fill: parent
            variant: ({ [card.property]: card.value })
        }
    }

    component Caption: QQC2.Label {
        Layout.fillWidth: true
        color: Kirigami.Theme.textColor
        elide: Text.ElideRight
        Accessible.ignored: true
    }

    SwitchRow {
        visible: !root.decoration.shown
        text: i18nc("@option:check show a badge", "Show it")
        checked: root.decoration.shown
        onToggled: checked => root.decoration.shown = checked
    }

    ColumnLayout {
        visible: root._styles.length > 1
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Caption { text: i18nc("@label look of a badge", "Style") }
        ChoiceRow {
            name: i18nc("@label look of a badge", "Style")
            maximumCardWidth: Kirigami.Units.gridUnit * 12

            Repeater {
                model: root._styles
                VariantCard {
                    required property var modelData
                    property: "style"
                    value: modelData.value
                    text: modelData.text
                    description: modelData.about
                }
            }
        }
    }

    ColumnLayout {
        visible: root._backgrounds.length > 1
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Caption { text: i18nc("@label shape behind a badge, noun", "Background") }
        ChoiceRow {
            name: i18nc("@label shape behind a badge, noun", "Background")
            maximumCardWidth: Kirigami.Units.gridUnit * 12

            Repeater {
                model: root._backgrounds
                VariantCard {
                    required property var modelData
                    property: "background"
                    value: modelData.value
                    text: modelData.text
                }
            }
        }
    }

    ColumnLayout {
        visible: root.onBackground || root.dot
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Caption { text: backgroundSwatches.settingName }
        SwatchRow {
            id: backgroundSwatches
            settingName: root.dot ? i18nc("@label of a badge", "Color")
                : root.kind === Decoration.Progress && !root.textual ? i18nc("@label unfilled part of a progress bar", "Track color") : i18n("Background color")
            dialogTitle: i18n("Choose a color")
            options: [{ id: "auto", text: i18nc("@option:radio color", "Automatic"),
                color: root.kind === Decoration.Badge || (root.kind === Decoration.Progress && root.textual)
                    ? Kirigami.Theme.highlightColor
                    : root.kind === Decoration.Windows && root.textual ? Kirigami.Theme.textColor : Kirigami.Theme.backgroundColor }]
            currentOption: root.decoration.backgroundColor.length > 0 ? "" : "auto"
            colors: root._palette
            current: root.decoration.backgroundColor.length > 0 ? root.decoration.backgroundColor : "#e93a40"
            onOptionPicked: root.decoration.backgroundColor = ""
            onPicked: color => root.decoration.backgroundColor = color.toString()
        }
    }

    ColumnLayout {
        // An app's tray icon has its own colors.
        visible: !root.dot && root.kind !== Decoration.Status
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Caption { text: contentSwatches.settingName }
        SwatchRow {
            id: contentSwatches
            settingName: root.textual ? i18n("Text color") : root.kind === Decoration.Windows ? i18nc("@label color of a dot", "Dot color")
                : root.kind === Decoration.Progress ? i18n("Bar color") : i18n("Symbol color")
            dialogTitle: i18n("Choose a color")
            options: [{ id: "auto", text: root.textual ? i18nc("@option:radio text color", "Always readable") : i18nc("@option:radio color", "Automatic"),
                color: root.kind === Decoration.Progress && !root.textual ? Kirigami.Theme.highlightColor : Kirigami.Theme.textColor }]
            currentOption: root.decoration.contentColor.length > 0 ? "" : "auto"
            colors: root._palette
            current: root.decoration.contentColor.length > 0 ? root.decoration.contentColor : "#fcfcfc"
            onOptionPicked: root.decoration.contentColor = ""
            onPicked: color => root.decoration.contentColor = color.toString()
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Caption { text: i18nc("@label size of a badge", "Size") }
        VisualTrack {
            settingName: i18nc("@label size of a badge", "Size")
            exactKey: root.part.id + ".size"
            exactText: i18nc("@label percentage", "%1%", Math.round(value * 100))
            valueText: value < 0.9 ? i18nc("@label size", "Small") : value < 1.15 ? i18nc("@label size", "Normal")
                : value < 1.4 ? i18nc("@label size", "Large") : i18nc("@label size", "Very large")
            value: root.decoration.size
            from: 0.7
            to: 1.6
            stepSize: 0.05
            onMoved: value => root.decoration.size = value
            track: Component {
                Item {
                    id: sizes
                    Rectangle {
                        anchors.fill: parent
                        color: Qt.alpha(Kirigami.Theme.textColor, 0.07)
                    }
                    Repeater {
                        model: 7
                        Rectangle {
                            required property int index
                            width: sizes.height * (0.22 + 0.075 * index)
                            height: width
                            radius: width / 2
                            x: sizes.height / 2 + (sizes.width - sizes.height) * (index + 0.5) / 7 - width / 2
                            y: (sizes.height - height) / 2
                            color: Qt.alpha(Kirigami.Theme.textColor, 0.25)
                        }
                    }
                }
            }
        }
    }

    ColumnLayout {
        visible: root.textual
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing

        QQC2.AbstractButton {
            id: more

            Layout.fillWidth: true
            hoverEnabled: true
            focusPolicy: Qt.StrongFocus
            activeFocusOnTab: true
            text: root.expanded ? i18nc("@action:button hide font settings", "Less") : i18nc("@action:button show font settings", "More")
            Accessible.name: text
            Accessible.description: i18n("Font, weight and alignment")
            Accessible.checkable: true
            Accessible.checked: root.expanded
            onClicked: root.expanded = !root.expanded
            Keys.onReturnPressed: clicked()
            Keys.onEnterPressed: clicked()
            background: Rectangle {
                radius: Kirigami.Units.cornerRadius
                color: Qt.alpha(Kirigami.Theme.textColor, more.down ? 0.1 : more.hovered ? 0.06 : 0)
                border.width: more.visualFocus ? 2 : 0
                border.color: Kirigami.Theme.focusColor
            }
            padding: Kirigami.Units.smallSpacing
            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing
                Kirigami.Icon {
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    source: root.expanded ? "arrow-up-symbolic" : "arrow-down-symbolic"
                }
                QQC2.Label {
                    text: more.text
                    Accessible.ignored: true
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    text: i18n("Font, weight and alignment")
                    font: Kirigami.Theme.smallFont
                    color: Qt.alpha(Kirigami.Theme.textColor, 0.7)
                    elide: Text.ElideRight
                    Accessible.ignored: true
                }
            }
        }

        ColumnLayout {
            visible: root.expanded
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Caption { text: i18nc("@label typeface", "Font") }
            ChoiceRow {
                name: i18nc("@label typeface", "Font")
                maximumCardWidth: Kirigami.Units.gridUnit * 9

                Repeater {
                    model: [
                        { value: "", text: i18nc("@option:radio font", "System") },
                        { value: "Monospace", text: i18nc("@option:radio font", "Fixed width") },
                        { value: "Serif", text: i18nc("@option:radio font", "Serif") }
                    ]
                    VariantCard {
                        required property var modelData
                        property: "font"
                        value: modelData.value
                        text: modelData.text
                    }
                }
                ChoiceCard {
                    id: otherFont

                    readonly property bool inUse: !["", "Monospace", "Serif"].includes(root.decoration.font)

                    previewHeight: Kirigami.Units.gridUnit * 5
                    text: inUse ? root.decoration.font : i18nc("@option:radio pick any font", "Other…")
                    onChosen: {
                        // Picking in the list selects this card.
                        checked = Qt.binding(() => inUse)
                        fontList.open()
                    }

                    Binding {
                        target: otherFont
                        property: "checked"
                        value: otherFont.inUse
                    }

                    QQC2.Label {
                        anchors.centerIn: parent
                        text: i18nc("@label sample letters of a font", "Aa")
                        font.family: otherFont.inUse ? root.decoration.font : Kirigami.Theme.defaultFont.family
                        font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.8
                        color: Kirigami.Theme.textColor
                        Accessible.ignored: true
                    }

                    FontList {
                        id: fontList
                        current: root.decoration.font
                        onPicked: family => root.decoration.font = family
                    }
                }
            }
        }

        ColumnLayout {
            visible: root.expanded
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Caption { text: i18nc("@label thickness of the letters, noun", "Weight") }
            ChoiceRow {
                name: i18nc("@label thickness of the letters, noun", "Weight")
                maximumCardWidth: Kirigami.Units.gridUnit * 9

                Repeater {
                    model: [
                        { value: 400, text: i18nc("@option:radio font weight", "Regular") },
                        { value: 600, text: i18nc("@option:radio font weight", "Semibold") },
                        { value: 700, text: i18nc("@option:radio font weight", "Bold") },
                        { value: 900, text: i18nc("@option:radio font weight", "Black") }
                    ]
                    VariantCard {
                        required property var modelData
                        property: "weight"
                        value: modelData.value
                        text: modelData.text
                    }
                }
            }
        }

        ColumnLayout {
            visible: root.expanded && root.onBackground
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Caption { text: i18nc("@label side of the text, noun", "Alignment") }
            ChoiceRow {
                name: i18nc("@label side of the text, noun", "Alignment")
                maximumCardWidth: Kirigami.Units.gridUnit * 9

                Repeater {
                    model: [
                        { value: Decoration.AlignStart, text: i18nc("@option:radio text alignment", "Left") },
                        { value: Decoration.AlignCenter, text: i18nc("@option:radio text alignment", "Center") },
                        { value: Decoration.AlignEnd, text: i18nc("@option:radio text alignment", "Right") }
                    ]
                    VariantCard {
                        required property var modelData
                        property: "alignment"
                        value: modelData.value
                        text: modelData.text
                    }
                }
            }
        }
    }
}
