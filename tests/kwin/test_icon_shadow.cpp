// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The icons' soft shadow as rendered: it lies around the icons, leaves their
// artwork alone and is not cut off by the dock surface, not even around an icon
// that bounces at the highest zoom.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"

#include "krema.h"
#include "models/dockmodel.h"
#include "models/launcherentrytracker.h"
#include "models/notificationtracker.h"
#include "shell/dockshell.h"
#include "shell/dockview.h"
#include "shell/multidockmanager.h"

#include <KAboutData>
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QProcess>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTest>
#include <QTransform>
#include <QtQml>

#include <algorithm>
#include <cmath>
#include <memory>

static void initResources()
{
    Q_INIT_RESOURCE(qml);
}

namespace
{
constexpr int kTimeoutMs = 15000;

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

/// Pins four launchers with a plain square icon.
void pinLaunchers()
{
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    REQUIRE(QDir().mkpath(dataHome + QStringLiteral("/applications")));
    QImage artwork(256, 256, QImage::Format_ARGB32_Premultiplied);
    artwork.fill(QColor(240, 180, 40));
    const QString iconPath = dataHome + QStringLiteral("/krema-icon-shadow.png");
    REQUIRE(artwork.save(iconPath));

    QStringList launchers;
    for (const QString &name : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")}) {
        QFile desktop(dataHome + QStringLiteral("/applications/krema-icon-shadow-%1.desktop").arg(name));
        REQUIRE(desktop.open(QIODevice::WriteOnly));
        desktop.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Shadow %1\nExec=true\nIcon=%2\n").arg(name, iconPath).toUtf8());
        launchers << QUrl::fromLocalFile(desktop.fileName()).toString();
    }
    QProcess::execute(QStringLiteral("kbuildsycoca6"), {});
    app().model->setPinnedLaunchers(launchers);
}

QList<QQuickItem *> dockItems(QQuickItem *root)
{
    QList<QQuickItem *> found;
    QList<QQuickItem *> pending{root};
    while (!pending.isEmpty()) {
        QQuickItem *item = pending.takeFirst();
        if (item->property("zoomScale").isValid() && item->property("isPressed").isValid()) {
            found << item;
        }
        pending << item->childItems();
    }
    return found;
}

/// The dock with the launchers, on a transparent panel.
struct Dock {
    krema::MultiDockManager manager{app().settings.get(), app().model.get(), app().tracker.get()};
    krema::DockView *view = nullptr;
    QList<QQuickItem *> items;

    Dock()
    {
        manager.initialize();
        // The manager may still replace the shell while it adopts the output
        // order, and the dock slides in: take the one that stays.
        QElapsedTimer steady;
        REQUIRE(QTest::qWaitFor(
            [this, &steady] {
                auto *shell = manager.primaryShell();
                krema::DockView *current = shell ? shell->view() : nullptr;
                const bool ready = current && current->isExposed() && current->rootObject() && dockItems(current->rootObject()).size() == 4;
                if (!ready || current != view) {
                    view = ready ? current : nullptr;
                    steady.start();
                }
                return view && steady.elapsed() > 1500;
            },
            kTimeoutMs));
        items = dockItems(view->rootObject());
        if (view->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
            SKIP("Shaders need a GPU or a software OpenGL");
        }
    }

    static QQuickItem *icon(QQuickItem *item)
    {
        const auto children = item->childItems();
        const auto found = std::ranges::find_if(children, [](QQuickItem *child) {
            return child->property("shadowSource").isValid();
        });
        return found == children.end() ? nullptr : *found;
    }

    QImage grab(bool shadow)
    {
        app().settings->setIconShadowEnabled(shadow);
        QTest::qWait(300);
        const QImage image = view->grabWindow().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        REQUIRE_FALSE(image.isNull());
        return image;
    }
};

/// Pixels of @p with, placed at the same distance from the bottom edge.
QImage alignedToBottom(const QImage &with, const QImage &without)
{
    return with.copy(0, with.height() - without.height(), without.width(), without.height());
}

struct Difference {
    int artwork = 0;
    int changedArtwork = 0;
    int shadow = 0;
};

/// @p opacity is that of the icons, whose artwork has no translucent parts.
Difference compareShadow(const QImage &off, const QImage &on, qreal opacity)
{
    const QImage same = alignedToBottom(on, off);
    const int solid = qRound(255 * opacity);
    Difference result;
    for (int y = 0; y < off.height(); ++y) {
        for (int x = 0; x < off.width(); ++x) {
            const QRgb before = off.pixel(x, y);
            const QRgb after = same.pixel(x, y);
            if (qAlpha(before) == solid) {
                ++result.artwork;
                result.changedArtwork += before != after;
            } else if (qAlpha(before) == 0) {
                result.shadow += qAlpha(after) > 0;
            }
        }
    }
    return result;
}

} // namespace

TEST_CASE("The icon shadow is drawn around the icons and not on them", "[icon-shadow]")
{
    pinLaunchers();
    KremaSettings &settings = *app().settings;
    const auto restore = qScopeGuard([&settings] {
        settings.setDefaults();
    });
    settings.setBackgroundStyle(1);
    // Neighbours are close enough for the shadow of one to reach the other.
    settings.setIconSpacing(0);
    settings.setIconOpacityInactive(1.0);

    Dock dock;
    const QImage off = dock.grab(false);
    const QRegion mask = dock.view->mask();
    const QImage on = dock.grab(true);
    CHECK(on.height() > off.height());
    CHECK(dock.view->mask().boundingRect().size() == mask.boundingRect().size());

    Difference difference = compareShadow(off, on, 1.0);
    CHECK(difference.artwork > 2000);
    CHECK(difference.changedArtwork == 0);
    CHECK(difference.shadow > 1000);

    // Neither does a translucent icon show its own shadow, whatever moves it.
    // Its neighbours are out of reach here: they may show it.
    settings.setIconSpacing(64);
    settings.setIconOpacityInactive(0.8);
    QTest::qWait(500);
    QQuickItem *item = dock.items.first();
    QQmlListReference transforms(dock.icon(item), "transform");
    REQUIRE(transforms.count() == 4);
    const auto checkOwnArtwork = [&dock](const char *what) {
        INFO(what);
        const Difference difference = compareShadow(dock.grab(false), dock.grab(true), 0.8);
        CHECK(difference.artwork > 2000);
        CHECK(difference.changedArtwork == 0);
        CHECK(difference.shadow > 1000);
    };
    checkOwnArtwork("at rest");
    REQUIRE(transforms.at(1)->setProperty("y", -14));
    checkOwnArtwork("bouncing");
    REQUIRE(transforms.at(2)->setProperty("angle", 5));
    checkOwnArtwork("bouncing and wiggling");
    // A press darkens the icon through a layer, which takes the icon's texture
    // with it when it goes.
    item->setProperty("isPressed", true);
    QTest::qWait(500);
    checkOwnArtwork("pressed");
    dock.grab(true);
    item->setProperty("isPressed", false);
    QTest::qWait(500);
    const QImage released = dock.view->grabWindow().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const Difference afterPress = compareShadow(dock.grab(false), released, 0.8);
    CHECK(afterPress.changedArtwork == 0);
    CHECK(afterPress.shadow > 1000);
}

TEST_CASE("Shadows do not jump beside neighbours while the zoom moves", "[icon-shadow]")
{
    pinLaunchers();
    KremaSettings &settings = *app().settings;
    const auto restore = qScopeGuard([&settings] {
        settings.setDefaults();
    });
    const int style = GENERATE(0, 1);
    CAPTURE(style);
    settings.setBackgroundStyle(1);
    settings.setZoomStyle(style);
    settings.setMaxZoomFactor(4.0);
    settings.setZoomSpreadFactor(0.6);
    settings.setZoomAnimationPreset(3);
    // No tooltip comes up meanwhile.
    settings.setPreviewHoverDelay(600000);
    settings.setIconOpacityInactive(0.8);

    Dock dock;
    QQuickItem *root = dock.view->rootObject();
    const auto centre = [root](QQuickItem *item) {
        return item->mapToItem(root, QPointF(item->width() / 2, item->height() / 2));
    };
    const QPointF from = centre(dock.items[1]);
    const QPointF to = centre(dock.items[2]);
    const qreal bottom = root->height() - from.y();
    const int steps = qRound(to.x() - from.x()); // a pixel each

    // How dark the shadows make the picture at every step of the pointer.
    const auto sweep = [&](bool shadow) {
        dock.grab(shadow);
        QList<qint64> sums;
        for (int step = 0; step <= steps; ++step) {
            const qreal x = from.x() + step;
            QTest::mouseMove(dock.view, QPointF(x, root->height() - bottom).toPoint());
            QTest::qWait(20);
            const QImage image = dock.view->grabWindow().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            qint64 sum = 0;
            for (int y = 0; y < image.height(); ++y) {
                for (int column = 0; column < image.width(); ++column) {
                    sum += qAlpha(image.pixel(column, y));
                }
            }
            sums << sum;
        }
        return sums;
    };
    const QList<qint64> without = sweep(false);
    const QList<qint64> with = sweep(true);
    REQUIRE(dock.items[2]->property("currentScale").toReal() > 3.9);

    for (int step = 1; step <= steps; ++step) {
        const qint64 before = with[step - 1] - without[step - 1];
        const qint64 now = with[step] - without[step];
        CAPTURE(step, before, now);
        CHECK(now > 0);
        CHECK(std::abs(now - before) < before / 10);
    }
}

TEST_CASE("The surface holds the shadow of a bouncing icon at the highest zoom", "[icon-shadow]")
{
    using Edge = krema::DockPlatform::Edge;
    pinLaunchers();
    KremaSettings &settings = *app().settings;
    const auto restore = qScopeGuard([&settings] {
        settings.setDefaults();
    });
    const Edge edge = GENERATE(Edge::Bottom, Edge::Top, Edge::Left, Edge::Right);
    CAPTURE(static_cast<int>(edge));
    settings.setEdge(static_cast<int>(edge));
    settings.setBackgroundStyle(1);
    settings.setIconSize(24);
    settings.setMaxZoomFactor(8.0);
    settings.setIconOpacityInactive(1.0);

    Dock dock;
    REQUIRE(dock.view->maxZoomFactor() == 8.0);
    QQuickItem *item = dock.items.first();
    item->setProperty("currentScale", 8.0);
    QQuickItem *icon = Dock::icon(item);
    REQUIRE(icon);
    // The second transform of the icon is the attention bounce.
    QQmlListReference transforms(icon, "transform");
    REQUIRE(transforms.count() == 4);
    const bool vertical = edge == Edge::Left || edge == Edge::Right;
    const bool backwards = edge == Edge::Bottom || edge == Edge::Right;
    REQUIRE(transforms.at(1)->setProperty(vertical ? "x" : "y", backwards ? -14 : 14));

    QImage image = dock.grab(true);
    // Turn the picture so that the side away from the screen edge is on top.
    image = image.transformed(QTransform().rotate(edge == Edge::Top ? 180 : edge == Edge::Left ? -90 : edge == Edge::Right ? 90 : 0));
    const auto strongest = [&image](int y) {
        int alpha = 0;
        for (int x = 0; x < image.width(); ++x) {
            alpha = std::max(alpha, qAlpha(image.pixel(x, y)));
        }
        return alpha;
    };
    // It fades out before the surface ends, and is there further down.
    CHECK(strongest(0) <= 1);
    int first = 0;
    while (first < image.height() && strongest(first) < 255) {
        ++first;
    }
    REQUIRE(first < image.height());
    INFO("the icon starts " << first << " px from the surface's end");
    CHECK(strongest(first - 4) > 10);
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    // Opt into the layer-shell platform plugin. Equivalent to the deprecated
    // LayerShellQt::Shell::useLayerShell(), which only sets this variable.
    qputenv("QT_WAYLAND_SHELL_INTEGRATION", "layer-shell");

    QApplication application(argc, argv);
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }
    KAboutData aboutData(QStringLiteral("krema"), QStringLiteral("Krema"), QStringLiteral("test"));
    KAboutData::setApplicationData(aboutData);
    initResources();

    return Catch::Session().run(argc, argv);
}
