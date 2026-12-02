// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "application.h"

#include "krema.h"
#include "models/dockactions.h"
#include "models/dockitemsmodel.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/recentappsmodel.h"
#include "models/sectionitemsmodel.h"
#include "models/taskbackend.h"
#include "models/taskiconprovider.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"

#include <KAboutData>
#include <KActionCollection>
#include <KConfigGroup>
#include <KCrash>
#include <KDBusService>
#include <KGlobalAccel>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QAction>
#include <QIcon>
#include <QLoggingCategory>
#include <QQuickStyle>
#include <QtQml>

#include <algorithm>

Q_LOGGING_CATEGORY(lcApp, "krema.app")

// Static library resources must be explicitly initialized.
// Must be called from global namespace, not inside krema namespace.
static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace krema
{

Application::Application(int &argc, char **argv)
    : QApplication(argc, argv)
{
}

Application::~Application()
{
    TaskIconProvider::clearRawIcons();
}

KAboutData Application::makeAboutData()
{
    KAboutData aboutData(QStringLiteral("krema"), i18n("Krema"), QStringLiteral(KREMA_VERSION_STRING), i18n("A dock for KDE Plasma 6"), KAboutLicense::GPL_V3);
    aboutData.addAuthor(i18n("Byeonghoon Yoo"), {}, QStringLiteral("bhyoo@bhyoo.com"));
    aboutData.setOrganizationDomain(QByteArrayLiteral("bhyoo.com"));
    aboutData.setHomepage(QStringLiteral("https://krema.bhyoo.com/"));
    aboutData.setBugAddress(QByteArrayLiteral("https://github.com/isac322/krema/issues"));
    aboutData.setDesktopFileName(QStringLiteral("com.bhyoo.krema"));
    return aboutData;
}

void Application::connectSettingsAutoSave(KremaSettings *settings, QObject *context)
{
    auto saveSettings = [settings]() {
        // A live icon-size drag saves once when it ends (DockView::endIconResize).
        if (settings->property("kremaDeferSave").toBool()) {
            return;
        }
        settings->save();
    };
    connect(settings, &KremaSettings::IconSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconSpacingChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconOpacityActiveChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconOpacityInactiveChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconOpacityMinimizedChanged, context, saveSettings);
    connect(settings, &KremaSettings::MaxZoomFactorChanged, context, saveSettings);
    connect(settings, &KremaSettings::MacMagnificationChanged, context, saveSettings);
    connect(settings, &KremaSettings::MagnificationSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomStyleChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomAnimationPresetChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomInDurationChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomOutDurationChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomInEasingChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomOutEasingChanged, context, saveSettings);
    connect(settings, &KremaSettings::CornerRadiusChanged, context, saveSettings);
    connect(settings, &KremaSettings::FloatingChanged, context, saveSettings);
    connect(settings, &KremaSettings::FloatingMarginChanged, context, saveSettings);
    connect(settings, &KremaSettings::FloatingMarginReferenceChanged, context, saveSettings);
    connect(settings, &KremaSettings::BackgroundOpacityChanged, context, saveSettings);
    connect(settings, &KremaSettings::BackgroundStyleChanged, context, saveSettings);
    connect(settings, &KremaSettings::TintColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::VisibilityModeChanged, context, saveSettings);
    connect(settings, &KremaSettings::EdgeChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::HideDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::RevealTriggerLocationChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewEnabledChanged, context, saveSettings);
    connect(settings, &KremaSettings::SingleWindowClickActionChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewThumbnailSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewHoverDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewHideDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowEnabledChanged, context, saveSettings);
    connect(settings, &KremaSettings::GroupedWindowClickActionChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowLightXChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowLightYChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowLightZChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowLightRadiusChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowIntensityChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShadowElevationChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconNormalizationChanged, context, saveSettings);
    connect(settings, &KremaSettings::AttentionAnimationChanged, context, saveSettings);
    connect(settings, &KremaSettings::VirtualDesktopModeChanged, context, saveSettings);
    connect(settings, &KremaSettings::OtherDesktopOpacityChanged, context, saveSettings);
    connect(settings, &KremaSettings::MonitorModeChanged, context, saveSettings);
    connect(settings, &KremaSettings::SelectedOutputsChanged, context, saveSettings);
    connect(settings, &KremaSettings::FollowActiveTriggerChanged, context, saveSettings);
    connect(settings, &KremaSettings::ScreenTransitionChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconScaleChanged, context, saveSettings);
    connect(settings, &KremaSettings::AttentionAnimationDurationChanged, context, saveSettings);
    connect(settings, &KremaSettings::BadgeDisplayModeChanged, context, saveSettings);
    connect(settings, &KremaSettings::BadgePositionChanged, context, saveSettings);
    connect(settings, &KremaSettings::BadgeUseAccentColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::BadgeCustomColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::UseSystemColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::UseAccentColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::DodgeActiveOnlyChanged, context, saveSettings);
    connect(settings, &KremaSettings::ReserveScreenSpaceChanged, context, saveSettings);
    connect(settings, &KremaSettings::SeparateLaunchersChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowRecentAppsChanged, context, saveSettings);
    connect(settings, &KremaSettings::RecentAppsCountChanged, context, saveSettings);
    connect(settings, &KremaSettings::RecentAppsExcludedChanged, context, saveSettings);
    connect(settings, &KremaSettings::DockFoldersChanged, context, saveSettings);
    connect(settings, &KremaSettings::StackGridIconSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::StackFanIconSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::StackFanCountChanged, context, saveSettings);
    connect(settings, &KremaSettings::StackListCountChanged, context, saveSettings);
    connect(settings, &KremaSettings::StackGridWidthChanged, context, saveSettings);
    connect(settings, &KremaSettings::StackGridHeightChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowMinimizedWindowsChanged, context, saveSettings);
    connect(settings, &KremaSettings::SnapshotBadgeSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowTrashChanged, context, saveSettings);
    connect(settings, &KremaSettings::SpaciousSeparatorsChanged, context, saveSettings);
    connect(settings, &KremaSettings::SeparatorHeightChanged, context, saveSettings);
    connect(settings, &KremaSettings::ResizeFromSeparatorsChanged, context, saveSettings);
    connect(settings, &KremaSettings::StillSeparatorsChanged, context, saveSettings);
    connect(settings, &KremaSettings::SingleRunningIndicatorChanged, context, saveSettings);
    connect(settings, &KremaSettings::TrashIconThemeChanged, context, saveSettings);
}

void Application::migrateLegacySettings(KremaSettings *settings)
{
    // Krema 0.10 stored a single ZoomAnimationDuration (only when changed from
    // its 100 ms default) applied with an ease-out curve to both directions.
    // Map it to the Custom preset with the same duration and easing, so the
    // upgraded dock keeps exactly the old feel, and drop the obsolete key.
    // "General" is the krema.kcfg group holding the zoom entries.
    KConfigGroup group = settings->config()->group(QStringLiteral("General"));
    const QString legacyKey = QStringLiteral("ZoomAnimationDuration");
    if (!group.hasKey(legacyKey)) {
        return;
    }

    if (!group.hasKey(QStringLiteral("ZoomAnimationPreset"))) {
        constexpr int customPreset = 4;
        constexpr int easeOut = 2;
        const int duration = std::clamp(group.readEntry(legacyKey, 100), 0, 1000);
        settings->setZoomAnimationPreset(customPreset);
        settings->setZoomInDuration(duration);
        settings->setZoomOutDuration(duration);
        settings->setZoomInEasing(easeOut);
        settings->setZoomOutEasing(easeOut);
    }

    group.deleteEntry(legacyKey);
    settings->save();
}

int Application::run(const KAboutData &aboutData)
{
    // Ensure Qt Quick Controls use the KDE Plasma style (needed for Kirigami theming)
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }

    // Initialize KDE crash handler (must be called early)
    KCrash::initialize();

    // Set up KDE application metadata (required for KGlobalAccel, D-Bus, etc.);
    // also sets the desktop file name.
    KAboutData::setApplicationData(aboutData);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("com.bhyoo.krema")));

    // Enforce single instance via D-Bus (exits if another instance is already running)
    KDBusService service(KDBusService::Unique);
    connect(&service, &KDBusService::activateRequested, this, [](const QStringList &args, const QString &) {
        qCInfo(lcApp) << "Another instance attempted to start, ignoring. args:" << args;
    });

    // Initialize Qt resources from static library
    initResources();

    // Opt into the layer-shell platform plugin. Equivalent to the deprecated
    // LayerShellQt::Shell::useLayerShell() (it only sets this variable); must
    // happen before the first QWindow is created.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

    // Load settings from KConfig (~/.config/kremarc)
    m_settings = std::make_unique<KremaSettings>();
    m_settings->load();
    migrateLegacySettings(m_settings.get());

    // Create data model
    if (!tasks::Backend::instance().ensureLoaded()) {
        qCCritical(lcApp).noquote() << "Krema cannot start:" << tasks::Backend::instance().errorString()
                                    << ". plasma-workspace's org.kde.taskmanager and org.kde.notificationmanager QML modules are required.";
        return 1;
    }
    m_dockModel = std::make_unique<DockModel>();
    m_dockModel->setPinnedLaunchers(m_settings->pinnedLaunchers());
    m_dockModel->setSeparateLaunchers(m_settings->separateLaunchers());

    // Trailing section (folders, minimized windows, Trash) and the flat list of
    // every dock row that the dock's Repeater shows.
    m_sectionItems = std::make_unique<SectionItemsModel>();
    m_sectionItems->setShowTrash(m_settings->showTrash());
    m_sectionItems->setTrashIconTheme(m_settings->trashIconTheme());
    m_sectionItems->setShowMinimizedWindows(m_settings->showMinimizedWindows());
    m_sectionItems->setFolders(m_settings->dockFolders());
    m_sectionItems->setTasksModel(m_dockModel->tasksModel());
    m_recentApps = std::make_unique<RecentAppsModel>(m_dockModel->tasksModel());
    m_recentApps->setExcludedApps(m_settings->recentAppsExcluded());
    m_recentApps->setClosedApps(m_settings->recentApps());
    m_recentApps->setMaximum(m_settings->recentAppsCount());
    m_recentApps->setEnabled(m_settings->showRecentApps());
    m_dockItems = std::make_unique<DockItemsModel>(m_dockModel->tasksModel(), m_recentApps.get(), m_sectionItems.get());

    // Create notification trackers (before QML loading)
    m_notificationTracker = std::make_unique<NotificationTracker>();
    m_launcherEntryTracker = std::make_unique<LauncherEntryTracker>();

    // Register global QML singletons (must be before any QML loading)
    // Use qmlRegisterSingletonType (not qmlRegisterSingletonInstance) so multiple
    // QML engines (dock + settings window) can access the same C++ objects.
    auto *model = m_dockModel.get();
    qmlRegisterSingletonType<DockModel>("com.bhyoo.krema", 1, 0, "DockModel", [model](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(model, QQmlEngine::CppOwnership);
        return model;
    });
    auto *sectionItems = m_sectionItems.get();
    qmlRegisterSingletonType<SectionItemsModel>("com.bhyoo.krema", 1, 0, "DockSections", [sectionItems](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(sectionItems, QQmlEngine::CppOwnership);
        return sectionItems;
    });
    auto *recentApps = m_recentApps.get();
    qmlRegisterSingletonType<RecentAppsModel>("com.bhyoo.krema", 1, 0, "DockRecents", [recentApps](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(recentApps, QQmlEngine::CppOwnership);
        return recentApps;
    });
    auto *dockItems = m_dockItems.get();
    qmlRegisterSingletonType<DockItemsModel>("com.bhyoo.krema", 1, 0, "DockItems", [dockItems](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(dockItems, QQmlEngine::CppOwnership);
        return dockItems;
    });
    auto *settings = m_settings.get();
    qmlRegisterSingletonType<KremaSettings>("com.bhyoo.krema", 1, 0, "DockSettings", [settings](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(settings, QQmlEngine::CppOwnership);
        return settings;
    });
    auto *tracker = m_notificationTracker.get();
    qmlRegisterSingletonType<NotificationTracker>("com.bhyoo.krema", 1, 0, "NotificationTracker", [tracker](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(tracker, QQmlEngine::CppOwnership);
        return tracker;
    });
    auto *launcherEntries = m_launcherEntryTracker.get();
    qmlRegisterSingletonType<LauncherEntryTracker>("com.bhyoo.krema", 1, 0, "LauncherEntryTracker", [launcherEntries](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(launcherEntries, QQmlEngine::CppOwnership);
        return launcherEntries;
    });

    // Create and initialize the multi-dock manager (creates DockShell(s) based on monitor mode).
    // Placement uses the Plasma primary output (kde_output_order_v1); wait for
    // KWin's first order list when the protocol is present so the dock does not
    // briefly land on the wrong (first-announced) output before moving.
    m_dockManager = std::make_unique<MultiDockManager>(m_settings.get(), m_dockModel.get(), m_notificationTracker.get(), this);
    auto *outputOrder = OutputOrderMonitor::instance();
    if (outputOrder->orderReady()) {
        m_dockManager->initialize();
    } else {
        connect(outputOrder, &OutputOrderMonitor::orderReadyChanged, this, [this] {
            m_dockManager->initialize();
        });
    }

    // Apply initial virtual desktop display mode
    m_dockModel->setVirtualDesktopMode(m_settings->virtualDesktopMode());

    // Auto-save pinned launchers when they change on any shell
    connect(m_dockManager.get(), &MultiDockManager::pinnedLaunchersChanged, this, [this]() {
        m_settings->setPinnedLaunchers(m_dockModel->pinnedLaunchers());
        m_settings->save();
    });

    // Auto-save on any setting change
    auto *s = m_settings.get();
    connectSettingsAutoSave(s, this);

    // Virtual desktop mode change
    connect(s, &KremaSettings::VirtualDesktopModeChanged, this, [this]() {
        m_dockModel->setVirtualDesktopMode(m_settings->virtualDesktopMode());
    });

    // Keep task partitioning in sync with the live settings page.
    connect(s, &KremaSettings::SeparateLaunchersChanged, this, [this]() {
        m_dockModel->setSeparateLaunchers(m_settings->separateLaunchers());
    });
    connect(s, &KremaSettings::ShowTrashChanged, this, [this]() {
        m_sectionItems->setShowTrash(m_settings->showTrash());
    });
    connect(s, &KremaSettings::ShowRecentAppsChanged, this, [this]() {
        m_recentApps->setEnabled(m_settings->showRecentApps());
    });
    connect(s, &KremaSettings::RecentAppsCountChanged, this, [this]() {
        m_recentApps->setMaximum(m_settings->recentAppsCount());
    });
    connect(s, &KremaSettings::RecentAppsExcludedChanged, this, [this]() {
        m_recentApps->setExcludedApps(m_settings->recentAppsExcluded());
    });
    // The recents list is runtime state the settings file keeps across restarts.
    connect(m_recentApps.get(), &RecentAppsModel::closedAppsChanged, this, [this]() {
        m_settings->setRecentApps(m_recentApps->closedApps());
        m_settings->save();
    });
    // "Keep in Dock" pins the app like the task menu's "Pin to Dock".
    connect(m_recentApps.get(), &RecentAppsModel::pinRequested, this, [this](const QUrl &url) {
        if (DockShell *shell = m_dockManager->primaryShell()) {
            shell->actions()->addLauncher(url);
        }
    });
    connect(s, &KremaSettings::DockFoldersChanged, this, [this]() {
        m_sectionItems->setFolders(m_settings->dockFolders());
    });
    // Folder menu changes (sort, display, view, removal) are kept in settings.
    connect(m_sectionItems.get(), &SectionItemsModel::foldersChanged, this, [this]() {
        m_settings->setDockFolders(m_sectionItems->folders());
    });
    connect(s, &KremaSettings::ShowMinimizedWindowsChanged, this, [this]() {
        m_sectionItems->setShowMinimizedWindows(m_settings->showMinimizedWindows());
    });
    connect(s, &KremaSettings::TrashIconThemeChanged, this, [this]() {
        m_sectionItems->setTrashIconTheme(m_settings->trashIconTheme());
    });

    // Monitor mode change
    connect(s, &KremaSettings::MonitorModeChanged, this, [this]() {
        m_dockManager->setMonitorMode(static_cast<MultiDockManager::MonitorMode>(m_settings->monitorMode()));
    });

    // The dock window is now created with layer-shell.
    // Unset the env var so child processes (launched apps) don't inherit it.
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");

    // Register global shortcuts (KGlobalAccel)
    registerGlobalShortcuts();

    return exec();
}

void Application::registerGlobalShortcuts()
{
    m_actionCollection = new KActionCollection(this, QStringLiteral("krema"));
    auto *kga = KGlobalAccel::self();

    // Toggle dock visibility: Meta+`
    auto *toggleAction = m_actionCollection->addAction(QStringLiteral("toggle-dock"));
    toggleAction->setText(i18nc("@action global shortcut", "Toggle Dock"));
    kga->setDefaultShortcut(toggleAction, {QKeySequence(Qt::META | Qt::Key_QuoteLeft)});
    kga->setShortcut(toggleAction, {QKeySequence(Qt::META | Qt::Key_QuoteLeft)});
    connect(toggleAction, &QAction::triggered, this, [this]() {
        if (auto *shell = m_dockManager->activeShell()) {
            shell->view()->visibilityController()->toggleVisibility();
        }
    });

    // Focus dock for keyboard navigation: Meta+Alt+D (like Plasma's "Move keyboard
    // focus between panels", Meta+Alt+P). No stock Plasma 6 component claims it;
    // the former default Meta+F5 is KWin's "Move Mouse to Focus", which always wins
    // the key and makes kglobalacceld < 6.7 drop it from this action entirely.
    // In multi-monitor mode, focuses the dock on the screen containing the cursor;
    // in Follow Active mode, the dock on the active screen.
    auto *focusDockAction = m_actionCollection->addAction(QStringLiteral("focus-dock"));
    focusDockAction->setText(i18nc("@action global shortcut", "Focus Dock"));
    const QList<QKeySequence> focusDockShortcut{QKeySequence(Qt::META | Qt::ALT | Qt::Key_D)};
    kga->setDefaultShortcut(focusDockAction, focusDockShortcut);
    kga->setShortcut(focusDockAction, focusDockShortcut);
    // Autoloading keeps the stored shortcut. Move users still on the old default
    // (which never reaches krema on stock KWin) to the new one.
    if (kga->shortcut(focusDockAction) == QList<QKeySequence>{QKeySequence(Qt::META | Qt::Key_F5)}) {
        kga->setShortcut(focusDockAction, focusDockShortcut, KGlobalAccel::NoAutoloading);
    }
    connect(focusDockAction, &QAction::triggered, this, [this]() {
        if (auto *shell = m_dockManager->shellAtCursor()) {
            shell->focusDock();
        }
    });

    // Meta+1..9: Activate N-th app (targets primary dock)
    for (int i = 1; i <= 9; ++i) {
        auto *activateAction = m_actionCollection->addAction(QStringLiteral("activate-entry-%1").arg(i));
        activateAction->setText(i18nc("@action global shortcut", "Activate Entry %1", i));
        const auto seq = QKeySequence(Qt::META | static_cast<Qt::Key>(Qt::Key_1 + i - 1));
        kga->setDefaultShortcut(activateAction, {seq});
        kga->setShortcut(activateAction, {seq});
        connect(activateAction, &QAction::triggered, this, [this, i]() {
            if (auto *shell = m_dockManager->activeShell()) {
                shell->actions()->activate(i - 1);
            }
        });
    }

    // Meta+Shift+1..9: New instance of N-th app (targets primary dock)
    for (int i = 1; i <= 9; ++i) {
        auto *newInstanceAction = m_actionCollection->addAction(QStringLiteral("new-instance-entry-%1").arg(i));
        newInstanceAction->setText(i18nc("@action global shortcut", "New Instance of Entry %1", i));
        const auto seq = QKeySequence(Qt::META | Qt::SHIFT | static_cast<Qt::Key>(Qt::Key_1 + i - 1));
        kga->setDefaultShortcut(newInstanceAction, {seq});
        kga->setShortcut(newInstanceAction, {seq});
        connect(newInstanceAction, &QAction::triggered, this, [this, i]() {
            if (auto *shell = m_dockManager->activeShell()) {
                shell->actions()->newInstance(i - 1);
            }
        });
    }

    qCDebug(lcApp) << "Global shortcuts registered";
}

} // namespace krema
