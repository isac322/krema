// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "settingswindow.h"

#include "app/applanguage.h"
#include "app/restart.h"
#include "config/screensettings.h"
#include "krema.h"
#include "materialbackdrop.h"
#include "models/trashmanager.h"
#include "multidockmanager.h"
#include "outputordermonitor.h"
#include "platform/kwinversion.h"
#include "settingshistory.h"
#include "style/backgroundstyle.h"
#include "style/iconshadow.h"
#include "style/systemcolors.h"
#include "utils/pointerglide.h"
#include "utils/wholegc.h"
#include "utils/zoomlayoutvariant.h"

#include <KApplicationTrader>
#include <KConfigGroup>
#include <KLazyLocalizedString>
#include <KLocalizedQmlContext>
#include <KLocalizedString>
#include <KService>
#include <KSharedConfig>
#include <KWindowEffects>

#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QLoggingCategory>
#include <QPalette>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#ifdef __GLIBC__
#include <malloc.h>
#endif

Q_LOGGING_CATEGORY(lcSettingsWindow, "krema.settings.window", QtInfoMsg)

namespace
{

// Fallback when no screen is known (also gives the 16:9 aspect).
constexpr QSizeF kFallbackScreenSize(1920.0, 1080.0);

// Most pixels of the wallpaper kept while Settings is open: 32 MiB, plus as
// much and its mipmaps on the GPU. Sharp for a stage as wide as a 4K screen.
constexpr qreal kMaxWallpaperPixels = 3840.0 * 2160;

// Decodes a wallpaper file (the percent-encoded path as id) once for all
// previews, off the GUI thread. An Image cannot limit the size itself: with
// PreserveAspectCrop its sourceSize also scales small pictures up.
class WallpaperProvider : public QQuickImageProvider
{
public:
    static constexpr QLatin1StringView id{"wallpaper"};

    WallpaperProvider()
        : QQuickImageProvider(Image, ForceAsynchronousImageLoading)
    {
    }

    static QUrl url(const QString &path)
    {
        return QUrl(QLatin1StringView("image://") + id + QLatin1Char('/') + QString::fromLatin1(QUrl::toPercentEncoding(path)));
    }

    QImage requestImage(const QString &path, QSize *size, const QSize & /*requestedSize*/) override
    {
        QImageReader reader(QUrl::fromPercentEncoding(path.toUtf8()));
        const QSizeF full = reader.size();
        const qreal scale = std::sqrt(kMaxWallpaperPixels / (full.width() * full.height()));
        // The nominal size of a vector picture says nothing about its detail.
        if (!full.isEmpty() && (scale < 1 || reader.format().startsWith("svg"))) {
            reader.setScaledSize((full * scale).toSize());
        }
        const QImage image = reader.read();
        if (image.isNull()) {
            qCWarning(lcSettingsWindow) << "Failed to load the wallpaper" << reader.fileName() << reader.errorString();
        }
        *size = image.size();
        return image;
    }
};

// Picks the image of a wallpaper package (contents/images[_dark]/WxH.ext)
// closest to the screen: the smallest image covering it, else the largest.
QString packageImage(const QDir &package, const QSize &target, bool dark)
{
    static const QRegularExpression sizeName(QStringLiteral(R"(^(\d+)x(\d+)$)"));
    QStringList subdirs;
    if (dark) {
        subdirs.append(QStringLiteral("contents/images_dark"));
    }
    subdirs.append(QStringLiteral("contents/images"));

    for (const QString &subdir : std::as_const(subdirs)) {
        const QFileInfoList files = QDir(package.filePath(subdir)).entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        if (files.isEmpty()) {
            continue;
        }
        QString covering;
        qint64 coveringArea = 0;
        QString largest;
        qint64 largestArea = -1;
        for (const QFileInfo &file : files) {
            const auto match = sizeName.match(file.completeBaseName());
            if (!match.hasMatch()) {
                continue;
            }
            const int width = match.captured(1).toInt();
            const int height = match.captured(2).toInt();
            const qint64 area = qint64(width) * height;
            if (width >= target.width() && height >= target.height() && (covering.isEmpty() || area < coveringArea)) {
                covering = file.absoluteFilePath();
                coveringArea = area;
            }
            if (area > largestArea) {
                largest = file.absoluteFilePath();
                largestArea = area;
            }
        }
        if (!covering.isEmpty()) {
            return covering;
        }
        if (!largest.isEmpty()) {
            return largest;
        }
        return files.first().absoluteFilePath();
    }
    return {};
}

// Local image file for an org.kde.image "Image" entry: a file path or URL,
// or a wallpaper package directory.
QString resolveWallpaperImage(const QString &entry, const QSize &target, bool dark)
{
    const QString path = entry.startsWith(QLatin1String("file:")) ? QUrl(entry).toLocalFile() : entry;
    const QFileInfo info(path);
    if (info.isFile()) {
        return info.absoluteFilePath();
    }
    if (info.isDir()) {
        return packageImage(QDir(info.absoluteFilePath()), target, dark);
    }
    return {};
}

// "Image" entry of the desktop containment shown on Plasma's first screen
// (lastScreen=0), else of any desktop containment. Plasma's default
// wallpaper when the desktop uses the image plugin without an explicit one.
QString plasmaWallpaperEntry()
{
    const KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"), KConfig::NoGlobals);
    config->reparseConfiguration();
    const KConfigGroup containments = config->group(QStringLiteral("Containments"));

    static const QStringList desktopPlugins{
        QStringLiteral("org.kde.desktopcontainment"),
        QStringLiteral("org.kde.desktop"),
        QStringLiteral("org.kde.plasma.folder"),
    };

    QString anyImage;
    bool usesImagePlugin = false;
    const QStringList ids = containments.groupList();
    for (const QString &id : ids) {
        const KConfigGroup containment = containments.group(id);
        if (!desktopPlugins.contains(containment.readEntry("plugin", QString()))) {
            continue;
        }
        if (containment.readEntry("wallpaperplugin", QStringLiteral("org.kde.image")) != QLatin1String("org.kde.image")) {
            continue;
        }
        usesImagePlugin = true;
        const QString image = containment.group(QStringLiteral("Wallpaper"))
                                  .group(QStringLiteral("org.kde.image"))
                                  .group(QStringLiteral("General"))
                                  .readEntry("Image", QString());
        if (image.isEmpty()) {
            continue;
        }
        if (containment.readEntry("lastScreen", -1) == 0) {
            return image;
        }
        if (anyImage.isEmpty()) {
            anyImage = image;
        }
    }
    if (anyImage.isEmpty() && (usesImagePlugin || ids.isEmpty())) {
        return QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers/Next"), QStandardPaths::LocateDirectory);
    }
    return anyImage;
}

constexpr qsizetype kMinPreviewApps = 5;
constexpr qsizetype kMaxPreviewApps = 6;
// Apps of dockApps that are not pinned.
constexpr int kRunningDockApps = 2;

// Apps that fill up the previews when few are pinned. The icon name is also
// (part of) the app's desktop entry name.
struct CommonApp {
    QLatin1StringView icon;
    QLatin1StringView fallback;
    KLazyLocalizedString name;
};

constexpr std::array<CommonApp, 10> kCommonApps{{
    {QLatin1StringView("org.kde.dolphin"), QLatin1StringView("system-file-manager"), kli18nc("@label application name", "Dolphin")},
    {QLatin1StringView("org.kde.konsole"), QLatin1StringView("utilities-terminal"), kli18nc("@label application name", "Konsole")},
    {QLatin1StringView("org.kde.kate"), QLatin1StringView("accessories-text-editor"), kli18nc("@label application name", "Kate")},
    {QLatin1StringView("firefox"), QLatin1StringView("org.kde.falkon"), kli18nc("@label application name", "Firefox")},
    {QLatin1StringView("systemsettings"), QLatin1StringView("preferences-system"), kli18nc("@label application name", "System Settings")},
    {QLatin1StringView("org.kde.discover"), QLatin1StringView("system-software-install"), kli18nc("@label application name", "Discover")},
    {QLatin1StringView("okular"), QLatin1StringView("x-office-document"), kli18nc("@label application name", "Okular")},
    {QLatin1StringView("gwenview"), QLatin1StringView("image-x-generic"), kli18nc("@label application name", "Gwenview")},
    // No real apps: never pinned, so that dockApps always has running ones.
    {QLatin1StringView("applications-multimedia"), QLatin1StringView("applications-other"), kli18nc("@label application name", "Media Player")},
    {QLatin1StringView("applications-graphics"), QLatin1StringView("applications-other"), kli18nc("@label application name", "Image Editor")},
}};

// The user's default app for one of the task manager's preferred:// launchers.
KService::Ptr preferredService(const QString &role)
{
    if (role == QLatin1String("browser")) {
        return KApplicationTrader::preferredService(QStringLiteral("x-scheme-handler/http"));
    }
    if (role == QLatin1String("mailer")) {
        return KApplicationTrader::preferredService(QStringLiteral("x-scheme-handler/mailto"));
    }
    if (role == QLatin1String("filemanager")) {
        return KApplicationTrader::preferredService(QStringLiteral("inode/directory"));
    }
    if (role == QLatin1String("terminal")) {
        const KConfigGroup general = KSharedConfig::openConfig()->group(QStringLiteral("General"));
        return KService::serviceByStorageId(general.readEntry("TerminalService", QStringLiteral("org.kde.konsole.desktop")));
    }
    return {};
}

// App behind a pinned launcher entry: an applications:, preferred:// or
// desktop file URL. Null if the app is not installed.
KService::Ptr serviceForLauncher(const QString &launcher)
{
    // Launchers limited to some activities are stored as "[ids]\nurl".
    const QUrl url(launcher.sliced(launcher.lastIndexOf(QLatin1Char('\n')) + 1));
    KService::Ptr service;
    if (url.scheme() == QLatin1String("preferred")) {
        service = preferredService(url.host());
    } else if (url.scheme() == QLatin1String("applications")) {
        service = KService::serviceByStorageId(url.path());
    } else if (url.isLocalFile()) {
        service = KService::serviceByStorageId(url.toLocalFile());
    }
    return service && service->isValid() ? service : KService::Ptr();
}

// Its position decides the entry's window state and number of windows, so
// previews show all of them.
void appendPreviewApp(QVariantList &apps, const QString &icon, const QString &fallback, const QString &name, int launcher)
{
    QString state;
    qreal padding = 1.0;
    int windows = 1;
    switch (apps.size()) {
    case 0:
        state = QStringLiteral("inactive");
        windows = 3;
        break;
    case 3:
        state = QStringLiteral("inactive");
        windows = 2;
        break;
    case 1:
        state = QStringLiteral("active");
        break;
    case 2:
        state = QStringLiteral("minimized");
        padding = 0.82;
        break;
    default:
        state = QStringLiteral("launcher");
        padding = apps.size() == 4 ? 0.88 : 1.0;
        break;
    }
    apps.append(QVariantMap{
        {QStringLiteral("icon"), icon},
        {QStringLiteral("fallback"), fallback},
        {QStringLiteral("name"), name},
        {QStringLiteral("state"), state},
        {QStringLiteral("windows"), windows},
        {QStringLiteral("badge"), 0},
        {QStringLiteral("padding"), padding},
        {QStringLiteral("launcher"), launcher},
    });
}

void setLast(QVariantList &apps, const QString &key, const QVariant &value)
{
    QVariantMap last = apps.constLast().toMap();
    last.insert(key, value);
    apps.last() = last;
}

} // namespace

namespace krema
{

SettingsWindow::SettingsWindow(KremaSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_history(new SettingsHistory(settings, this))
{
    connect(m_history, &SettingsHistory::undoKeysChanged, this, &SettingsWindow::undoKeysChanged);
    connect(m_history, &SettingsHistory::undoKeysChanged, this, &SettingsWindow::canUndoChanged);
    connect(m_history, &SettingsHistory::redoKeysChanged, this, &SettingsWindow::redoKeysChanged);
    connect(m_history, &SettingsHistory::redoKeysChanged, this, &SettingsWindow::canRedoChanged);
    connect(m_history, &SettingsHistory::revisionChanged, this, &SettingsWindow::revisionChanged);
    // While closed, the next open() picks the change up.
    connect(m_settings, &KremaSettings::PinnedLaunchersChanged, this, [this] {
        if (m_configWindow) {
            updatePreviewApps();
        }
    });

    auto *outputOrder = OutputOrderMonitor::instance();
    connect(outputOrder, &OutputOrderMonitor::primaryOutputChanged, this, &SettingsWindow::updateAvailableScreens);
    connect(m_settings, &KremaSettings::SelectedOutputsChanged, this, &SettingsWindow::updateAvailableScreens);
    connect(m_settings, &KremaSettings::MonitorModeChanged, this, &SettingsWindow::updateAvailableScreens);

    connect(SystemColors::instance(), &SystemColors::changed, this, &SettingsWindow::updatePanelColors);
    connect(m_settings, &KremaSettings::BorderColorChanged, this, &SettingsWindow::panelColorsChanged);
    connect(MaterialManager::instance(), &MaterialManager::drawerChanged, this, &SettingsWindow::materialDrawnChanged);
    connect(KWinVersion::instance(), &KWinVersion::answered, this, &SettingsWindow::kwinVersionChanged);
    connect(KWinVersion::instance(), &KWinVersion::answered, this, &SettingsWindow::updateBlur);

    if (qGuiApp) {
        connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
            watchScreen(screen);
            updateAvailableScreens();
        });
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, &SettingsWindow::updateAvailableScreens);
        connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, &SettingsWindow::updateAvailableScreens);
    }
    for (auto *screen : QGuiApplication::screens()) {
        watchScreen(screen);
    }
    updateAvailableScreens();
}

SettingsWindow::~SettingsWindow()
{
    // Destroy the open window and any closed window still awaiting deferred
    // deletion (#27) here, while the engine and the "SettingsWindow" context
    // property are intact. Disconnect first so no close handling runs from
    // here.
    auto windows = std::exchange(m_closedWindows, {});
    windows.append(m_configWindow);
    m_configWindow = nullptr;
    for (const auto &win : std::as_const(windows)) {
        if (win) {
            disconnect(win, nullptr, this, nullptr);
            delete win.data();
        }
    }

    // Delete the engine while the "SettingsWindow" context property still
    // resolves to this object. m_engine is only a QObject child, so a default
    // destructor would destroy it after this object's QML bindings are gone
    // and teardown would log TypeError (e.g. "isStyleAvailable of null").
    delete m_component;
    m_component = nullptr;
    delete m_engine;
    m_engine = nullptr;
}

bool SettingsWindow::isVisible() const
{
    return m_visible;
}

QVariantList SettingsWindow::availableScreens() const
{
    return m_availableScreens;
}

QVariantList SettingsWindow::zoomOverrides() const
{
    return m_zoomOverrides;
}

qreal SettingsWindow::highestZoomFactor() const
{
    return m_settings->findItem(QStringLiteral("MaxZoomFactor"))->maxValue().toReal();
}

bool SettingsWindow::hasSelectedMonitorFallback() const
{
    return m_hasSelectedMonitorFallback;
}

QUrl SettingsWindow::wallpaperUrl() const
{
    return m_wallpaperUrl;
}

qreal SettingsWindow::screenAspect() const
{
    const QSizeF size = screenSize();
    return size.width() / size.height();
}

// Qt Quick soon drops decoded images that no Image refers to. An Image that
// is never shown holds the wallpaper across page changes. Its fill mode is
// part of the cache key and must match the one in DesktopStage.qml.
std::unique_ptr<QObject> SettingsWindow::loadWallpaper()
{
    constexpr int preserveAspectCrop = 2; // Image.PreserveAspectCrop
    QQmlComponent component(m_engine);
    component.loadFromModule("QtQuick", "Image");
    std::unique_ptr<QObject> image(component.createWithInitialProperties({
        {QStringLiteral("asynchronous"), true},
        {QStringLiteral("fillMode"), preserveAspectCrop},
        {QStringLiteral("source"), m_wallpaperUrl},
    }));
    if (!image) {
        qCWarning(lcSettingsWindow) << "Failed to preload the wallpaper:" << component.errorString();
        return image;
    }
    connect(this, &SettingsWindow::wallpaperUrlChanged, image.get(), [this, image = image.get()] {
        image->setProperty("source", m_wallpaperUrl);
    });
    return image;
}

QSizeF SettingsWindow::screenSize() const
{
    return m_screenSize.isEmpty() ? kFallbackScreenSize : m_screenSize;
}

void SettingsWindow::updateScreenGeometry()
{
    // May be null on headless sessions; the fallbacks of screenSize() apply.
    const QScreen *screen = OutputOrderMonitor::instance()->primaryScreen();
    const QSizeF size = screen ? QSizeF(screen->geometry().size()) : QSizeF();
    const QSize pixels = (size * (screen ? screen->devicePixelRatio() : 1.0)).toSize();
    const bool pixelsChanged = pixels != m_screenPixels;
    m_screenPixels = pixels;
    if (size != m_screenSize) {
        m_screenSize = size;
        Q_EMIT screenGeometryChanged();
    }
    // The best image of a wallpaper package depends on the screen size.
    if (pixelsChanged && m_configWindow) {
        updateWallpaper();
    }
}

void SettingsWindow::updateWallpaper()
{
    const QSize target = m_screenPixels.isEmpty() ? kFallbackScreenSize.toSize() : m_screenPixels;
    const bool dark = qGuiApp && qGuiApp->palette().color(QPalette::Window).lightnessF() < 0.5;
    const QString image = resolveWallpaperImage(plasmaWallpaperEntry(), target, dark);
    const QUrl url = image.isEmpty() ? QUrl() : WallpaperProvider::url(image);
    if (url != m_wallpaperUrl) {
        m_wallpaperUrl = url;
        Q_EMIT wallpaperUrlChanged();
    }
}

QVariantList SettingsWindow::previewApps() const
{
    return m_previewApps;
}

QVariantList SettingsWindow::dockApps() const
{
    return m_dockApps;
}

bool SettingsWindow::trashAvailable() const
{
    return TrashManager::isAvailable();
}

void SettingsWindow::updatePreviewApps()
{
    std::array<bool, kCommonApps.size()> present{};

    const QStringList launchers = m_settings->pinnedLaunchers();
    QVariantList apps;
    apps.reserve(kMaxPreviewApps);
    QVariantList dock;
    dock.reserve(launchers.size() + kRunningDockApps);
    for (int i = 0; i < launchers.size(); ++i) {
        const KService::Ptr service = serviceForLauncher(launchers.at(i));
        if (!service) {
            // The dock keeps the place of an app that is not installed.
            const QString name = QUrl(launchers.at(i)).fileName();
            appendPreviewApp(dock, QStringLiteral("unknown"), QStringLiteral("application-x-executable"), name, i);
            continue;
        }
        QString fallback = QStringLiteral("application-x-executable");
        const auto match = std::ranges::find_if(kCommonApps, [entryName = service->desktopEntryName()](const CommonApp &app) {
            return entryName.contains(app.icon, Qt::CaseInsensitive);
        });
        if (match != kCommonApps.end()) {
            present[match - kCommonApps.begin()] = true;
            fallback = match->fallback;
        }
        appendPreviewApp(dock, service->icon(), fallback, service->name(), i);
        if (apps.size() < kMaxPreviewApps) {
            appendPreviewApp(apps, service->icon(), fallback, service->name(), i);
        }
    }
    for (std::size_t i = 0; i < kCommonApps.size() && apps.size() < kMinPreviewApps; ++i) {
        if (!present[i]) {
            const CommonApp &app = kCommonApps[i];
            appendPreviewApp(apps, app.icon, app.fallback, app.name.toString(), -1);
        }
    }
    setLast(apps, QStringLiteral("badge"), 3);

    int running = 0;
    for (std::size_t i = 0; i < kCommonApps.size() && running < kRunningDockApps; ++i) {
        if (!present[i]) {
            const CommonApp &app = kCommonApps[i];
            appendPreviewApp(dock, app.icon, app.fallback, app.name.toString(), -1);
            if (dock.constLast().toMap().value(QStringLiteral("state")) == QLatin1String("launcher")) {
                setLast(dock, QStringLiteral("state"), QStringLiteral("inactive"));
            }
            ++running;
        }
    }
    setLast(dock, QStringLiteral("badge"), 3);

    if (apps != m_previewApps || dock != m_dockApps) {
        m_previewApps = std::move(apps);
        m_dockApps = std::move(dock);
        Q_EMIT previewAppsChanged();
    }
}

bool SettingsWindow::glassLight() const
{
    return m_glassLight;
}

qreal SettingsWindow::blurRadius() const
{
    return m_blur.radius;
}

qreal SettingsWindow::blurSaturation() const
{
    return m_blur.saturation;
}

void SettingsWindow::updateBlur()
{
    KWinBlur blur;
    if (KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind)) {
        blur = KWinBlur::read(KConfig(QStringLiteral("kwinrc")), KWinVersion::instance()->version());
    }
    if (blur != m_blur) {
        m_blur = blur;
        Q_EMIT blurChanged();
    }
}

bool SettingsWindow::materialDrawn() const
{
    const auto drawer = MaterialManager::instance()->drawer();
    return drawer == MaterialManager::Drawer::KWin || drawer == MaterialManager::Drawer::Krema;
}

QString SettingsWindow::kwinVersion() const
{
    return KWinVersion::instance()->version().toString();
}

QColor SettingsWindow::systemPanelColor() const
{
    return m_systemPanelColor;
}

QColor SettingsWindow::acrylicPanelColor() const
{
    return m_acrylicPanelColor;
}

QColor SettingsWindow::accentPanelColor() const
{
    return m_accentPanelColor;
}

qreal SettingsWindow::acrylicColorRatio() const
{
    return krema::acrylicColorRatio(false);
}

void SettingsWindow::updatePanelColors()
{
    const QColor system = computeBackgroundColor(BackgroundStyleType::PanelInherit, QString(), 1.0, false);
    const QColor acrylic = computeBackgroundColor(BackgroundStyleType::Acrylic, QString(), 1.0, false);
    const QColor accent = computeBackgroundColor(BackgroundStyleType::PanelInherit, QString(), 1.0, true);
    const bool light = SystemColors::isLight();
    if (system != m_systemPanelColor || acrylic != m_acrylicPanelColor || accent != m_accentPanelColor || light != m_glassLight) {
        m_glassLight = light;
        m_systemPanelColor = system;
        m_acrylicPanelColor = acrylic;
        m_accentPanelColor = accent;
        Q_EMIT panelColorsChanged();
    }
}

bool SettingsWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::ApplicationPaletteChange && watched == qGuiApp) {
        updatePanelColors();
    }
    return QObject::eventFilter(watched, event);
}

QStringList SettingsWindow::recentColors() const
{
    return m_recentColors;
}

void SettingsWindow::rememberColor(const QString &color)
{
    constexpr qsizetype maximumCount = 6;
    m_recentColors.removeAll(color);
    m_recentColors.prepend(color);
    if (m_recentColors.size() > maximumCount) {
        m_recentColors.resize(maximumCount);
    }
    Q_EMIT recentColorsChanged();
}

bool SettingsWindow::canUndo() const
{
    return !m_history->undoKeys().isEmpty();
}

bool SettingsWindow::canRedo() const
{
    return !m_history->redoKeys().isEmpty();
}

QStringList SettingsWindow::undoKeys() const
{
    return m_history->undoKeys();
}

QStringList SettingsWindow::redoKeys() const
{
    return m_history->redoKeys();
}

int SettingsWindow::revision() const
{
    return m_history->revision();
}

QVariantList SettingsWindow::installedApps() const
{
    auto services = KApplicationTrader::query([](const KService::Ptr &service) {
        return !service->noDisplay() && !service->menuId().isEmpty();
    });
    std::ranges::sort(services, [](const KService::Ptr &a, const KService::Ptr &b) {
        return a->name().localeAwareCompare(b->name()) < 0;
    });
    QVariantList apps;
    apps.reserve(services.size());
    for (const KService::Ptr &service : std::as_const(services)) {
        apps.append(installedApp(QStringLiteral("applications:") + service->menuId()));
    }
    return apps;
}

QVariantMap SettingsWindow::installedApp(const QString &launcher) const
{
    const KService::Ptr service = serviceForLauncher(launcher);
    return {
        {QStringLiteral("launcher"), launcher},
        {QStringLiteral("name"), service ? service->name() : QUrl(launcher).path()},
        {QStringLiteral("icon"), service ? service->icon() : QStringLiteral("application-x-executable")},
    };
}

QStringList SettingsWindow::resolvedLaunchers(const QStringList &launchers) const
{
    QStringList resolved;
    resolved.reserve(launchers.size());
    for (const QString &launcher : launchers) {
        const KService::Ptr service = serviceForLauncher(launcher);
        resolved.append(service && !service->menuId().isEmpty() ? QStringLiteral("applications:") + service->menuId()
                                                                : launcher.sliced(launcher.lastIndexOf(QLatin1Char('\n')) + 1));
    }
    return resolved;
}

void SettingsWindow::pickForDock(bool folder)
{
    auto *dialog = new QFileDialog(nullptr,
                                   folder ? i18nc("@title:window", "Add a Folder to the Dock") : i18nc("@title:window", "Add a File to the Dock"),
                                   QDir::homePath());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(folder ? QFileDialog::Directory : QFileDialog::ExistingFile);
    dialog->setOption(QFileDialog::ShowDirsOnly, folder);
    dialog->setSupportedSchemes({QStringLiteral("file")});
    dialog->setWindowModality(Qt::WindowModal);
    dialog->winId();
    dialog->windowHandle()->setTransientParent(m_configWindow);
    connect(dialog, &QFileDialog::urlSelected, this, [this, folder](const QUrl &url) {
        Q_EMIT pickedForDock(url, folder);
    });
    dialog->open();
}

void SettingsWindow::adoptFromDock(const QString &key, const QVariant &value)
{
    m_history->adopt(key, value);
}

void SettingsWindow::undo()
{
    m_history->undo();
}

void SettingsWindow::redo()
{
    m_history->redo();
}

void SettingsWindow::restoreDefaults(const QStringList &keys)
{
    m_history->restoreDefaults(keys);
}

bool SettingsWindow::isDefault(const QStringList &keys) const
{
    return m_history->isDefault(keys);
}

void SettingsWindow::watchScreen(QScreen *screen)
{
    connect(screen, &QScreen::geometryChanged, this, &SettingsWindow::updateAvailableScreens);
}

void SettingsWindow::updateAvailableScreens()
{
    const auto screens = QGuiApplication::screens();
    const auto selectedOutputs = m_settings->selectedOutputs();
    const auto *primary = OutputOrderMonitor::instance()->primaryScreen();
    QVariantList rows;
    rows.reserve(screens.size() + selectedOutputs.size());
    QStringList outputNames;
    outputNames.reserve(screens.size() + selectedOutputs.size());
    bool hasLiveSelection = false;
    for (auto *screen : screens) {
        const QString name = screen->name();
        const bool available = !screen->geometry().isEmpty();
        rows.append(QVariantMap{
            {QStringLiteral("name"), name},
            {QStringLiteral("label"), name},
            {QStringLiteral("available"), available},
            {QStringLiteral("primary"), screen == primary},
        });
        outputNames.append(name);
        hasLiveSelection |= available && selectedOutputs.contains(name);
    }
    for (const auto &name : selectedOutputs) {
        if (outputNames.contains(name)) {
            continue;
        }
        rows.append(QVariantMap{
            {QStringLiteral("name"), name},
            {QStringLiteral("label"), name},
            {QStringLiteral("available"), false},
            {QStringLiteral("primary"), false},
        });
        outputNames.append(name);
    }

    const bool fallback = m_settings->monitorMode() == MultiDockManager::SelectedScreens && !hasLiveSelection;
    const bool rowsChanged = rows != m_availableScreens;
    const bool fallbackChanged = fallback != m_hasSelectedMonitorFallback;
    m_availableScreens = std::move(rows);
    m_hasSelectedMonitorFallback = fallback;
    if (rowsChanged) {
        Q_EMIT availableScreensChanged();
    }
    if (fallbackChanged) {
        Q_EMIT hasSelectedMonitorFallbackChanged();
    }
    updateZoomOverrides();
    updateScreenGeometry();
}

QColor SettingsWindow::customBorderColor() const
{
    return computeBorderColor(BorderColorSource::Custom, m_settings->borderColor());
}

void SettingsWindow::updateZoomOverrides()
{
    const int mode = m_settings->monitorMode();
    const bool primaryOnly = mode == MultiDockManager::PrimaryOnly || m_hasSelectedMonitorFallback;
    const auto selectedOutputs = m_settings->selectedOutputs();
    const auto *primary = OutputOrderMonitor::instance()->primaryScreen();
    const auto config = KSharedConfig::openConfig(QStringLiteral("kremarc"));
    QVariantList overrides;
    const auto screens = QGuiApplication::screens();
    for (const auto *screen : screens) {
        const QString name = screen->name();
        const bool hasDock = primaryOnly ? screen == primary : mode != MultiDockManager::SelectedScreens || selectedOutputs.contains(name);
        if (hasDock && config->group(QStringLiteral("Screen-%1").arg(name)).hasKey(QStringLiteral("MaxZoomFactor"))) {
            overrides.append(QVariantMap{
                {QStringLiteral("name"), name},
                {QStringLiteral("factor"), ScreenSettings(name, m_settings).maxZoomFactor()},
            });
        }
    }
    if (m_zoomOverrides != overrides) {
        m_zoomOverrides = std::move(overrides);
        Q_EMIT zoomOverridesChanged();
    }
}

QVariantList SettingsWindow::languages() const
{
    QVariantList languages;
    for (const AppLanguage::Translation &translation : AppLanguage::available()) {
        languages.append(QVariantMap{
            {QStringLiteral("code"), translation.code},
            {QStringLiteral("name"), translation.name},
            {QStringLiteral("level"), translation.level},
        });
    }
    return languages;
}

QString SettingsWindow::chosenLanguage() const
{
    return AppLanguage::chosen();
}

QString SettingsWindow::currentLanguage() const
{
    return AppLanguage::current();
}

void SettingsWindow::restartKrema(const QString &page)
{
    Restart::request(page);
}

bool SettingsWindow::isStyleAvailable(int styleType) const
{
    return krema::isStyleAvailable(static_cast<BackgroundStyleType>(styleType));
}

QString SettingsWindow::unmetKWin(const QString &minimum) const
{
    const QVersionNumber current = KWinVersion::instance()->version();
    if (current.isNull() || current >= QVersionNumber::fromString(minimum)) {
        return {};
    }
    return i18n("Needs KWin %1 or newer. This is KWin %2.", minimum, current.toString());
}

QVariantMap SettingsWindow::zoomLayout(int count,
                                       qreal restStart,
                                       qreal iconSize,
                                       qreal spacing,
                                       int boundary,
                                       qreal boundaryGap,
                                       qreal restBackgroundStart,
                                       qreal restBackgroundEnd,
                                       qreal maxZoomFactor,
                                       int style,
                                       qreal spread,
                                       int shape,
                                       const QList<int> &points,
                                       bool active,
                                       qreal cursor,
                                       qreal minEdge,
                                       qreal maxEdge,
                                       int endBoundary,
                                       qreal endGap) const
{
    return zoomLayoutVariant(count,
                             restStart,
                             iconSize,
                             spacing,
                             boundary,
                             boundaryGap,
                             restBackgroundStart,
                             restBackgroundEnd,
                             maxZoomFactor,
                             style,
                             spread,
                             shape,
                             points,
                             active,
                             cursor,
                             minEdge,
                             maxEdge,
                             endBoundary,
                             endGap);
}

void SettingsWindow::endStep()
{
    m_history->endStep();
}

qreal SettingsWindow::zoomCurveHeight(qreal distance, int shape, const QList<int> &points) const
{
    return zoomCurveFor(shape, points).height(distance);
}

QList<qreal> SettingsWindow::zoomCurveHeights(qreal end, int steps, int shape, const QList<int> &points) const
{
    const ZoomCurve &curve = zoomCurveFor(shape, points);
    QList<qreal> heights;
    heights.reserve(steps + 1);
    for (int i = 0; i <= steps; ++i) {
        heights.append(curve.height(end * i / steps));
    }
    return heights;
}

qreal SettingsWindow::zoomCurveDistance(qreal height, int shape, const QList<int> &points) const
{
    return zoomCurveFor(shape, points).distanceAt(height);
}

namespace
{

/// SettingsWindow::zoomCurveReach() of one curve.
class CurveReach
{
public:
    CurveReach(const ZoomCurve &curve, qreal iconSize, qreal spacing, qreal maxZoomFactor, int style, qreal spread)
        : m_curve(curve)
        , m_width(curve.widthFor(spread, iconSize, spacing))
        , m_push(style == static_cast<int>(ZoomStyle::InPlace) ? 0.0 : (maxZoomFactor - 1.0) * iconSize / (iconSize + spacing) * curve.sideArea())
    {
    }

    [[nodiscard]] qreal at(qreal distance) const
    {
        return m_width * (distance + m_push * m_curve.areaShare(distance));
    }

private:
    const ZoomCurve &m_curve;
    qreal m_width;
    qreal m_push;
};

} // namespace

qreal SettingsWindow::zoomCurveReach(qreal distance,
                                     qreal iconSize,
                                     qreal spacing,
                                     qreal maxZoomFactor,
                                     int style,
                                     qreal spread,
                                     int shape,
                                     const QList<int> &points) const
{
    return CurveReach(zoomCurveFor(shape, points), iconSize, spacing, maxZoomFactor, style, spread).at(distance);
}

qreal SettingsWindow::zoomCurveDepth(qreal reach,
                                     qreal iconSize,
                                     qreal spacing,
                                     qreal maxZoomFactor,
                                     int style,
                                     qreal spread,
                                     int shape,
                                     const QList<int> &points) const
{
    const CurveReach curve(zoomCurveFor(shape, points), iconSize, spacing, maxZoomFactor, style, spread);
    qreal low = 0.0;
    qreal high = 8.0;
    for (int i = 0; i < 24; ++i) {
        const qreal middle = (low + high) / 2.0;
        (curve.at(middle) < reach ? low : high) = middle;
    }
    return low;
}

QList<QPointF> SettingsWindow::zoomCurveSide(qreal end,
                                             int steps,
                                             qreal iconSize,
                                             qreal spacing,
                                             qreal maxZoomFactor,
                                             int style,
                                             qreal spread,
                                             int shape,
                                             const QList<int> &points) const
{
    const ZoomCurve &curve = zoomCurveFor(shape, points);
    const CurveReach reach(curve, iconSize, spacing, maxZoomFactor, style, spread);
    QList<QPointF> side;
    side.reserve(steps + 1);
    for (int i = 0; i <= steps; ++i) {
        const qreal distance = end * i / steps;
        side.append(QPointF(reach.at(distance), curve.height(distance)));
    }
    return side;
}

QList<int> SettingsWindow::fittedZoomPoints(int shape, qreal iconSize, qreal spacing) const
{
    return zoomCurvePercent(zoomCurveFor(shape, {}).fittedPoints(iconSize, spacing));
}

void SettingsWindow::show()
{
    open(QString());
}

void SettingsWindow::show(const QString &defaultModule)
{
    open(defaultModule);
}

void SettingsWindow::open(const QString &defaultModule)
{
    updateZoomOverrides();
    if (m_configWindow) {
        // Already open: switch to the requested page and raise it.
        if (!defaultModule.isEmpty()) {
            QMetaObject::invokeMethod(m_configWindow, "openModule", Q_ARG(QVariant, defaultModule));
        }
    } else {
        // Pick up wallpaper changes made since the last open.
        updateWallpaper();
        updateBlur();
        updatePreviewApps();
        updatePanelColors();
        m_configWindow = createWindow(defaultModule);
        if (!m_configWindow) {
            return;
        }
        qGuiApp->installEventFilter(this);
        m_history->start();
    }

    m_configWindow->show();
    m_configWindow->raise();
    m_configWindow->requestActivate();

    // Emit open exactly once per open/close cycle to avoid double-counting
    // that breaks the dodge interacting refcount.
    if (!m_visible) {
        m_visible = true;
        Q_EMIT visibleChanged(true);
    }
}

QQuickWindow *SettingsWindow::createWindow(const QString &defaultModule)
{
    if (!m_engine) {
        const WholeGc wholeGc;
        m_engine = new QQmlEngine(this);
        m_engine->addImageProvider(WallpaperProvider::id, new WallpaperProvider);
        KLocalization::setupLocalizedContext(m_engine);

        // Expose this object so settings QML can call
        // SettingsWindow.isStyleAvailable() without process-global singleton
        // registration or a per-dock object.
        m_engine->rootContext()->setContextProperty(QStringLiteral("SettingsWindow"), this);

        PointerGlide::registerType();
        IconShadowLayer::registerTypes();
    }

    // Another thread decodes it while this one creates the window, so that it is
    // usually there for the first frame.
    std::unique_ptr<QObject> wallpaper = loadWallpaper();

    if (!m_component) {
        m_component = new QQmlComponent(m_engine, QUrl(QStringLiteral("qrc:/qml/SettingsDialog.qml")), QQmlComponent::PreferSynchronous, m_engine);
    }

    if (!m_component->isReady()) {
        qCWarning(lcSettingsWindow) << "Failed to load SettingsDialog.qml:" << m_component->errorString();
        return nullptr;
    }

    AppLanguage::applyToKirigami();
    QObject *object = m_component->createWithInitialProperties({{QStringLiteral("defaultModule"), defaultModule}});
    if (!object) {
        qCWarning(lcSettingsWindow) << "Failed to create SettingsDialog.qml:" << m_component->errorString();
        return nullptr;
    }
    auto *win = qobject_cast<QQuickWindow *>(object);
    if (!win) {
        qCWarning(lcSettingsWindow) << "Root object of SettingsDialog.qml is not a QQuickWindow";
        delete object;
        return nullptr;
    }

    // This object owns the window: it is destroyed on close and at teardown,
    // never by the QML garbage collector.
    QQmlEngine::setObjectOwnership(win, QQmlEngine::CppOwnership);
    win->setIcon(QGuiApplication::windowIcon());
    if (wallpaper) {
        wallpaper.release()->setParent(win);
    }

    // The blur is set in System Settings, which had the focus then.
    connect(win, &QWindow::activeChanged, this, [this, win] {
        if (win->isActive()) {
            updateBlur();
        }
    });
    connect(win, &QWindow::visibleChanged, this, [this, win](bool visible) {
        // Only forward close events — open is emitted by open().
        if (!visible) {
            onWindowHidden(win);
        }
    });

    qCDebug(lcSettingsWindow) << "Created settings window:" << win;
    return win;
}

void SettingsWindow::onWindowHidden(QQuickWindow *win)
{
    if (win != m_configWindow) {
        return;
    }

    // A closed window is destroyed rather than kept hidden; the next open
    // creates a fresh one.
    disconnect(win, nullptr, this, nullptr);
    m_configWindow = nullptr;
    m_closedWindows.removeIf([](const QPointer<QQuickWindow> &closed) {
        return closed.isNull();
    });
    m_closedWindows.append(win);
    // Queued: destroyed() fires before the window's QML children are gone.
    connect(win, &QObject::destroyed, this, &SettingsWindow::releaseEngine, Qt::QueuedConnection);
    win->deleteLater();
    qGuiApp->removeEventFilter(this);
    m_history->stop();

    if (m_visible) {
        m_visible = false;
        Q_EMIT visibleChanged(false);
    }
}

void SettingsWindow::releaseEngine()
{
    const bool closing = std::ranges::any_of(m_closedWindows, [](const QPointer<QQuickWindow> &win) {
        return !win.isNull();
    });
    if (m_configWindow || closing) {
        return; // reopened meanwhile, or another window still uses the engine
    }
    delete m_component;
    m_component = nullptr;
    delete m_engine;
    m_engine = nullptr;
#ifdef __GLIBC__
    // The window leaves its freed memory scattered over the arenas of several
    // threads. glibc keeps those pages, and the dock may run for weeks.
    malloc_trim(0);
#endif
}

} // namespace krema
