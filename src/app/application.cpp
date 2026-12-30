// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "application.h"

#include "config/decorations.h"
#include "config/menulayout.h"
#include "krema.h"
#include "models/appmedia.h"
#include "models/attentiontracker.h"
#include "models/backgroundapps.h"
#include "models/dockactions.h"
#include "models/dockmodel.h"
#include "models/folderstacks.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "models/recentapps.h"
#include "models/taskbackend.h"
#include "models/taskiconprovider.h"
#include "restart.h"
#include "shell/attentionreveal.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/dockvisibilitycontroller.h"
#include "shell/materialbackdrop.h"
#include "shell/multidockmanager.h"
#include "shell/outputordermonitor.h"
#include "style/backgroundstyle.h"
#include "utils/zoomlayoutvariant.h"

#include <KAboutData>
#include <KActionCollection>
#include <KConfigGroup>
#include <KCrash>
#include <KDBusService>
#include <KGlobalAccel>
#include <KLocalizedString>
#include <KSharedConfig>
#include <KSignalHandler>

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QIcon>
#include <QLoggingCategory>
#include <QPointer>
#include <QQuickStyle>
#include <QTimer>
#include <QtQml>

#include <algorithm>
#include <array>
#include <csignal>

Q_LOGGING_CATEGORY(lcApp, "krema.app", QtInfoMsg)

// Static library resources must be explicitly initialized.
// Must be called from global namespace, not inside krema namespace.
static void initResources()
{
    Q_INIT_RESOURCE(qml);
}
#include <chrono>
#include <utility>

using namespace std::chrono_literals;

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

namespace
{

/// Saves every change at once, except while a button is held: saving waits for
/// the disk, which would hold up each step of a drag. Such a change is saved
/// when the button is let go or the value has rested for a moment, because a
/// release may never come, and at the latest when Krema quits.
class SettingsSaver : public QObject
{
public:
    SettingsSaver(KremaSettings *settings, QObject *parent)
        : QObject(parent)
        , m_settings(settings)
    {
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, &SettingsSaver::flush);
        if (auto *app = QCoreApplication::instance()) {
            connect(app, &QCoreApplication::aboutToQuit, this, &SettingsSaver::flush);
        }
    }

    ~SettingsSaver() override
    {
        flush();
    }

    void schedule()
    {
        m_isPending = true;
        if (QGuiApplication::mouseButtons() == Qt::NoButton) {
            flush();
        } else {
            m_timer.start(300ms);
            qApp->installEventFilter(this);
        }
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonRelease && QGuiApplication::mouseButtons() == Qt::NoButton) {
            m_timer.start(0ms); // after the controls have handled it
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void flush()
    {
        m_timer.stop();
        if (qApp) {
            qApp->removeEventFilter(this);
        }
        if (std::exchange(m_isPending, false) && m_settings) {
            m_settings->save();
        }
    }

    QPointer<KremaSettings> m_settings;
    QTimer m_timer;
    bool m_isPending = false;
};

} // namespace

void Application::connectSettingsAutoSave(KremaSettings *settings, QObject *context)
{
    auto *saver = new SettingsSaver(settings, context);
    const auto saveSettings = [saver] {
        saver->schedule();
    };
    connect(settings, &KremaSettings::IconSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconSpacingChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShrinkToFitChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconOpacityActiveChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconOpacityInactiveChanged, context, saveSettings);
    connect(settings, &KremaSettings::IconOpacityMinimizedChanged, context, saveSettings);
    connect(settings, &KremaSettings::MaxZoomFactorChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomStyleChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomSpreadFactorChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomShapeChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomCurveChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomAnimationPresetChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomInDurationChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomOutDurationChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomInEasingChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomOutEasingChanged, context, saveSettings);
    connect(settings, &KremaSettings::ZoomFollowDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::CornerRadiusChanged, context, saveSettings);
    connect(settings, &KremaSettings::CornerShapeChanged, context, saveSettings);
    connect(settings, &KremaSettings::FloatingChanged, context, saveSettings);
    connect(settings, &KremaSettings::FloatingMarginChanged, context, saveSettings);
    connect(settings, &KremaSettings::FloatingMarginReferenceChanged, context, saveSettings);
    connect(settings, &KremaSettings::BackgroundOpacityChanged, context, saveSettings);
    connect(settings, &KremaSettings::BackgroundStyleChanged, context, saveSettings);
    connect(settings, &KremaSettings::AcrylicBlurChanged, context, saveSettings);
    connect(settings, &KremaSettings::GlassDiffusionChanged, context, saveSettings);
    connect(settings, &KremaSettings::GlassCornerRadiusChanged, context, saveSettings);
    connect(settings, &KremaSettings::GlassCornerShapeChanged, context, saveSettings);
    connect(settings, &KremaSettings::TintColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::BorderEnabledChanged, context, saveSettings);
    connect(settings, &KremaSettings::BorderWidthChanged, context, saveSettings);
    connect(settings, &KremaSettings::BorderColorSourceChanged, context, saveSettings);
    connect(settings, &KremaSettings::BorderColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::VisibilityModeChanged, context, saveSettings);
    connect(settings, &KremaSettings::EdgeChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::HideDelayChanged, context, saveSettings);
    connect(settings, &KremaSettings::RevealTriggerLocationChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewEnabledChanged, context, saveSettings);
    connect(settings, &KremaSettings::SingleWindowClickActionChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewThumbnailSizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewStyleChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewOpenMotionChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewSwitchMotionChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewWindowMotionChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewPickMotionChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewMotionSpeedChanged, context, saveSettings);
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
    connect(settings, &KremaSettings::ShadowIconElevationChanged, context, saveSettings);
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
    connect(settings, &KremaSettings::WindowDecorationChanged, context, saveSettings);
    connect(settings, &KremaSettings::BadgeDecorationChanged, context, saveSettings);
    connect(settings, &KremaSettings::StatusDecorationChanged, context, saveSettings);
    connect(settings, &KremaSettings::AudioDecorationChanged, context, saveSettings);
    connect(settings, &KremaSettings::PreviewMediaControlsChanged, context, saveSettings);
    connect(settings, &KremaSettings::BackgroundPlayersChanged, context, saveSettings);
    connect(settings, &KremaSettings::ProgressDecorationChanged, context, saveSettings);
    connect(settings, &KremaSettings::UseSystemColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::UseAccentColorChanged, context, saveSettings);
    connect(settings, &KremaSettings::DodgeActiveOnlyChanged, context, saveSettings);
    connect(settings, &KremaSettings::RevealOnAttentionChanged, context, saveSettings);
    connect(settings, &KremaSettings::AttentionRevealDurationChanged, context, saveSettings);
    connect(settings, &KremaSettings::RevealOnMinimizeChanged, context, saveSettings);
    connect(settings, &KremaSettings::ReserveScreenSpaceChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowMinimizedWindowsChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowRecentAppsChanged, context, saveSettings);
    connect(settings, &KremaSettings::RecentAppsCountChanged, context, saveSettings);
    connect(settings, &KremaSettings::RecentAppsExcludedChanged, context, saveSettings);
    connect(settings, &KremaSettings::PinnedLaunchersChanged, context, saveSettings);
    connect(settings, &KremaSettings::ShowTrashChanged, context, saveSettings);
    connect(settings, &KremaSettings::TrashSlotChanged, context, saveSettings);
    connect(settings, &KremaSettings::DockFoldersChanged, context, saveSettings);
    connect(settings, &KremaSettings::SeparateLaunchersChanged, context, saveSettings);
    connect(settings, &KremaSettings::SeparateRestChanged, context, saveSettings);
    connect(settings, &KremaSettings::DividerMarginChanged, context, saveSettings);
    connect(settings, &KremaSettings::DividerMarginsSeparateChanged, context, saveSettings);
    connect(settings, &KremaSettings::DividerMarginsSetChanged, context, saveSettings);
    connect(settings, &KremaSettings::LaunchersDividerMarginChanged, context, saveSettings);
    connect(settings, &KremaSettings::RestDividerMarginChanged, context, saveSettings);
    connect(settings, &KremaSettings::MenuGroupsChanged, context, saveSettings);
    connect(settings, &KremaSettings::MenuHiddenChanged, context, saveSettings);
    connect(settings, &KremaSettings::MenuOrderChanged, context, saveSettings);
    connect(settings, &KremaSettings::MenuInlineChanged, context, saveSettings);
    connect(settings, &KremaSettings::MenuRecentCountChanged, context, saveSettings);
    connect(settings, &KremaSettings::MenuOwnChanged, context, saveSettings);
    connect(settings, &KremaSettings::AppMenuEnabledChanged, context, saveSettings);
    connect(settings, &KremaSettings::AppMenuPositionChanged, context, saveSettings);
    connect(settings, &KremaSettings::LanguageChanged, context, saveSettings);
}

void Application::migrateLegacySettings(KremaSettings *settings)
{
    // "General" is the krema.kcfg group holding the zoom entries.
    KConfigGroup group = settings->config()->group(QStringLiteral("General"));
    constexpr int customPreset = 4;
    bool changed = migrateDecorationSettings(settings);

    // Krema 0.10 stored a single ZoomAnimationDuration (only when changed from
    // its 100 ms default) applied with an ease-out curve to both directions.
    // Map it to the Custom preset with the same duration and easing, so the
    // upgraded dock keeps exactly the old feel, and drop the obsolete key.
    const QString legacyKey = QStringLiteral("ZoomAnimationDuration");
    if (group.hasKey(legacyKey)) {
        if (!group.hasKey(QStringLiteral("ZoomAnimationPreset"))) {
            constexpr int easeOut = 2;
            const int duration = std::clamp(group.readEntry(legacyKey, 100), 0, 1000);
            settings->setZoomAnimationPreset(customPreset);
            settings->setZoomInDuration(duration);
            settings->setZoomOutDuration(duration);
            settings->setZoomInEasing(easeOut);
            settings->setZoomOutEasing(easeOut);
        }
        group.deleteEntry(legacyKey);
        changed = true;
    }

    // Control points in a file edited by hand that are incomplete or make the
    // curve rise: store what the dock makes of them, so that Settings shows the
    // same. Before Custom is first used none is set.
    const bool isCustom = settings->zoomShape() == static_cast<int>(ZoomCurve::Shape::Custom);
    if (isCustom || !settings->zoomCurve().isEmpty()) {
        if (const QList<int> used = zoomCurvePercent(zoomCurvePoints(settings->zoomCurve())); used != settings->zoomCurve()) {
            settings->setZoomCurve(used);
            changed = true;
        }
    }

    // Before ZoomFollowDelay existed, the Custom zoom stayed on the pointer:
    // keep it there for everyone who has a Custom animation. KConfig does not
    // store a value that equals the default, so a missing key alone cannot
    // tell an old Custom animation from a delay set to the default since; the
    // marker makes this run once per configuration.
    const QString followDelayMarker = QStringLiteral("ZoomFollowDelayMigrated");
    if (!group.hasKey(followDelayMarker)) {
        const auto isStored = [&group](const char *key) {
            return group.hasKey(key);
        };
        constexpr std::array customKeys{"ZoomInDuration", "ZoomOutDuration", "ZoomInEasing", "ZoomOutEasing"};
        const bool hasCustom = settings->zoomAnimationPreset() == customPreset || std::ranges::any_of(customKeys, isStored);
        if (hasCustom && !isStored("ZoomFollowDelay")) {
            settings->setZoomFollowDelay(0);
        }
        group.writeEntry(followDelayMarker, true);
        changed = true;
    }

    if (changed) {
        settings->save();
    }
}

namespace
{

// The realtime portal can report a budget of 0 µs: without rtkit, or when it
// could not ask rtkit at its own start (flatpak/xdg-desktop-portal#2110).
// PipeWire then sets RLIMIT_RTTIME to 0 for the whole process with the first
// window preview, and the kernel answers that with SIGKILL sooner or later, also
// without realtime threads. Previews need none, so PipeWire is kept from asking
// until the portal gives another answer. Launched apps inherit the variable:
// only a budget of 0, which would kill them as well, may leave it set.
// PipeWire's development branch after 1.6 still takes the 0, but no longer
// reads the variable.
void keepPipeWireFromZeroRealtimeLimit(QObject *parent)
{
    static constexpr const char *variable = "DISABLE_RTKIT";
    if (qEnvironmentVariableIsSet(variable)) {
        return; // the user's choice
    }
    qputenv(variable, "1");

    const QString portal = QStringLiteral("org.freedesktop.portal.Desktop");
    auto ask = [parent, portal, question = QPointer<QDBusPendingCallWatcher>()]() mutable {
        delete question; // an answer of the previous portal no longer counts
        QDBusMessage get = QDBusMessage::createMethodCall(portal,
                                                          QStringLiteral("/org/freedesktop/portal/desktop"),
                                                          QStringLiteral("org.freedesktop.DBus.Properties"),
                                                          QStringLiteral("Get"));
        get << QStringLiteral("org.freedesktop.portal.Realtime") << QStringLiteral("RTTimeUSecMax");
        // PipeWire asks a running portal only.
        get.setAutoStartService(false);
        question = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(get), parent);
        QObject::connect(question, &QDBusPendingCallWatcher::finished, parent, [](QDBusPendingCallWatcher *answered) {
            answered->deleteLater();
            const QDBusPendingReply<QDBusVariant> budget = *answered;
            // There is nothing to ask, so PipeWire gets no 0 either. After any
            // other error, like a timeout, it still might.
            static const QStringList nothingToAsk{
                QStringLiteral("org.freedesktop.DBus.Error.NameHasNoOwner"),
                QStringLiteral("org.freedesktop.DBus.Error.ServiceUnknown"),
                QStringLiteral("org.freedesktop.DBus.Error.UnknownObject"),
                QStringLiteral("org.freedesktop.DBus.Error.UnknownInterface"),
                QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"),
                QStringLiteral("org.freedesktop.DBus.Error.UnknownProperty"),
                QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs"), // GDBus: no such interface or property
            };
            if (budget.isError() ? nothingToAsk.contains(budget.error().name()) : budget.value().variant().toLongLong() != 0) {
                qunsetenv(variable);
            }
        });
    };
    auto *owner = new QDBusServiceWatcher(portal, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange, parent);
    ask(); // before the copy below, which has to know this question
    QObject::connect(owner, &QDBusServiceWatcher::serviceOwnerChanged, parent, [ask]() mutable {
        qputenv(variable, "1");
        ask();
    });
}

} // namespace

int Application::run(const KAboutData &aboutData)
{
    // Ensure Qt Quick Controls use the KDE Plasma style (needed for Kirigami theming)
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }

    // While a dock moves off an unplugged monitor no dock window exists:
    // closing Settings then must not count as closing the last window.
    setQuitOnLastWindowClosed(false);
    // Nor may a finished KIO job (a folder listing, a launch) quit Krema while
    // there is no window yet: it releases the last QEventLoopLocker.
    setQuitLockEnabled(false);

    // Initialize KDE crash handler (must be called early)
    KCrash::initialize();

    // Set up KDE application metadata (required for KGlobalAccel, D-Bus, etc.);
    // also sets the desktop file name.
    KAboutData::setApplicationData(aboutData);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("com.bhyoo.krema")));

    // Enforce single instance via D-Bus (exits if another instance is already running)
    KDBusService service(KDBusService::Unique);

    // Initialize Qt resources from static library
    initResources();

    // Opt into the layer-shell platform plugin. Equivalent to the deprecated
    // LayerShellQt::Shell::useLayerShell() (it only sets this variable); must
    // happen before the first QWindow is created.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

    keepPipeWireFromZeroRealtimeLimit(this);

    // Load settings from KConfig (~/.config/kremarc)
    m_settings = std::make_unique<KremaSettings>();
    m_settings->load();
    migrateLegacySettings(m_settings.get());

    // KWin loads the effect while the docks are built, so that the first frame
    // already has the material.
    MaterialManager::instance()->setWanted(nullptr, styleReadsBackdrop(static_cast<BackgroundStyleType>(m_settings->backgroundStyle())));

    // Create data model
    if (!tasks::Backend::instance().ensureLoaded()) {
        qCCritical(lcApp).noquote() << "Krema cannot start:" << tasks::Backend::instance().errorString()
                                    << ". plasma-workspace's org.kde.taskmanager and org.kde.notificationmanager QML modules are required.";
        return 1;
    }
    m_dockModel = std::make_unique<DockModel>();
    m_dockModel->setPinnedLaunchers(m_settings->pinnedLaunchers());
    m_dockModel->setSeparateLaunchers(m_settings->separateLaunchers());
    setupRecentApps();
    if (FolderStacks::isAvailable()) {
        m_dockModel->stacks()->setEntries(m_settings->dockFolders());
    }
    m_dockModel->setMinimizedWindowsShown(m_settings->showMinimizedWindows());
    m_dockModel->setTrashSlot(m_settings->trashSlot());
    m_dockModel->setTrashVisible(m_settings->showTrash());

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
    auto *settings = m_settings.get();
    qmlRegisterSingletonType<KremaSettings>("com.bhyoo.krema", 1, 0, "DockSettings", [settings](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(settings, QQmlEngine::CppOwnership);
        return settings;
    });
    const auto *decorations = registerDecorations(settings);
    registerMenuLayout(settings);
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
    // Launching Krema again, e.g. from the application launcher, opens its
    // settings: the dock itself is already there.
    connect(&service, &KDBusService::activateRequested, m_dockManager.get(), &MultiDockManager::showSettings);
    setupAttentionReveal();
    auto *outputOrder = OutputOrderMonitor::instance();
    if (outputOrder->orderReady()) {
        m_dockManager->initialize();
    } else {
        connect(outputOrder, &OutputOrderMonitor::orderReadyChanged, this, [this] {
            m_dockManager->initialize();
        });
    }
    if (const QString page = Restart::takeSettingsPage(); !page.isEmpty()) {
        // From the event loop, when the docks have been set up.
        QTimer::singleShot(0, m_dockManager.get(), [this, page] {
            m_dockManager->showSettingsPage(page);
        });
    }

    // Apply initial virtual desktop display mode
    m_dockModel->setVirtualDesktopMode(m_settings->virtualDesktopMode());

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

    connect(s, &KremaSettings::ShowMinimizedWindowsChanged, this, [this]() {
        m_dockModel->setMinimizedWindowsShown(m_settings->showMinimizedWindows());
    });
    connect(s, &KremaSettings::ShowTrashChanged, this, [this]() {
        m_dockModel->setTrashVisible(m_settings->showTrash());
    });

    // Connect to media players and the audio server only for what is shown.
    const auto applyMediaSettings = [this, decorations]() {
        auto *media = m_dockModel->media();
        media->setPlayersEnabled(m_settings->previewMediaControls() || m_settings->backgroundPlayers());
        media->setAudioEnabled(decorations->audio()->shown() || m_settings->previewMediaControls());
        m_dockModel->backgroundApps()->setEnabled(m_settings->backgroundPlayers());
    };
    applyMediaSettings();
    connect(s, &KremaSettings::BackgroundPlayersChanged, this, applyMediaSettings);
    connect(decorations->audio(), &Decoration::changed, this, applyMediaSettings);
    connect(s, &KremaSettings::PreviewMediaControlsChanged, this, applyMediaSettings);

    // Monitor mode change
    connect(s, &KremaSettings::MonitorModeChanged, this, [this]() {
        m_dockManager->setMonitorMode(static_cast<MultiDockManager::MonitorMode>(m_settings->monitorMode()));
    });

    // The dock window is now created with layer-shell.
    // Unset the env var so child processes (launched apps) don't inherit it.
    qunsetenv("QT_WAYLAND_SHELL_INTEGRATION");

    // Register global shortcuts (KGlobalAccel)
    registerGlobalShortcuts();

    // Leave through the event loop when asked to stop, so that the KWin scripts
    // and temporary files are cleaned up.
    auto *signalHandler = KSignalHandler::self();
    signalHandler->watchSignal(SIGTERM);
    signalHandler->watchSignal(SIGINT);
    connect(signalHandler, &KSignalHandler::signalReceived, this, [] {
        QCoreApplication::exit(0);
    });

    const int exitCode = exec();
    if (Restart::isRequested()) {
        // The next instance must find the name free.
        service.unregister();
    }
    return exitCode;
}

void Application::setupRecentApps()
{
    auto *recentApps = m_dockModel->recentApps();
    if (!recentApps) {
        return; // no task model, which was logged
    }
    auto *s = m_settings.get();
    recentApps->setExcluded(s->recentAppsExcluded());
    recentApps->setLimit(s->recentAppsCount());
    connect(recentApps, &RecentApps::appsChanged, s, [s, recentApps] {
        s->setRecentApps(recentApps->apps());
        s->save();
    });
    if (s->showRecentApps()) {
        recentApps->setApps(s->recentApps());
        recentApps->setEnabled(true);
    } else if (!s->recentApps().isEmpty()) {
        // Switched off in the file.
        s->setRecentApps({});
        s->save();
    }
    connect(s, &KremaSettings::ShowRecentAppsChanged, recentApps, [s, recentApps] {
        recentApps->setEnabled(s->showRecentApps());
    });
    connect(s, &KremaSettings::RecentAppsCountChanged, recentApps, [s, recentApps] {
        recentApps->setLimit(s->recentAppsCount());
    });
    connect(s, &KremaSettings::RecentAppsExcludedChanged, recentApps, [s, recentApps] {
        recentApps->setExcluded(s->recentAppsExcluded());
    });
    // The task model empties as Krema quits; the apps go on running.
    connect(this, &QCoreApplication::aboutToQuit, recentApps, [s, recentApps] {
        disconnect(recentApps, nullptr, s, nullptr);
    });
}

void Application::setupAttentionReveal()
{
    m_attentionTracker = std::make_unique<AttentionTracker>(m_dockModel.get(), m_launcherEntryTracker.get(), m_notificationTracker.get());
    m_attentionReveal = std::make_unique<AttentionReveal>();
    connect(m_attentionTracker.get(), &AttentionTracker::updated, m_attentionReveal.get(), &AttentionReveal::update);

    const auto updateDnd = [this]() {
        m_attentionReveal->setInhibited(m_notificationTracker->dndActive());
    };
    connect(m_notificationTracker.get(), &NotificationTracker::dndActiveChanged, this, updateDnd);
    updateDnd();

    auto *s = m_settings.get();
    const auto updateDuration = [this, s]() {
        m_attentionReveal->setDuration(s->attentionRevealDuration() * 1000);
    };
    connect(s, &KremaSettings::AttentionRevealDurationChanged, this, updateDuration);
    updateDuration();

    const auto updateEnabled = [this, s]() {
        m_attentionTracker->setEnabled(s->revealOnAttention());
        if (!s->revealOnAttention()) {
            m_attentionReveal->reset();
        }
    };
    connect(s, &KremaSettings::RevealOnAttentionChanged, this, updateEnabled);
    updateEnabled();

    m_dockManager->setAttentionReveal(m_attentionReveal.get());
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
        m_dockManager->toggleDock();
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

    updateAppMenuShortcut();
    connect(m_settings.get(), &KremaSettings::AppMenuEnabledChanged, this, &Application::updateAppMenuShortcut);

    // Meta+1..9: Activate N-th app, not counting Trash (targets primary dock)
    for (int i = 1; i <= 9; ++i) {
        auto *activateAction = m_actionCollection->addAction(QStringLiteral("activate-entry-%1").arg(i));
        activateAction->setText(i18nc("@action global shortcut", "Activate Entry %1", i));
        const auto seq = QKeySequence(Qt::META | static_cast<Qt::Key>(Qt::Key_1 + i - 1));
        kga->setDefaultShortcut(activateAction, {seq});
        kga->setShortcut(activateAction, {seq});
        connect(activateAction, &QAction::triggered, this, [this, i]() {
            if (auto *shell = m_dockManager->activeShell()) {
                shell->actions()->activate(m_dockModel->itemIndex(i - 1));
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
                shell->actions()->newInstance(m_dockModel->itemIndex(i - 1));
            }
        });
    }

    qCDebug(lcApp) << "Global shortcuts registered";
}

void Application::updateAppMenuShortcut()
{
    // Offered in System Settings only while the button is enabled. An action
    // that is merely inactive would keep its key from other applications
    // (kglobalacceld before Plasma 6.7), so it is unregistered and Krema
    // remembers the user's key.
    const QString id = QStringLiteral("toggle-app-menu");
    auto *kga = KGlobalAccel::self();
    const bool enabled = m_settings->appMenuEnabled();
    auto *action = m_actionCollection->action(id);
    if (enabled && action) {
        return;
    }
    // A key without an action: the button was disabled while Krema was not running.
    if (!enabled && !action && kga->globalShortcut(m_actionCollection->componentName(), id).isEmpty()) {
        return;
    }

    if (!action) {
        action = m_actionCollection->addAction(id);
        action->setText(i18nc("@action global shortcut", "Open App Menu"));
        connect(action, &QAction::triggered, this, [this]() {
            if (auto *shell = m_dockManager->shellAtCursor()) {
                shell->toggleAppMenu();
            }
        });
        // No default key: Plasma's launcher owns Meta and Alt+F1.
        kga->setDefaultShortcut(action, {});
        kga->setShortcut(action, {});
    }

    KConfigGroup saved = m_settings->config()->group(QStringLiteral("Shortcuts"));
    QList<QKeySequence> keys = kga->shortcut(action);
    if (!enabled) {
        // Without a key now, a saved one is still waiting to become free.
        if (!keys.isEmpty()) {
            saved.writeEntry(id, QKeySequence::listToString(keys, QKeySequence::PortableText));
            saved.sync();
        }
        kga->removeAllShortcuts(action);
        delete m_actionCollection->takeAction(action);
        return;
    }

    if (!saved.hasKey(id)) {
        return;
    }
    if (keys.isEmpty()) {
        keys = QKeySequence::listFromString(saved.readEntry(id, QString()), QKeySequence::PortableText);
        // Newer kglobalacceld lets two applications share a key.
        keys.removeIf([](const QKeySequence &key) {
            return key.isEmpty() || !KGlobalAccel::isGlobalShortcutAvailable(key);
        });
        if (keys.isEmpty()) {
            return; // taken meanwhile: try again next time
        }
        kga->setShortcut(action, keys, KGlobalAccel::NoAutoloading);
    }
    saved.deleteEntry(id);
    saved.sync();
}

} // namespace krema
