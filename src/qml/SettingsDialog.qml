// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.delegates as Delegates
import org.kde.kirigamiaddons.formcard as FormCard

// Settings window: a searchable sidebar of pages next to the selected page.
// Kirigami.AbstractApplicationWindow has no pageStack (Kirigami's
// ApplicationWindow PageRow intercepts input) but provides
// showPassiveNotification(), which FormCard's AboutPage calls. AT-SPI2
// accessibility works correctly — sidebar and content share one coordinate
// space.
//
// SettingsWindow (C++) creates one window per open, passing `defaultModule`
// as an initial property, calls openModule() to switch pages while open and
// destroys the window once it is closed.
Kirigami.AbstractApplicationWindow {
    id: root

    title: i18n("Settings")
    width: Kirigami.Units.gridUnit * 56
    height: Kirigami.Units.gridUnit * 40
    minimumWidth: Kirigami.Units.gridUnit * 36
    minimumHeight: Kirigami.Units.gridUnit * 24

    color: Kirigami.Theme.backgroundColor
    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false

    // Module selected when the window is created (initial property).
    property string defaultModule: ""
    // Module whose page is shown.
    property string currentModule: ""

    // Sidebar entries in display order. `keywords` are the setting names of
    // the page so the search field also finds pages by their settings.
    readonly property var modules: [
        {
            moduleId: "presets",
            text: i18n("Presets"),
            iconName: "preferences-desktop-theme-global",
            group: "",
            keywords: [i18n("Preset"), i18n("macOS"), i18n("Krema"), i18n("Dock mode"), i18n("Custom")]
        },
        {
            moduleId: "icons",
            text: i18n("Icons"),
            iconName: "preferences-desktop-icons",
            group: "",
            keywords: [i18n("Icon size"), i18n("Icon spacing"), i18n("Resize from separators"),
                i18n("macOS magnification"), i18n("Magnification size"), i18n("Zoom factor"),
                i18n("Zoom style"), i18n("Zoom animation"), i18n("Icon size normalization"),
                i18n("Icon scale"), i18n("One running indicator per app"),
                i18n("Active window icon opacity"), i18n("Inactive window and launcher icon opacity"),
                i18n("Minimized window icon opacity")]
        },
        {
            moduleId: "layout",
            text: i18n("Layout & Position"),
            iconName: "preferences-desktop-display",
            group: "",
            keywords: [i18n("Screen edge"), i18n("Floating"), i18n("Floating margin"), i18n("Margin"), i18n("Gap"),
                i18n("Measure gap from"), i18n("Panels"), i18n("Taskbar"), i18n("Corner radius"),
                i18n("Separators"), i18n("Spacious separators"),
                i18n("Keep separators still while zooming"), i18n("Separator height")]
        },
        {
            moduleId: "panelstyle",
            text: i18n("Panel Style"),
            iconName: "preferences-desktop-color",
            group: "",
            keywords: [i18n("Style"), i18n("Opacity"), i18n("Use system color"), i18n("Use accent color"), i18n("Tint color"),
                i18n("Dock Sections"), i18n("Separate pinned and running apps"),
                i18n("Show recent apps"), i18n("Recent apps"), i18n("Excluded from recent apps"),
                i18n("Show minimized windows"), i18n("Snapshot badge size"), i18n("Show Trash"), i18n("Trash icon")]
        },
        {
            moduleId: "shadow",
            text: i18n("Shadow"),
            iconName: "preferences-desktop-effects",
            group: "",
            keywords: [i18n("Enable shadow"), i18n("Light X"), i18n("Light Y"), i18n("Light height"), i18n("Light radius"),
                i18n("Panel elevation"), i18n("Shadow intensity"), i18n("Shadow color")]
        },
        {
            moduleId: "animations",
            text: i18n("Animations & Badges"),
            iconName: "preferences-desktop-notification",
            group: "",
            keywords: [i18n("Attention animation"), i18n("Badge display"), i18n("Badge position"),
                i18n("Use accent color"), i18n("Badge color")]
        },
        {
            moduleId: "behavior",
            text: i18n("Behavior"),
            iconName: "preferences-system",
            group: "",
            keywords: [i18n("Visibility mode"), i18n("Reserve screen space"), i18n("Only dodge active window"),
                i18n("Show delay (ms)"), i18n("Hide delay (ms)"), i18n("Reveal trigger"), i18n("Dock position"),
                i18n("Single window click action"), i18n("Grouped window click action")]
        },
        {
            moduleId: "folders",
            text: i18n("Folders & Files"),
            iconName: "folder",
            group: "",
            keywords: [i18n("Folders and files"), i18n("Display as"), i18n("View content as"),
                i18n("Grid icon size"), i18n("Fan icon size"),
                i18n("Items in a fan"), i18n("Items in a list")]
        },
        {
            moduleId: "monitors",
            text: i18n("Monitors & Desktops"),
            iconName: "video-display",
            group: "",
            keywords: [i18n("Monitor mode"), i18n("Selected monitors"), i18n("Follow trigger"), i18n("Screen transition"),
                i18n("Virtual desktops"), i18n("Display mode"), i18n("Other desktop opacity")]
        },
        {
            moduleId: "preview",
            text: i18n("Window Preview"),
            iconName: "view-preview",
            group: "",
            keywords: [i18n("Show window previews on hover"), i18n("Thumbnail width (px)"), i18n("Hover delay (ms)"),
                i18n("Hide delay (ms)")]
        },
        {
            moduleId: "about",
            text: i18n("About Krema"),
            iconName: "help-about",
            group: i18nc("@title:group", "About"),
            keywords: [i18n("Version"), i18n("Authors"), i18n("License")]
        },
        {
            moduleId: "aboutkde",
            text: i18n("About KDE"),
            iconName: "kde",
            group: i18nc("@title:group", "About"),
            keywords: [i18n("KDE")]
        }
    ]

    readonly property var pageUrls: ({
        "presets": "settings/PresetsPage.qml",
        "icons": "settings/IconsPage.qml",
        "layout": "settings/LayoutPage.qml",
        "panelstyle": "settings/PanelStylePage.qml",
        "shadow": "settings/ShadowPage.qml",
        "animations": "settings/AnimationsPage.qml",
        "behavior": "settings/BehaviorPage.qml",
        "folders": "settings/FoldersPage.qml",
        "monitors": "settings/MonitorsPage.qml",
        "preview": "settings/PreviewPage.qml"
    })

    // Page components created on first use, keyed by module id.
    property var pageComponents: ({})
    property Component _shadowSceneComponent: null
    property Item _shadowScene: null
    property Item _shadowSceneHost: null

    // Entries matching the search text. The current page always stays listed
    // so the selection never disappears from the sidebar.
    readonly property var visibleModules: {
        const query = searchField.text.trim().toLowerCase();
        if (query.length === 0) {
            return modules;
        }
        return modules.filter(entry => entry.moduleId === currentModule
                              || entry.text.toLowerCase().includes(query)
                              || entry.keywords.some(keyword => keyword.toLowerCase().includes(query)));
    }

    // Unknown ids (e.g. the former "appearance" module) open the first page.
    function resolveModule(moduleId) {
        return modules.some(entry => entry.moduleId === moduleId) ? moduleId : "icons";
    }

    // Called by SettingsWindow to select a page, also while already open.
    function openModule(moduleId) {
        const nextModule = resolveModule(moduleId);
        if (nextModule !== currentModule && _shadowSceneHost) {
            releaseShadowScene(_shadowSceneHost);
        }
        currentModule = nextModule;
    }

    function acquireShadowScene(hostItem) {
        if (!hostItem) {
            return null;
        }
        if (!_shadowScene) {
            if (!_shadowSceneComponent) {
                _shadowSceneComponent = Qt.createComponent(
                    Qt.resolvedUrl("settings/ShadowScene3D.qml"),
                    Component.PreferSynchronous,
                    root
                );
            }
            if (_shadowSceneComponent.status !== Component.Ready) {
                console.warn("Failed to load ShadowScene3D.qml:", _shadowSceneComponent.errorString());
                return null;
            }
            _shadowScene = _shadowSceneComponent.createObject(shadowScenePark, {
                "parked": true,
                "active": false
            });
            if (!_shadowScene) {
                return null;
            }
        }
        _shadowScene.anchors.fill = undefined;
        _shadowSceneHost = hostItem;
        _shadowScene.parent = hostItem;
        _shadowScene.anchors.fill = hostItem;
        _shadowScene.parked = false;
        _shadowScene.active = Qt.binding(() =>
            root._shadowSceneHost === hostItem
            && root.visible
            && root.visibility !== Window.Minimized);
        return _shadowScene;
    }

    function releaseShadowScene(hostItem) {
        if (!_shadowScene || _shadowSceneHost !== hostItem) {
            return;
        }
        _shadowSceneHost = null;
        _shadowScene.active = false;
        _shadowScene.parked = true;
        _shadowScene.anchors.fill = undefined;
        _shadowScene.parent = shadowScenePark;
    }

    function componentFor(moduleId) {
        if (moduleId === "about") {
            return aboutPageComponent;
        }
        if (moduleId === "aboutkde") {
            return aboutKdeComponent;
        }
        if (!pageComponents[moduleId]) {
            pageComponents[moduleId] = Qt.createComponent(
                Qt.resolvedUrl(pageUrls[moduleId]),
                Component.PreferSynchronous,
                root
            );
        }
        return pageComponents[moduleId];
    }

    function moduleIndex(moduleId) {
        return visibleModules.findIndex(entry => entry.moduleId === moduleId);
    }

    Component.onCompleted: openModule(defaultModule)

    // Same as kirigami-addons' ConfigWindow: Escape closes the window. Key
    // events not taken by the focused control propagate up to contentItem,
    // which also works while the window lacks shortcut focus.
    contentItem.Keys.onEscapePressed: root.close()

    Component {
        id: aboutPageComponent
        FormCard.AboutPage {}
    }
    Component {
        id: aboutKdeComponent
        FormCard.AboutKDE {}
    }

    // Keeps ShadowScene3D's View3D bound to this QQuickWindow while open.
    // Unloading a View3D through a Loader clears window() before
    // ~QQuick3DViewport(), which schedules QQuick3DWindowAttachment::evaluateEol
    // on the GUI thread and frees backend material/root nodes while
    // QSGRenderThread still renders the sub-scenegraph. Same-window reparenting
    // never derefs the window; closing SettingsDialog invalidates the scenegraph
    // on the render thread before destroying window children.
    Item {
        id: shadowScenePark
        visible: false
        width: 0
        height: 0
        Accessible.ignored: true
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // Sidebar: search pill on top, entries with color icons, the
        // selected entry filled with the accent color.
        Rectangle {
            Layout.preferredWidth: Kirigami.Units.gridUnit * 14
            Layout.fillHeight: true
            color: Kirigami.Theme.backgroundColor

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                Kirigami.SearchField {
                    id: searchField
                    Layout.fillWidth: true
                    Layout.topMargin: Kirigami.Units.largeSpacing
                    Layout.leftMargin: Kirigami.Units.largeSpacing
                    Layout.rightMargin: Kirigami.Units.largeSpacing
                    Layout.bottomMargin: Kirigami.Units.smallSpacing
                    Accessible.name: i18n("Search settings")
                    // Filtering follows `text` live; only Return opens a
                    // match (the default auto-accept would switch pages
                    // while the user is still typing).
                    autoAccept: false

                    background: Rectangle {
                        radius: height / 2
                        color: Qt.alpha(Kirigami.Theme.textColor, searchField.hovered ? 0.1 : 0.07)
                        border.width: searchField.activeFocus ? 2 : 0
                        border.color: Kirigami.Theme.focusColor
                    }

                    KeyNavigation.down: sidebarList
                    KeyNavigation.tab: sidebarList
                    // Return opens the first match other than the current page.
                    onAccepted: {
                        const match = root.visibleModules.find(entry => entry.moduleId !== root.currentModule)
                        if (match && text.trim().length > 0) {
                            root.openModule(match.moduleId)
                        }
                    }
                }

                QQC2.ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // The list follows the ScrollView's available width; the
                    // delegate already stops short of the side margins, so
                    // no horizontal scrollbar appears.
                    QQC2.ScrollBar.horizontal.policy: QQC2.ScrollBar.AlwaysOff

                    ListView {
                        id: sidebarList

                        clip: true
                        model: root.visibleModules
                        currentIndex: root.moduleIndex(root.currentModule)
                        activeFocusOnTab: true
                        keyNavigationEnabled: false
                        leftMargin: Kirigami.Units.smallSpacing
                        rightMargin: Kirigami.Units.smallSpacing
                        bottomMargin: Kirigami.Units.smallSpacing
                        Accessible.role: Accessible.List
                        Accessible.name: i18n("Settings pages")

                        function step(delta) {
                            const count = root.visibleModules.length
                            if (count === 0) {
                                return
                            }
                            const index = Math.max(0, Math.min(count - 1, currentIndex + delta))
                            root.openModule(root.visibleModules[index].moduleId)
                            positionViewAtIndex(index, ListView.Contain)
                        }

                        Keys.onUpPressed: event => {
                            if (currentIndex <= 0) {
                                searchField.forceActiveFocus()
                            } else {
                                step(-1)
                            }
                        }
                        Keys.onDownPressed: step(1)
                        Keys.onReturnPressed: contentLoader.forceActiveFocus()
                        Keys.onEnterPressed: contentLoader.forceActiveFocus()

                        delegate: ColumnLayout {
                            id: entryItem

                            required property var modelData
                            required property int index

                            readonly property bool startsGroup: modelData.group.length > 0
                                && (index === 0 || root.visibleModules[index - 1].group !== modelData.group)

                            width: ListView.view.width - ListView.view.leftMargin - ListView.view.rightMargin
                            spacing: 0

                            // Group title (e.g. "About"), not a page.
                            QQC2.Label {
                                Layout.fillWidth: true
                                Layout.topMargin: Kirigami.Units.largeSpacing * 2
                                Layout.bottomMargin: Kirigami.Units.smallSpacing
                                Layout.leftMargin: Kirigami.Units.largeSpacing
                                visible: entryItem.startsGroup
                                text: entryItem.modelData.group
                                elide: Text.ElideRight
                                font.pointSize: Kirigami.Theme.smallFont.pointSize
                                font.weight: Font.DemiBold
                                color: Kirigami.ColorUtils.linearInterpolation(
                                    Kirigami.Theme.backgroundColor, Kirigami.Theme.textColor, 0.7)
                                Accessible.role: Accessible.Heading
                            }

                            Delegates.RoundedItemDelegate {
                                id: entryDelegate
                                Layout.fillWidth: true

                                // The selected entry uses the Selection colors:
                                // accent background, matching text color.
                                Kirigami.Theme.colorSet: checked ? Kirigami.Theme.Selection : Kirigami.Theme.Window
                                Kirigami.Theme.inherit: false

                                verticalPadding: Math.round(Kirigami.Units.smallSpacing / 2)
                                implicitHeight: Math.max(Math.round(Kirigami.Units.gridUnit * 1.5),
                                                         Kirigami.Units.iconSizes.smallMedium + 2 * verticalPadding)
                                    + topInset + bottomInset
                                icon.width: Kirigami.Units.iconSizes.smallMedium
                                icon.height: Kirigami.Units.iconSizes.smallMedium

                                text: entryItem.modelData.text
                                icon.name: entryItem.modelData.iconName
                                checkable: true
                                checked: entryItem.modelData.moduleId === root.currentModule
                                highlighted: checked
                                focusPolicy: Qt.NoFocus

                                Accessible.name: text
                                Accessible.description: i18n("Settings page: %1", text)

                                // Clicking the selected entry must keep it checked.
                                onToggled: checked = Qt.binding(() => entryItem.modelData.moduleId === root.currentModule)
                                onClicked: root.openModule(entryItem.modelData.moduleId)

                                // Keyboard focus on the list marks the selected entry.
                                Rectangle {
                                    anchors.fill: parent
                                    anchors.leftMargin: entryDelegate.leftInset + 2
                                    anchors.rightMargin: entryDelegate.rightInset + 2
                                    anchors.topMargin: entryDelegate.topInset + 2
                                    anchors.bottomMargin: entryDelegate.bottomInset + 2
                                    visible: entryDelegate.checked && sidebarList.activeFocus
                                    radius: Kirigami.Units.cornerRadius
                                    color: Qt.alpha(Kirigami.Theme.backgroundColor, 0)
                                    border.width: 1
                                    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.8)
                                }
                            }
                        }
                    }
                }
            }
        }

        Kirigami.Separator {
            Layout.fillHeight: true
        }

        // Content area
        Loader {
            id: contentLoader
            objectName: "settingsPageLoader"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            sourceComponent: root.currentModule.length > 0 ? root.componentFor(root.currentModule) : null
        }
    }
}
