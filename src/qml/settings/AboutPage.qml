// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.coreaddons as Core
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Krema and KDE. Everything about Krema comes from the application's
// KAboutData.
SettingsPage {
    id: page

    readonly property var about: Core.AboutData
    readonly property var license: about.licenses.length > 0 ? about.licenses[0] : null
    readonly property var people: {
        const all = []
        for (const group of [about.authors, about.credits, about.translators]) {
            for (let i = 0; i < group.length; ++i) {
                all.push(group[i])
            }
        }
        return all
    }
    property bool creditsShown: false

    // Every catalog states how well it is checked (see po/README.md).
    readonly property string translationLevel: i18nc("NOT SHOWN, level of this translation: maintained, reviewed or machine, see po/README.md", "source")

    // The language of Plasma, then every translation.
    readonly property var languageChoices: [{ code: "", name: i18nc("@item:inlistbox", "Same as Plasma"), note: i18n("System Settings > Region & Language") }]
        .concat(SettingsWindow.languages.map(language => ({ code: language.code, name: language.name, note: levelNote(language.level) })))
    // A stored language that is not installed counts as none.
    readonly property string chosenLanguage: languageChoices.some(language => language.code === DockSettings.language) ? DockSettings.language : ""

    function levelNote(level) {
        switch (level) {
        case "source": return i18nc("@item level of a translation", "Original text")
        case "maintained": return i18nc("@item level of a translation", "Maintained")
        case "reviewed": return i18nc("@item level of a translation", "Reviewed")
        default: return i18nc("@item level of a translation", "AI-translated")
        }
    }

    title: i18nc("@title page of settings, noun", "About")
    settingKeys: ["Language"]

    ColumnLayout {
        Layout.fillWidth: true
        Layout.topMargin: Kirigami.Units.gridUnit
        spacing: Kirigami.Units.smallSpacing

        Kirigami.Icon {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: Kirigami.Units.iconSizes.enormous
            Layout.preferredHeight: Kirigami.Units.iconSizes.enormous
            source: "com.bhyoo.krema"
            fallback: "preferences-desktop"
        }

        Kirigami.Heading {
            Layout.fillWidth: true
            level: 1
            text: page.about.displayName
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.Bold
            color: Kirigami.Theme.textColor
        }

        QQC2.Label {
            Layout.fillWidth: true
            text: i18n("Version %1", page.about.version)
            horizontalAlignment: Text.AlignHCenter
            color: page.secondaryTextColor
        }

        QQC2.Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: page.about.shortDescription
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            color: Kirigami.Theme.textColor
        }

        RowLayout {
            Layout.fillWidth: false
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Kirigami.Units.largeSpacing
            spacing: Kirigami.Units.smallSpacing

            QQC2.ToolButton {
                visible: page.about.homepage.length > 0
                text: i18nc("@action:button", "Homepage")
                icon.name: "globe-symbolic"
                onClicked: Qt.openUrlExternally(page.about.homepage)
            }

            QQC2.ToolButton {
                // An e-mail address is not a page to open.
                visible: page.about.bugAddress.startsWith("http")
                text: i18nc("@action:button", "Report Bug")
                icon.name: "tools-report-bug-symbolic"
                onClicked: Qt.openUrlExternally(page.about.bugAddress)
            }

            QQC2.ToolButton {
                visible: page.license !== null
                text: i18n("License")
                icon.name: "license-symbolic"
                onClicked: licenseLoader.active = true
            }
        }
    }

    SettingsGroup {
        visible: page.people.length > 0

        SettingRow {
            text: i18nc("@title:group people", "Credits")
            clickable: true
            onClicked: page.creditsShown = !page.creditsShown

            QQC2.ToolButton {
                text: page.creditsShown ? i18nc("@action:button", "Hide Credits") : i18nc("@action:button", "Show Credits")
                icon.name: page.creditsShown ? "go-up-symbolic" : "go-down-symbolic"
                display: QQC2.AbstractButton.IconOnly
                onClicked: page.creditsShown = !page.creditsShown
            }
        }

        Repeater {
            model: page.creditsShown ? page.people : []

            SettingRow {
                id: person

                required property var modelData

                text: modelData.name
                description: modelData.task

                QQC2.ToolButton {
                    visible: person.modelData.emailAddress.length > 0
                    text: i18n("Send an email to %1", person.modelData.name)
                    icon.name: "mail-sent-symbolic"
                    display: QQC2.AbstractButton.IconOnly
                    QQC2.ToolTip.text: text
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                    onClicked: Qt.openUrlExternally("mailto:" + person.modelData.emailAddress)
                }
            }
        }
    }

    SettingsGroup {
        title: i18nc("@title:group the language of the app", "Language")

        SettingRow {
            visible: page.languageChoices.length > 2
            text: i18nc("@label:listbox", "Language of Krema")

            QQC2.ComboBox {
                id: languageBox

                Layout.preferredWidth: Kirigami.Units.gridUnit * 14
                model: page.languageChoices
                textRole: "name"
                currentIndex: page.languageChoices.findIndex(language => language.code === page.chosenLanguage)
                // The wheel scrolls the page.
                wheelEnabled: false
                Accessible.name: i18nc("@label:listbox", "Language of Krema")
                onActivated: index => {
                    DockSettings.language = page.languageChoices[index].code
                    SettingsWindow.endStep()
                }

                delegate: QQC2.ItemDelegate {
                    id: choice
                    required property var modelData
                    required property int index

                    implicitWidth: languageBox.width
                    highlighted: languageBox.highlightedIndex === index
                    Accessible.name: modelData.name
                    Accessible.description: modelData.note

                    contentItem: ColumnLayout {
                        spacing: 0

                        QQC2.Label {
                            Layout.fillWidth: true
                            text: choice.modelData.name
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            font.weight: languageBox.currentIndex === choice.index ? Font.DemiBold : Font.Normal
                            color: choice.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            text: choice.modelData.note
                            elide: Text.ElideRight
                            font: Kirigami.Theme.smallFont
                            color: choice.highlighted ? Kirigami.Theme.highlightedTextColor : page.secondaryTextColor
                        }
                    }
                }
            }
        }

        SettingRow {
            visible: page.chosenLanguage !== SettingsWindow.chosenLanguage
            text: i18n("Krema changes its language when it starts again")

            QQC2.Button {
                text: i18nc("@action:button", "Restart Krema")
                icon.name: "system-reboot-symbolic"
                onClicked: SettingsWindow.restartKrema("about")
            }
        }

        SettingRow {
            text: i18nc("the name of your language, in your language", "English")
            description: {
                switch (page.translationLevel) {
                case "source": return i18n("The original text");
                case "maintained": return i18n("Checked by the maintainer of Krema");
                case "reviewed": return i18n("Checked by a native speaker");
                default: return i18n("Translated by AI, not checked by a native speaker yet");
                }
            }

            QQC2.ToolButton {
                visible: page.about.bugAddress.startsWith("http")
                text: i18nc("@action:button", "Suggest a Correction")
                icon.name: "document-edit-symbolic"
                // Fields of .github/ISSUE_TEMPLATE/translation.yml.
                onClicked: Qt.openUrlExternally(page.about.bugAddress + "/new?template=translation.yml&language="
                    + encodeURIComponent(SettingsWindow.currentLanguage) + "&version=" + encodeURIComponent(page.about.version))
            }
        }
    }

    SettingsGroup {
        title: i18n("KDE")

        QQC2.Label {
            Layout.fillWidth: true
            text: i18n("Krema is built for Plasma with KDE Frameworks. KDE is an international community of people who create free software that respects your privacy and stays under your control.")
            wrapMode: Text.Wrap
            color: Kirigami.Theme.textColor
        }

        SettingRow {
            text: i18n("Be part of it")

            QQC2.ToolButton {
                text: i18n("About KDE")
                icon.name: "kde-symbolic"
                onClicked: Qt.openUrlExternally("https://kde.org/")
            }

            QQC2.ToolButton {
                text: i18nc("@action:button", "Get Involved")
                icon.name: "applications-development-symbolic"
                onClicked: Qt.openUrlExternally("https://community.kde.org/Get_Involved")
            }
        }
    }

    // The license text is long: created only while it is read.
    Loader {
        id: licenseLoader
        visible: false
        active: false
        sourceComponent: Kirigami.Dialog {
            parent: page.QQC2.Overlay.overlay
            title: page.license?.name ?? ""
            preferredWidth: Kirigami.Units.gridUnit * 36
            preferredHeight: Kirigami.Units.gridUnit * 26
            padding: Kirigami.Units.largeSpacing * 2
            standardButtons: Kirigami.Dialog.NoButton
            onClosed: licenseLoader.active = false

            QQC2.Label {
                text: page.license?.text ?? ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
        }
        onLoaded: item.open()
    }
}
