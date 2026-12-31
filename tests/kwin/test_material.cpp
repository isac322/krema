// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Liquid Glass and Acrylic as KWin's effect draws them, read back from KWin's own
// screenshots, and what the dock does when the effect comes and goes.
//
// Must run under run-with-kwin.sh with KREMA_TEST_KWIN_PLUGINS pointing at the
// plugin directory of the build. Skipped when the effect was not built or KWin
// does not render with OpenGL.

#include "../isolatedsession.h"
#include "../waitlimit.h"
#include "kwineffects.h"

#include "config/decorations.h"
#include "krema.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "platform/dockplatform.h"
#include "platform/kwinversion.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/materialbackdrop.h"
#include "shell/multidockmanager.h"
#include "style/backgroundstyle.h"
#include "style/systemcolors.h"
#include "wayland-krema-material-v1-client-protocol.h"

#include <KAboutData>
#include <KConfigGroup>
#include <KSharedConfig>
#include <LayerShellQt/Window>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRasterWindow>
#include <QScopeGuard>
#include <QScreen>
#include <QStandardPaths>
#include <QTest>
#include <QtQml>

#include <qpa/qplatformnativeinterface.h>

#include <wayland-client.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fcntl.h>
#include <memory>
#include <unistd.h>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

using namespace Qt::StringLiterals;
using krema::test::blurRequests;

namespace
{

using krema::test::kTimeoutMs;

const QVersionNumber &kwinVersion()
{
    static const QVersionNumber version = [] {
        const auto call = QDBusMessage::createMethodCall(u"org.kde.KWin"_s, u"/KWin"_s, u"org.kde.KWin"_s, u"supportInformation"_s);
        return krema::KWinVersion::parse(QDBusReply<QString>(QDBusConnection::sessionBus().call(call)).value());
    }();
    return version;
}

bool materialEffect(const QString &method)
{
    return krema::test::kwinEffect(method, krema::MaterialManager::effectName(kwinVersion()));
}

void requireMaterialEffect()
{
    if (materialEffect(u"isEffectSupported"_s)) {
        return;
    }
    // Blur needs OpenGL too: with it, KWin has no reason to refuse the plugin.
    const QString plugin =
        qEnvironmentVariable("KREMA_TEST_KWIN_PLUGINS") + u"/kwin/effects/plugins/"_s + krema::MaterialManager::effectName(kwinVersion()) + u".so"_s;
    if (QFileInfo::exists(plugin) && krema::test::kwinEffect(u"isEffectSupported"_s, u"blur"_s)) {
        FAIL("KWin refuses the effect that was built");
    }
    SKIP("The effect was not built, or KWin does not render with OpenGL");
}

void loadMaterialEffect()
{
    requireMaterialEffect();
    if (!materialEffect(u"isEffectLoaded"_s)) {
        REQUIRE(materialEffect(u"loadEffect"_s));
    }
}

/// The screen as KWin composites it.
QImage capture(const QRect &area)
{
    int ends[2];
    REQUIRE(pipe2(ends, O_CLOEXEC) == 0);
    QVariantMap result;
    {
        auto message = QDBusMessage::createMethodCall(u"org.kde.KWin"_s, u"/org/kde/KWin/ScreenShot2"_s, u"org.kde.KWin.ScreenShot2"_s, u"CaptureArea"_s);
        // KWin leaves the windows of the caller out unless told otherwise.
        const QVariantMap options{{u"hide-caller-windows"_s, false}};
        message << area.x() << area.y() << uint(area.width()) << uint(area.height()) << options << QVariant::fromValue(QDBusUnixFileDescriptor(ends[1]));
        const QDBusReply<QVariantMap> reply = QDBusConnection::sessionBus().call(message);
        close(ends[1]);
        if (!reply.isValid()) {
            close(ends[0]);
            FAIL(reply.error().message().toStdString());
        }
        result = reply.value();
    }
    // The message is gone, so KWin has the only writing end.
    QByteArray pixels;
    char buffer[16384];
    for (ssize_t count = 0; (count = read(ends[0], buffer, sizeof buffer)) != 0;) {
        if (count > 0) {
            pixels.append(buffer, count);
        } else if (errno != EINTR) {
            break;
        }
    }
    close(ends[0]);

    const int height = result.value(u"height"_s).toInt();
    const int stride = result.value(u"stride"_s).toInt();
    REQUIRE(height > 0);
    REQUIRE(pixels.size() == qsizetype(height) * stride);
    return QImage(reinterpret_cast<const uchar *>(pixels.constData()),
                  result.value(u"width"_s).toInt(),
                  height,
                  stride,
                  static_cast<QImage::Format>(result.value(u"format"_s).toUInt()))
        .copy();
}

/// For Acrylic, whose grain adds up to 1 % in both directions.
constexpr int kGrain = 4;

bool isColor(const QColor &color, const QColor &expected, int tolerance = 2)
{
    return std::max({std::abs(color.red() - expected.red()), std::abs(color.green() - expected.green()), std::abs(color.blue() - expected.blue())})
        <= tolerance;
}

bool isGrey(const QColor &color, int grey, int tolerance = 2)
{
    return isColor(color, QColor(grey, grey, grey), tolerance);
}

/// Waits until KWin shows @p color at @p point of @p area; returns that picture,
/// or the last one.
QImage waitForColor(const QRect &area, const QPoint &point, const QColor &color, int tolerance = 2)
{
    QImage image;
    const bool shown = QTest::qWaitFor(
        [&] {
            image = capture(area);
            return isColor(image.pixelColor(point), color, tolerance);
        },
        kTimeoutMs);
    INFO("expected " << color.name().toStdString() << ", got " << image.pixelColor(point).name().toStdString());
    CHECK(shown);
    return image;
}

QImage waitForGrey(const QRect &area, const QPoint &point, int grey, int tolerance = 2)
{
    return waitForColor(area, point, QColor(grey, grey, grey), tolerance);
}

class SolidWindow : public QRasterWindow
{
public:
    explicit SolidWindow(const QColor &color)
        : m_color(color)
    {
        QSurfaceFormat format;
        format.setAlphaBufferSize(8);
        setFormat(format);
        setScreen(QGuiApplication::primaryScreen());
    }

    void showLayer(LayerShellQt::Window::Layer layer, LayerShellQt::Window::Anchors anchors, const QMargins &margins = {})
    {
        auto *shell = LayerShellQt::Window::get(this);
        REQUIRE(shell);
        shell->setLayer(layer);
        shell->setAnchors(anchors);
        shell->setMargins(margins);
        shell->setExclusiveZone(-1);
        shell->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        show();
        REQUIRE(QTest::qWaitForWindowExposed(this, kTimeoutMs));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(QRect(QPoint(), size()), m_color);
    }

private:
    QColor m_color;
};

/// Covers the primary screen, under everything else.
class Backdrop : public SolidWindow
{
public:
    explicit Backdrop(int grey)
        : SolidWindow(QColor(grey, grey, grey))
    {
        // Windows that fade in would pass through the expected greys.
        krema::test::kwinEffect(u"unloadEffect"_s, u"fade"_s);
        krema::test::kwinEffect(u"unloadEffect"_s, u"scale"_s);
        resize(screen()->size());
        showLayer(LayerShellQt::Window::LayerBackground,
                  LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) | LayerShellQt::Window::AnchorBottom | LayerShellQt::Window::AnchorLeft
                      | LayerShellQt::Window::AnchorRight);
        // Exposed only means that KWin accepts a first frame.
        waitForGrey(QRect(screen()->geometry().topLeft(), QSize(8, 8)), QPoint(), grey);
    }
};

/// Black and white stripes, each two pixels wide.
class StripedBackdrop : public Backdrop
{
public:
    StripedBackdrop()
        : Backdrop(255)
    {
        m_striped = true;
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Backdrop::paintEvent(event);
        QPainter painter(this);
        for (int x = 0; m_striped && x < width(); x += 4) {
            painter.fillRect(x, 0, 2, height(), Qt::black);
        }
    }

private:
    bool m_striped = false;
};

/// The globals of one connection, which may be Qt's.
class Globals
{
public:
    explicit Globals(wl_display *display)
        : m_display(display)
    {
        REQUIRE(m_display);
        wl_registry *registry = wl_display_get_registry(m_display);
        static const wl_registry_listener listener{&Globals::add, &Globals::remove};
        wl_registry_add_listener(registry, &listener, this);
        REQUIRE(wl_display_roundtrip(m_display) >= 0);
        wl_registry_destroy(registry);
        REQUIRE(compositor);
        REQUIRE(manager);
    }
    ~Globals()
    {
        wl_compositor_destroy(compositor);
        krema_material_manager_v1_destroy(manager);
    }
    Globals(const Globals &) = delete;
    Globals &operator=(const Globals &) = delete;

    /// Whether KWin took every request so far.
    [[nodiscard]] bool isHealthy() const
    {
        return wl_display_roundtrip(m_display) >= 0 && wl_display_get_error(m_display) == 0;
    }

    wl_compositor *compositor = nullptr;
    krema_material_manager_v1 *manager = nullptr;

private:
    static void add(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t)
    {
        auto *self = static_cast<Globals *>(data);
        if (qstrcmp(interface, wl_compositor_interface.name) == 0) {
            self->compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, 1));
        } else if (qstrcmp(interface, krema_material_manager_v1_interface.name) == 0) {
            self->manager = static_cast<krema_material_manager_v1 *>(
                wl_registry_bind(registry, name, &krema_material_manager_v1_interface, krema_material_manager_v1_interface.version));
        }
    }
    static void remove(void *, wl_registry *, uint32_t)
    {
    }

    wl_display *m_display;
};

wl_display *qtDisplay()
{
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    REQUIRE(wayland);
    return wayland->display();
}

using Connection = std::unique_ptr<wl_display, decltype(&wl_display_disconnect)>;

Connection connectToKWin()
{
    return {wl_display_connect(nullptr), &wl_display_disconnect};
}

/// A transparent window with a panel of Liquid Glass in its middle.
class MaterialWindow : public SolidWindow
{
public:
    // The size and corners of a Dock, away from the edges of the surface.
    static constexpr QRect kPanel{20, 20, 300, 80};
    static constexpr double kRadius = 22;

    MaterialWindow(const Globals &globals, krema_material_v1_appearance appearance)
        : SolidWindow(Qt::transparent)
    {
        resize(kPanel.width() + 40, kPanel.height() + 40);
        showLayer(LayerShellQt::Window::LayerTop,
                  LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) | LayerShellQt::Window::AnchorLeft,
                  QMargins(100, 100, 0, 0));
        auto *surface = static_cast<wl_surface *>(QGuiApplication::platformNativeInterface()->nativeResourceForWindow(QByteArrayLiteral("surface"), this));
        REQUIRE(surface);
        material = krema_material_manager_v1_get_material(globals.manager, surface);
        krema_material_v1_set_liquid_glass(material, appearance, wl_fixed_from_double(0.5), wl_fixed_from_double(1));
        setPanel(material);
        update();
    }

    static void setPanel(krema_material_v1 *material)
    {
        krema_material_v1_set_panel(material,
                                    wl_fixed_from_int(kPanel.x()),
                                    wl_fixed_from_int(kPanel.y()),
                                    wl_fixed_from_int(kPanel.width()),
                                    wl_fixed_from_int(kPanel.height()),
                                    wl_fixed_from_double(kRadius));
    }

    [[nodiscard]] QRect onScreen() const
    {
        return {screen()->geometry().topLeft() + QPoint(100, 100), size()};
    }

    krema_material_v1 *material = nullptr; // destroyed by the test
};

struct App {
    std::unique_ptr<KremaSettings> settings;
    std::unique_ptr<krema::DockModel> model;
    std::unique_ptr<krema::NotificationTracker> tracker;
    std::unique_ptr<krema::LauncherEntryTracker> launcherEntries;
};

// Mirrors the QML singletons Application::run() registers.
App &app()
{
    static App *instance = [] {
        auto *a = new App;
        a->settings = std::make_unique<KremaSettings>();
        a->settings->load();
        a->settings->setMonitorMode(krema::MultiDockManager::PrimaryOnly);
        a->model = std::make_unique<krema::DockModel>();
        a->tracker = std::make_unique<krema::NotificationTracker>();
        a->launcherEntries = std::make_unique<krema::LauncherEntryTracker>();
        auto *model = a->model.get();
        qmlRegisterSingletonType<krema::DockModel>("com.bhyoo.krema", 1, 0, "DockModel", [model](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(model, QQmlEngine::CppOwnership);
            return model;
        });
        auto *settings = a->settings.get();
        qmlRegisterSingletonType<KremaSettings>("com.bhyoo.krema", 1, 0, "DockSettings", [settings](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(settings, QQmlEngine::CppOwnership);
            return settings;
        });
        krema::registerDecorations(settings);
        auto *tracker = a->tracker.get();
        qmlRegisterSingletonType<krema::NotificationTracker>("com.bhyoo.krema", 1, 0, "NotificationTracker", [tracker](QQmlEngine *, QJSEngine *) -> QObject * {
            QQmlEngine::setObjectOwnership(tracker, QQmlEngine::CppOwnership);
            return tracker;
        });
        auto *launcherEntries = a->launcherEntries.get();
        qmlRegisterSingletonType<krema::LauncherEntryTracker>("com.bhyoo.krema",
                                                              1,
                                                              0,
                                                              "LauncherEntryTracker",
                                                              [launcherEntries](QQmlEngine *, QJSEngine *) -> QObject * {
                                                                  QQmlEngine::setObjectOwnership(launcherEntries, QQmlEngine::CppOwnership);
                                                                  return launcherEntries;
                                                              });
        return a;
    }();
    return *instance;
}

// One launcher (no window), so that the dock has a panel.
void pinLauncher()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/applications"_s;
    REQUIRE(QDir().mkpath(dir));
    QFile desktop(dir + u"/krema-material.desktop"_s);
    REQUIRE(desktop.open(QIODevice::WriteOnly));
    desktop.write("[Desktop Entry]\nType=Application\nName=Krema Material\nExec=true\nIcon=application-x-executable\n");
    desktop.close();
    QProcess::execute(u"kbuildsycoca6"_s, {});
    app().model->setPinnedLaunchers({QUrl::fromLocalFile(desktop.fileName()).toString()});
}

} // namespace

TEST_CASE("Liquid Glass has the greys of the macOS Dock", "[kwin][material]")
{
    loadMaterialEffect();
    struct Sample {
        krema_material_v1_appearance appearance;
        int backdrop;
        int glass;
    };
    // Read from a Mac over solid backdrops, not computed from the shader.
    const auto sample = GENERATE(Sample{KREMA_MATERIAL_V1_APPEARANCE_DARK, 0, 13},
                                 Sample{KREMA_MATERIAL_V1_APPEARANCE_DARK, 127, 107},
                                 Sample{KREMA_MATERIAL_V1_APPEARANCE_DARK, 255, 176},
                                 Sample{KREMA_MATERIAL_V1_APPEARANCE_LIGHT, 0, 38},
                                 Sample{KREMA_MATERIAL_V1_APPEARANCE_LIGHT, 255, 229});
    INFO((sample.appearance == KREMA_MATERIAL_V1_APPEARANCE_LIGHT ? "light" : "dark") << " glass over " << sample.backdrop);

    const Backdrop backdrop(sample.backdrop);
    const Globals globals(qtDisplay());
    MaterialWindow window(globals, sample.appearance);
    const QRect panel = MaterialWindow::kPanel;
    const QImage image = waitForGrey(window.onScreen(), panel.center(), sample.glass);

    // Nothing beside the panel, and nothing where its corners are cut: the arc
    // passes 6.7 px from the corner on both axes.
    for (const QPoint &point : {QPoint(panel.left() - 10, panel.center().y()), panel.topLeft() + QPoint(4, 4), panel.bottomRight() - QPoint(4, 4)}) {
        INFO("at " << point.x() << "," << point.y() << ": " << image.pixelColor(point).name().toStdString());
        CHECK(isGrey(image.pixelColor(point), sample.backdrop));
    }

    // Another style: the panel goes with the next frame.
    krema_material_v1_destroy(window.material);
    window.update();
    waitForGrey(window.onScreen(), panel.center(), sample.backdrop);
}

TEST_CASE("Acrylic covers a grey as much as the opacity of its tint says", "[kwin][material]")
{
    loadMaterialEffect();
    struct Sample {
        uint32_t tint;
        double tintOpacity;
        int backdrop;
        int acrylic;
    };
    const auto sample =
        GENERATE(Sample{0xfcfcfc, 0.85, 0, 214}, Sample{0xfcfcfc, 0.85, 255, 252}, Sample{0x2c2c2c, 0.96, 0, 42}, Sample{0x2c2c2c, 0.96, 255, 52});
    INFO("tint " << sample.tint << " over " << sample.backdrop);

    const Backdrop backdrop(sample.backdrop);
    const Globals globals(qtDisplay());
    MaterialWindow window(globals, KREMA_MATERIAL_V1_APPEARANCE_LIGHT);
    krema_material_v1_set_acrylic(window.material, sample.tint, wl_fixed_from_double(sample.tintOpacity), wl_fixed_from_int(30), wl_fixed_from_double(1));
    window.update();
    const QRect panel = MaterialWindow::kPanel;
    const QImage image = waitForGrey(window.onScreen(), panel.center(), sample.acrylic, kGrain);
    // Outside the corner, whose edge passes 6.4 px from it on both axes.
    CHECK(isGrey(image.pixelColor(panel.topLeft() + QPoint(4, 4)), sample.backdrop));

    // Liquid Glass again, on the same object.
    krema_material_v1_set_liquid_glass(window.material, KREMA_MATERIAL_V1_APPEARANCE_LIGHT, wl_fixed_from_double(0.5), wl_fixed_from_double(1));
    window.update();
    waitForGrey(window.onScreen(), panel.center(), sample.backdrop ? 229 : 38);
    krema_material_v1_destroy(window.material);
    window.update();
}

TEST_CASE("Corners are smooth or parts of a circle", "[kwin][material]")
{
    loadMaterialEffect();
    const Backdrop backdrop(0);
    const Globals globals(qtDisplay());
    MaterialWindow window(globals, KREMA_MATERIAL_V1_APPEARANCE_LIGHT);
    krema_material_v1_set_acrylic(window.material, 0xffffff, wl_fixed_from_int(1), 0, wl_fixed_from_int(1));
    // White on black shows how much of a pixel the panel covers. Here at its top
    // edge, 19 px from the corner, a circle has all but left the pixel.
    const QPoint edge = MaterialWindow::kPanel.topLeft() + QPoint(19, 0);
    const int smooth = 122;
    const int round = 218;
    window.update();
    waitForGrey(window.onScreen(), edge, smooth, 6);
    krema_material_v1_set_corners(window.material, KREMA_MATERIAL_V1_CORNERS_ROUND);
    window.update();
    waitForGrey(window.onScreen(), edge, round, 6);
    krema_material_v1_set_corners(window.material, KREMA_MATERIAL_V1_CORNERS_SMOOTH);
    window.update();
    waitForGrey(window.onScreen(), edge, smooth, 6);
    krema_material_v1_destroy(window.material);
    window.update();
}

TEST_CASE("Acrylic blurs as far as it is asked to", "[kwin][material]")
{
    loadMaterialEffect();
    struct Sample {
        int blur;
        int grey; // 10.5 px inside the white half: 255 times the normal distribution
        int tolerance;
    };
    const auto sample = GENERATE(Sample{0, 255, kGrain}, Sample{4, 254, 8}, Sample{10, 218, 12}, Sample{30, 162, 12});
    INFO("blur " << sample.blur);

    const Backdrop backdrop(0);
    const Globals globals(qtDisplay());
    MaterialWindow window(globals, KREMA_MATERIAL_V1_APPEARANCE_LIGHT);
    krema_material_v1_set_acrylic(window.material, 0xfcfcfc, 0, wl_fixed_from_int(sample.blur), wl_fixed_from_int(1));
    window.update();

    const QRect panel = MaterialWindow::kPanel;
    const int edge = panel.x() + panel.width() / 2;
    SolidWindow white(Qt::white);
    white.resize(panel.width(), window.height());
    white.showLayer(LayerShellQt::Window::LayerBottom,
                    LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) | LayerShellQt::Window::AnchorLeft,
                    QMargins(100 + edge, 100, 0, 0));
    const int y = panel.center().y();
    const QImage image = waitForGrey(window.onScreen(), QPoint(edge + 10, y), sample.grey, sample.tolerance);
    CHECK(isGrey(image.pixelColor(edge - 11, y), 255 - sample.grey, sample.tolerance));
    if (sample.blur == 0) {
        CHECK(isGrey(image.pixelColor(edge, y), 255, kGrain));
        CHECK(isGrey(image.pixelColor(edge - 1, y), 0, kGrain));
    }
    krema_material_v1_destroy(window.material);
    window.update();
}

TEST_CASE("Acrylic shows nothing of what is beside it", "[kwin][material]")
{
    loadMaterialEffect();
    const Backdrop backdrop(0);
    const Globals globals(qtDisplay());
    MaterialWindow window(globals, KREMA_MATERIAL_V1_APPEARANCE_LIGHT);
    krema_material_v1_set_acrylic(window.material, 0xfcfcfc, wl_fixed_from_double(0.6), wl_fixed_from_int(30), wl_fixed_from_int(1));
    window.update();
    const QRect panel = MaterialWindow::kPanel;

    // A white window that ends where the panel begins.
    SolidWindow white(Qt::white);
    white.resize(window.width(), 60);
    white.showLayer(LayerShellQt::Window::LayerBottom,
                    LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop) | LayerShellQt::Window::AnchorLeft,
                    QMargins(100, 100 + panel.top() - white.height(), 0, 0));
    const QPoint above(panel.center().x(), panel.top() - 2);
    waitForGrey(window.onScreen(), above, 255);

    const QImage image = waitForGrey(window.onScreen(), panel.center(), 151, kGrain);
    for (const int depth : {1, 4, 12}) {
        const QPoint point(panel.center().x(), panel.top() + depth);
        INFO(depth << " px below the edge: " << image.pixelColor(point).name().toStdString());
        CHECK(isGrey(image.pixelColor(point), 151, kGrain));
    }
    krema_material_v1_destroy(window.material);
    window.update();
}

// A Mac blurs in device pixels, so its glass is twice as sharp on a Retina
// display. Krema has that sharpness on every display.
TEST_CASE("Clear Liquid Glass at scale 1 is as sharp as on a Retina display", "[kwin][material]")
{
    loadMaterialEffect();
    const StripedBackdrop backdrop;
    const Globals globals(qtDisplay());
    MaterialWindow window(globals, KREMA_MATERIAL_V1_APPEARANCE_LIGHT);
    krema_material_v1_set_liquid_glass(window.material, KREMA_MATERIAL_V1_APPEARANCE_LIGHT, wl_fixed_from_double(0), wl_fixed_from_double(1));
    window.update();

    // A Retina capture of the Dock over the same stripes, scaled down. The
    // window is at 100, so a white stripe begins at this point.
    const QPoint white = MaterialWindow::kPanel.center() + QPoint(1, 0);
    REQUIRE((white.x() + 100) % 4 == 2);
    const QImage image = waitForGrey(window.onScreen(), white, 205);
    CHECK(isGrey(image.pixelColor(white + QPoint(1, 0)), 205));
    CHECK(isGrey(image.pixelColor(white + QPoint(2, 0)), 62));
    CHECK(isGrey(image.pixelColor(white + QPoint(3, 0)), 62));
}

TEST_CASE("A second panel on one surface ends only the client that asks for it", "[kwin][material]")
{
    loadMaterialEffect();
    const Connection offending = connectToKWin();
    const Connection bystanding = connectToKWin();
    const Globals offender(offending.get());
    const Globals bystander(bystanding.get());

    wl_surface *surface = wl_compositor_create_surface(offender.compositor);
    krema_material_v1_destroy(krema_material_manager_v1_get_material(offender.manager, surface));
    // The first is gone, so this one is allowed.
    krema_material_v1 *material = krema_material_manager_v1_get_material(offender.manager, surface);
    REQUIRE(offender.isHealthy());

    krema_material_v1 *second = krema_material_manager_v1_get_material(offender.manager, surface);
    CHECK(wl_display_roundtrip(offending.get()) == -1);
    REQUIRE(wl_display_get_error(offending.get()) == EPROTO);
    const wl_interface *interface = nullptr;
    uint32_t id = 0;
    CHECK(wl_display_get_protocol_error(offending.get(), &interface, &id) == KREMA_MATERIAL_MANAGER_V1_ERROR_MATERIAL_EXISTS);
    REQUIRE(interface);
    CHECK(QByteArrayView(interface->name) == krema_material_manager_v1_interface.name);
    krema_material_v1_destroy(second);
    krema_material_v1_destroy(material);
    wl_surface_destroy(surface);

    wl_surface *other = wl_compositor_create_surface(bystander.compositor);
    krema_material_v1 *otherMaterial = krema_material_manager_v1_get_material(bystander.manager, other);
    CHECK(bystander.isHealthy());
    krema_material_v1_destroy(otherMaterial);
    wl_surface_destroy(other);
}

TEST_CASE("A panel may outlive its surface", "[kwin][material]")
{
    loadMaterialEffect();
    const Backdrop backdrop(255);
    const Globals globals(qtDisplay());
    const QPoint center = MaterialWindow::kPanel.center();

    // On screen, so that the effect holds textures for it.
    auto window = std::make_unique<MaterialWindow>(globals, KREMA_MATERIAL_V1_APPEARANCE_DARK);
    const QRect area = window->onScreen();
    waitForGrey(area, center, 176);
    krema_material_v1 *material = window->material;
    window.reset();
    MaterialWindow::setPanel(material);
    CHECK(globals.isHealthy());
    waitForGrey(area, center, 255);
    krema_material_v1_destroy(material);
    CHECK(globals.isHealthy());

    // The next surface, as after hiding and showing the dock.
    MaterialWindow next(globals, KREMA_MATERIAL_V1_APPEARANCE_LIGHT);
    waitForGrey(area, center, 229);
    krema_material_v1_destroy(next.material);
}

TEST_CASE("A panel may outlive the effect", "[kwin][material]")
{
    loadMaterialEffect();
    const Backdrop backdrop(255);
    const Globals globals(qtDisplay());
    const QPoint center = MaterialWindow::kPanel.center();
    MaterialWindow window(globals, KREMA_MATERIAL_V1_APPEARANCE_DARK);
    waitForGrey(window.onScreen(), center, 176);

    materialEffect(u"unloadEffect"_s);
    MaterialWindow::setPanel(window.material);
    window.update();
    CHECK(globals.isHealthy());
    waitForGrey(window.onScreen(), center, 255);
    krema_material_v1_destroy(window.material);
    window.update();
    CHECK(globals.isHealthy());
}

/// A dock with the style, whose effect KWin has loaded.
class MaterialDock
{
public:
    explicit MaterialDock(krema::BackgroundStyleType style = krema::BackgroundStyleType::LiquidGlass)
        : m_style(style)
        , m_manager(app().settings.get(), app().model.get(), app().tracker.get())
    {
        pinLauncher();
        app().settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AlwaysVisible));
        app().settings->setBackgroundStyle(static_cast<int>(style));
        m_manager.initialize();

        // Krema loads the effect by itself.
        REQUIRE(QTest::qWaitFor(
            [this] {
                return krema::MaterialManager::instance()->isEffectActive() && hasMaterial();
            },
            kTimeoutMs));
    }

    [[nodiscard]] bool hasMaterial() const
    {
        const QQuickItem *item = panel();
        return item && item->width() > 0 && view()->materialBelow();
    }

    /// Waits for the grey that the style has over the grey @p backdrop, 0 or 255, in
    /// the padding left of the first icon, where the rim has no light.
    void waitForMaterialOver(int backdrop) const
    {
        const bool light = krema::SystemColors::isLight();
        const bool acrylic = m_style == krema::BackgroundStyleType::Acrylic;
        const double opacity = app().settings->backgroundOpacity();
        int grey = backdrop ? (light ? 229 : 176) : (light ? 38 : 13);
        if (acrylic) {
            grey = qRound(opacity * krema::SystemColors::acrylic().red() + (1 - opacity) * backdrop);
        }
        REQUIRE(QTest::qWaitFor(
            [this] {
                return hasMaterial();
            },
            kTimeoutMs));
        const QRectF rect = onScreen();
        const QPoint padding = QPointF(rect.left() + 4, rect.center().y()).toPoint();
        waitForGrey(QRect(padding - QPoint(2, 2), QSize(5, 5)), QPoint(2, 2), grey, acrylic ? kGrain : 2);
    }

    /// Until the screen shows the dock without the panel that it draws itself while
    /// it has no material below: that one has the same greys.
    void waitForOwnPanelToGo() const
    {
        std::atomic_int frames = 0;
        QPointer<krema::DockView> window;
        QMetaObject::Connection connection;
        const auto disconnect = qScopeGuard([&connection] {
            QObject::disconnect(connection);
        });
        REQUIRE(QTest::qWaitFor(
            [&] {
                if (!hasMaterial()) {
                    return false;
                }
                if (window != view()) {
                    QObject::disconnect(connection);
                    window = view();
                    frames = 0;
                    connection = QObject::connect(
                        window,
                        &QQuickWindow::frameSwapped,
                        window,
                        [&frames] {
                            ++frames;
                        },
                        Qt::DirectConnection);
                }
                window->update();
                // KWin lets the third one begin only after it has shown the first.
                return frames >= 3;
            },
            kTimeoutMs));
    }

    /// Strongest pixel that the dock itself draws in the top left corner of the panel.
    [[nodiscard]] int drawnInCorner(int size) const
    {
        const QPoint corner = panel()->mapToScene(QPointF()).toPoint();
        const QImage image = view()->grabWindow().convertToFormat(QImage::Format_ARGB32);
        int strongest = 0;
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                strongest = std::max(strongest, qAlpha(image.pixel(corner + QPoint(x, y))));
            }
        }
        return strongest;
    }

    /// The panel, its border included.
    [[nodiscard]] QRectF onScreen() const
    {
        const QRect screen = QGuiApplication::primaryScreen()->geometry();
        const QPoint surface(screen.left(), screen.bottom() + 1 - view()->height());
        return panel()->mapRectToScene(QRectF(QPointF(), panel()->size())).translated(surface);
    }

private:
    // Not kept: the manager replaces the dock when it adopts the output order.
    [[nodiscard]] krema::DockView *view() const
    {
        auto *shell = m_manager.primaryShell();
        return shell ? shell->view() : nullptr;
    }
    [[nodiscard]] QQuickItem *panel() const
    {
        const auto *dock = view();
        QQuickItem *root = dock && dock->isExposed() ? dock->rootObject() : nullptr;
        return root ? root->findChild<QQuickItem *>(u"dockBackground"_s) : nullptr;
    }

    krema::BackgroundStyleType m_style;
    krema::MultiDockManager m_manager;
};

void startWithoutEffect()
{
    requireMaterialEffect();
    // An earlier dock of this process that is gone does not count as a new wish.
    krema::MaterialManager::instance()->setWanted(nullptr, false);
    materialEffect(u"unloadEffect"_s);
    REQUIRE_FALSE(materialEffect(u"isEffectLoaded"_s));
    REQUIRE(QTest::qWaitFor(
        [] {
            return !krema::MaterialManager::instance()->isEffectActive();
        },
        kTimeoutMs));
}

/// What the state file says about an effect that KWin has just loaded.
QString trial(const QString &krema = QCoreApplication::applicationVersion())
{
    return krema + u' ' + kwinVersion().toString();
}

KConfigGroup trialState()
{
    return KSharedConfig::openStateConfig()->group(u"Material"_s);
}

void setTrial(const QString &versions)
{
    auto state = trialState();
    state.writeEntry("EffectOnTrial", versions);
    REQUIRE(state.sync());
}

TEST_CASE("An effect that KWin did not survive is not loaded again", "[kwin][material]")
{
    startWithoutEffect();
    setTrial(trial());

    auto *manager = krema::MaterialManager::instance();
    manager->setWanted(nullptr, true);
    REQUIRE(QTest::qWaitFor(
        [manager] {
            return manager->drawer() != krema::MaterialManager::Drawer::Undecided;
        },
        kTimeoutMs));
    CHECK_FALSE(manager->isEffectActive());
    CHECK_FALSE(materialEffect(u"isEffectLoaded"_s));
    CHECK(trialState().readEntry("EffectOnTrial") == trial());
}

TEST_CASE("Another version of Krema tries the effect again", "[kwin][material]")
{
    startWithoutEffect();
    setTrial(trial(u"0.1"_s));

    auto *manager = krema::MaterialManager::instance();
    manager->setWanted(nullptr, true);
    REQUIRE(QTest::qWaitFor(
        [manager] {
            return manager->isEffectActive();
        },
        kTimeoutMs));
    CHECK(trialState().readEntry("EffectOnTrial") == trial());
    // KWin still runs after a while.
    CHECK(QTest::qWaitFor(
        [] {
            return trialState().readEntry("EffectOnTrial").isEmpty();
        },
        kTimeoutMs));
}

TEST_CASE("One screen with the style is enough for the effect", "[kwin][material]")
{
    startWithoutEffect();
    auto *manager = krema::MaterialManager::instance();
    const auto isActive = [manager] {
        return manager->isEffectActive();
    };
    // As Krema starts: the style of all screens first, then what each dock has.
    QQuickWindow first;
    QQuickWindow second;
    krema::MaterialBackdrop backdrop(&first);
    krema::MaterialBackdrop other(&second);
    manager->setWanted(nullptr, GENERATE(true, false));
    backdrop.setEnabled(true);
    other.setEnabled(false);
    REQUIRE(QTest::qWaitFor(isActive, kTimeoutMs));

    // Nobody wants it any more: an effect that goes stays away.
    backdrop.setEnabled(false);
    materialEffect(u"unloadEffect"_s);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !isActive();
        },
        kTimeoutMs));
    other.setEnabled(true);
    CHECK(QTest::qWaitFor(isActive, kTimeoutMs));
    other.setEnabled(false);
    materialEffect(u"unloadEffect"_s);
}

TEST_CASE("The dock does without an effect that was loaded before it", "[kwin][material]")
{
    requireMaterialEffect();
    materialEffect(u"loadEffect"_s);
    REQUIRE(QTest::qWaitFor(
        [] {
            return krema::MaterialManager::instance()->isEffectActive();
        },
        kTimeoutMs));
    const Backdrop backdrop(255);
    const MaterialDock dock;

    materialEffect(u"unloadEffect"_s);
    CHECK(QTest::qWaitFor(
        [] {
            const auto drawer = krema::MaterialManager::instance()->drawer();
            return drawer == krema::MaterialManager::Drawer::Krema || drawer == krema::MaterialManager::Drawer::Nobody;
        },
        kTimeoutMs));
}

TEST_CASE("The dock blurs what is behind it down to opacity 0", "[kwin][blur]")
{
    if (!krema::test::kwinEffect(u"isEffectSupported"_s, u"blur"_s)) {
        SKIP("KWin cannot blur with this renderer");
    }
    auto *settings = app().settings.get();
    settings->setVisibilityMode(static_cast<int>(krema::DockPlatform::VisibilityMode::AlwaysVisible));
    settings->setBackgroundStyle(static_cast<int>(krema::BackgroundStyleType::PanelInherit));
    settings->setBackgroundOpacity(0.01);
    const auto restore = qScopeGuard([settings] {
        settings->setBackgroundOpacity(settings->defaultBackgroundOpacityValue());
    });
    pinLauncher();
    qsizetype before = blurRequests();
    krema::MultiDockManager manager(settings, app().model.get(), app().tracker.get());
    manager.initialize();
    const auto blursAgain = [&before] {
        return blurRequests() > before;
    };
    REQUIRE(QTest::qWaitFor(blursAgain, kTimeoutMs));
    // The panel's place has settled: only the opacity asks for the blur now.
    QTest::qWait(500);
    before = blurRequests();
    settings->setBackgroundOpacity(0);
    CHECK(QTest::qWaitFor(blursAgain, kTimeoutMs));
}

TEST_CASE("The dock has its material while KWin has the effect and blur when nobody can draw it", "[kwin][material]")
{
    startWithoutEffect();
    const Backdrop backdrop(255);
    const MaterialDock dock(GENERATE(krema::BackgroundStyleType::LiquidGlass, krema::BackgroundStyleType::Acrylic));
    dock.waitForMaterialOver(255);

    // The session has no PipeWire, so Krema cannot see what is behind the dock.
    const qsizetype before = blurRequests();
    materialEffect(u"unloadEffect"_s);
    CHECK(QTest::qWaitFor(
        [&] {
            return krema::MaterialManager::instance()->drawer() == krema::MaterialManager::Drawer::Nobody && !dock.hasMaterial();
        },
        kTimeoutMs));
    CHECK(QTest::qWaitFor(
        [before] {
            return blurRequests() > before;
        },
        kTimeoutMs));
}

/// A program that ends with the test.
class Program : public QProcess
{
public:
    explicit Program(const QString &program, const QStringList &arguments = {})
    {
        setProcessChannelMode(QProcess::ForwardedChannels);
        start(program, arguments);
        REQUIRE(waitForStarted(kTimeoutMs));
    }
    ~Program() override
    {
        kill();
        waitForFinished();
    }
};

/// KWin streams nothing of the process that asks, so this backdrop is in another.
class ForeignBackdrop : public Program
{
public:
    explicit ForeignBackdrop(int grey)
        : ForeignBackdrop(QColor(grey, grey, grey))
    {
    }

    explicit ForeignBackdrop(const QColor &color)
        : Program(QCoreApplication::applicationFilePath(), {u"--backdrop"_s, color.name()})
    {
        waitForColor(QRect(QGuiApplication::primaryScreen()->geometry().topLeft(), QSize(8, 8)), QPoint(), color);
    }

    static int run(int argc, char *argv[], const QColor &color)
    {
        QGuiApplication application(argc, argv);
        SolidWindow window(color);
        window.resize(window.screen()->size());
        auto *shell = LayerShellQt::Window::get(&window);
        shell->setLayer(LayerShellQt::Window::LayerBackground);
        shell->setAnchors(
            {LayerShellQt::Window::AnchorTop, LayerShellQt::Window::AnchorBottom, LayerShellQt::Window::AnchorLeft, LayerShellQt::Window::AnchorRight});
        shell->setExclusiveZone(-1);
        window.show();
        return QGuiApplication::exec();
    }
};

/// What KWin needs to stream the screen to Krema.
class ScreenStreaming
{
public:
    ScreenStreaming()
    {
        REQUIRE(QTest::qWaitFor(
            [] {
                return QFileInfo::exists(qEnvironmentVariable("XDG_RUNTIME_DIR") + u"/pipewire-0"_s);
            },
            kTimeoutMs));
        m_wireplumber = std::make_unique<Program>(u"wireplumber"_s);
    }

    static void requireInstalled()
    {
        if (QStandardPaths::findExecutable(u"pipewire"_s).isEmpty() || QStandardPaths::findExecutable(u"wireplumber"_s).isEmpty()) {
            SKIP("PipeWire and WirePlumber are not installed");
        }
    }

private:
    Program m_pipewire{u"pipewire"_s};
    std::unique_ptr<Program> m_wireplumber;
};

/// Takes the effect away and waits until Krema draws the material of @p dock.
void letKremaDraw(const MaterialDock &dock)
{
    const auto *manager = krema::MaterialManager::instance();
    materialEffect(u"unloadEffect"_s);
    REQUIRE(QTest::qWaitFor(
        [&] {
            return !manager->isEffectActive() && (dock.hasMaterial() || manager->drawer() == krema::MaterialManager::Drawer::Nobody);
        },
        kTimeoutMs));
    if (manager->drawer() == krema::MaterialManager::Drawer::Nobody) {
        SKIP("KWin cannot stream buffers of the GPU here");
    }
}

TEST_CASE("Krema draws the same material while KWin has no effect", "[kwin][material]")
{
    ScreenStreaming::requireInstalled();
    startWithoutEffect();
    const ScreenStreaming streaming;

    const ForeignBackdrop white(255);
    const MaterialDock dock(GENERATE(krema::BackgroundStyleType::LiquidGlass, krema::BackgroundStyleType::Acrylic));
    dock.waitForMaterialOver(255);

    letKremaDraw(dock);
    dock.waitForMaterialOver(255);

    // What changes behind the dock changes in the panel.
    const ForeignBackdrop black(0);
    dock.waitForMaterialOver(0);

    materialEffect(u"loadEffect"_s);
    REQUIRE(QTest::qWaitFor(
        [] {
            return krema::MaterialManager::instance()->isEffectActive();
        },
        kTimeoutMs));
    dock.waitForMaterialOver(0);
    letKremaDraw(dock);
    dock.waitForMaterialOver(0);
}

struct OpacitySample {
    QString scheme;
    bool accent;
    QColor ground; // strong: over a grey, other ways to blend look the same
    double opacity;
};

/// Checks that Opacity is how much of an Acrylic panel is its tint, while the
/// effect draws the panel or Krema does.
void checkAcrylicOpacity(const OpacitySample &sample, bool kremaDraws)
{
    const char *const schemePath = "KDE_COLOR_SCHEME_PATH";
    const QString scheme = QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"color-schemes/%1.colors"_s.arg(sample.scheme));
    if (scheme.isEmpty()) {
        SKIP("The color schemes of Breeze are not installed");
    }
    auto *settings = app().settings.get();
    const double opacityBefore = settings->backgroundOpacity();
    const auto restore = qScopeGuard([&] {
        qApp->setProperty(schemePath, QVariant());
        settings->setBackgroundOpacity(opacityBefore);
        settings->setUseAccentColor(false);
    });
    qApp->setProperty(schemePath, scheme);
    settings->setBackgroundOpacity(sample.opacity);
    settings->setBorderEnabled(false);
    settings->setUseAccentColor(sample.accent);

    const ForeignBackdrop backdrop(sample.ground);
    const MaterialDock dock(krema::BackgroundStyleType::Acrylic);
    if (kremaDraws) {
        letKremaDraw(dock);
    }
    // That one is a plain layer of the tint in any case.
    dock.waitForOwnPanelToGo();

    const QColor tint = sample.accent ? krema::SystemColors::accent() : krema::SystemColors::acrylic();
    const auto over = [&sample](int above, int below) {
        return qRound(sample.opacity * above + (1 - sample.opacity) * below);
    };
    const QColor expected(over(tint.red(), sample.ground.red()), over(tint.green(), sample.ground.green()), over(tint.blue(), sample.ground.blue()));
    // In the padding left of the first icon.
    const QRectF panel = dock.onScreen();
    const QPoint padding = QPointF(panel.left() + 4, panel.center().y()).toPoint();
    INFO(sample.scheme.toStdString() << (sample.accent ? ", accent color" : "") << ", opacity " << sample.opacity);
    waitForColor(QRect(padding - QPoint(2, 2), QSize(5, 5)), QPoint(2, 2), expected, kGrain);
}

TEST_CASE("Opacity is how much of Acrylic is its tint", "[kwin][material]")
{
    startWithoutEffect();
    checkAcrylicOpacity(GENERATE(OpacitySample{u"BreezeDark"_s, false, QColor(0xc0, 0x20, 0x20), 0.3},
                                 OpacitySample{u"BreezeDark"_s, false, QColor(0xc0, 0x20, 0x20), 0.6},
                                 OpacitySample{u"BreezeDark"_s, false, QColor(0xc0, 0x20, 0x20), 1},
                                 OpacitySample{u"BreezeLight"_s, false, Qt::yellow, 0.6},
                                 OpacitySample{u"BreezeLight"_s, false, Qt::yellow, 1},
                                 OpacitySample{u"BreezeDark"_s, true, Qt::blue, 0.3},
                                 OpacitySample{u"BreezeLight"_s, true, Qt::blue, 0.6}),
                        false);
}

TEST_CASE("Opacity is the same on Acrylic that Krema draws", "[kwin][material]")
{
    ScreenStreaming::requireInstalled();
    startWithoutEffect();
    const ScreenStreaming streaming;
    checkAcrylicOpacity(GENERATE(OpacitySample{u"BreezeDark"_s, false, QColor(0xc0, 0x20, 0x20), 0.6},
                                 OpacitySample{u"BreezeDark"_s, false, QColor(0xc0, 0x20, 0x20), 1},
                                 OpacitySample{u"BreezeLight"_s, false, Qt::yellow, 1},
                                 OpacitySample{u"BreezeDark"_s, true, Qt::blue, 0.6}),
                        true);
}

/// Checks the border of Acrylic, while the effect draws the panel or Krema does.
void checkAcrylicBorder(bool translucent, bool kremaDraws)
{
    constexpr int radius = 16;
    constexpr int width = 3;
    // Whatever the color scheme, the panel stands out from the ground.
    const int tint = krema::SystemColors::acrylic().red();
    const int ground = tint > 127 ? 0 : 255;
    // Translucent: far from the ground, so that a gap below the line shows. Opaque:
    // the color of the ground, so that what sticks out from under the line shows.
    const int line = translucent ? 255 - ground : ground;

    auto *settings = app().settings.get();
    settings->setCornerRadius(radius);
    settings->setBorderEnabled(true);
    settings->setBorderWidth(width);
    settings->setBorderColorSource(static_cast<int>(krema::BorderColorSource::Custom));
    settings->setBorderColor(QColor(line, line, line, translucent ? 128 : 255).name(QColor::HexArgb));

    const ForeignBackdrop backdrop(ground);
    const MaterialDock dock(krema::BackgroundStyleType::Acrylic);
    dock.waitForMaterialOver(ground);
    if (kremaDraws) {
        letKremaDraw(dock);
        dock.waitForMaterialOver(ground);
    }

    dock.waitForOwnPanelToGo();
    const QRect panel = dock.onScreen().toRect();
    const QImage image = capture(panel);
    REQUIRE(image.size() == panel.size());
    if (translucent) {
        const double opacity = settings->backgroundOpacity();
        const double fill = opacity * tint + (1 - opacity) * ground;
        const int expected = qRound((128 * line + 127 * fill) / 255);
        // Every pixel from the edge to the fill, on all four sides.
        for (int depth = 0; depth < width; ++depth) {
            for (const QPoint &point : {QPoint(image.width() / 2, depth),
                                        QPoint(image.width() / 2, image.height() - 1 - depth),
                                        QPoint(depth, image.height() / 2),
                                        QPoint(image.width() - 1 - depth, image.height() / 2)}) {
                INFO("at " << point.x() << "," << point.y() << ": " << image.pixelColor(point).name().toStdString() << ", expected grey " << expected);
                CHECK(isGrey(image.pixelColor(point), expected, kGrain));
            }
        }
        return;
    }
    // The line and what is around it in a corner, but not its antialiased inside.
    // The half pixel that the material ends inside leaves a sixteenth of it at most;
    // two edges in the same place would leave a quarter.
    int brightest = 0;
    for (int y = 0; y < radius; ++y) {
        for (int x = 0; x < radius; ++x) {
            if (std::hypot(radius - x - 0.5, radius - y - 0.5) > radius - width + 1) {
                brightest = std::max(brightest, std::abs(image.pixelColor(x, y).red() - ground));
            }
        }
    }
    CHECK(brightest <= 16);
}

TEST_CASE("The border of Acrylic is even and hides the edge below it", "[kwin][material]")
{
    startWithoutEffect();
    checkAcrylicBorder(GENERATE(true, false), false);
}

TEST_CASE("Without a border the dock draws nothing over Acrylic", "[kwin][material]")
{
    startWithoutEffect();
    app().settings->setCornerRadius(16);
    app().settings->setCornerShape(GENERATE(0, 1));
    const MaterialDock dock(krema::BackgroundStyleType::Acrylic);
    dock.waitForOwnPanelToGo();
    // Up to the icon.
    CHECK(dock.drawnInCorner(8) == 0);
}

TEST_CASE("The border is the same on Acrylic that Krema draws", "[kwin][material]")
{
    ScreenStreaming::requireInstalled();
    startWithoutEffect();
    const ScreenStreaming streaming;
    checkAcrylicBorder(GENERATE(true, false), true);
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    // Opt into the layer-shell platform plugin, as Application::run() does.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");
    if (argc == 3 && qstrcmp(argv[1], "--backdrop") == 0) {
        return ForeignBackdrop::run(argc, argv, QColor(QLatin1StringView(argv[2])));
    }
    return krema::test::runWithWaylandLog([&] {
        QApplication application(argc, argv);
        if (QQuickStyle::name().isEmpty()) {
            QQuickStyle::setStyle(u"org.kde.desktop"_s);
        }
        KAboutData::setApplicationData(KAboutData(u"krema"_s, u"Krema"_s, u"test"_s));
        initResources();
        return Catch::Session().run(argc, argv);
    });
}
