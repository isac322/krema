// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Draws icon shadows with the GPU and compares them with the panel's shadow:
// one lamp, so a box casts the same shadow whether it is a panel or an icon.
//
// Must run under run-with-kwin.sh.

#include "../isolatedsession.h"
#include "../waitlimit.h"

#include "style/iconshadow.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>

#include <algorithm>
#include <cstdlib>
#include <memory>

using krema::IconShadowItem;
using krema::IconShadowLayer;

namespace
{
using krema::test::kTimeoutMs;

// `box` is 60 px wide, 20 px above the ground, under a lamp to its upper left.
constexpr auto scene = R"(
import QtQuick
import com.bhyoo.krema 1.0

Window {
    id: window
    width: 300; height: 300
    visible: true
    color: "white"
    flags: Qt.FramelessWindowHint

    property bool asPanel: false
    property alias layer: layer
    property alias shadow: shadow

    ShaderEffect {
        visible: window.asPanel
        property real panelWidth: 60
        property real panelHeight: 60
        property real cornerRadius: 0
        property real smoothCorners: 0
        property real elevation: 20
        property real lightX: -80
        property real lightY: -120
        property real lightZ: 200
        property real lightRadius: 6
        property real shadowR: 0
        property real shadowG: 0
        property real shadowB: 0
        property real shadowA: 0.8
        property real margin: 90
        property real panelAlpha: -1
        anchors.centerIn: parent
        width: 240; height: 240
        fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
    }
    IconShadowLayer {
        id: layer
        visible: !window.asPanel
        panel: Qt.rect(120, 120, 60, 60)
        panelCatches: false
        lightX: -80
        lightY: -120
        lightZ: 200
        lightRadius: 6
        shadowColor: "black"
        intensity: 0.8
        iconElevation: 20

        IconShadowItem {
            id: shadow
            lighting: layer
            icon: Qt.vector4d(150, 150, 60, 0)
        }
    }
    Rectangle {
        id: picture
        objectName: "picture"
        width: 128; height: 128
        color: "red"
        visible: false
        layer.enabled: true
        layer.mipmap: true
    }
}
)";

struct Scene {
    QQmlEngine engine;
    std::unique_ptr<QQuickWindow> window;
    IconShadowLayer *layer = nullptr;
    IconShadowItem *shadow = nullptr;

    Scene()
    {
        QQmlComponent component(&engine);
        component.setData(scene, QUrl(QStringLiteral("qrc:/qml/test.qml")));
        window.reset(qobject_cast<QQuickWindow *>(component.create()));
        INFO(component.errorString().toStdString());
        REQUIRE(window);
        REQUIRE(QTest::qWaitForWindowExposed(window.get(), kTimeoutMs));
        layer = window->property("layer").value<IconShadowLayer *>();
        shadow = window->property("shadow").value<IconShadowItem *>();
        REQUIRE(layer);
        REQUIRE(shadow);
    }

    QImage grab() const
    {
        return window->grabWindow().scaled(300, 300).convertToFormat(QImage::Format_Grayscale8);
    }

    QImage grabPanelShadow() const
    {
        window->setProperty("asPanel", true);
        const QImage image = grab();
        window->setProperty("asPanel", false);
        return image;
    }

    void usePicture() const
    {
        shadow->setOutline(window->findChild<QQuickItem *>(QStringLiteral("picture")));
    }
};

/// Around the icon, which covers its shadow: nothing is drawn under it. The
/// panel's shader is exact only along straight edges, so @p corners can be left
/// out: more than three times the softness (20 px) from both ends of the
/// shadow, which reaches from 126 to 192 in x and from 130 to 197 in y.
int largestDifference(const QImage &a, const QImage &b, bool corners)
{
    const QRect icon(119, 119, 62, 62);
    int largest = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const bool edge = (x > 146 && x < 172) || (y > 150 && y < 177);
            if (!icon.contains(x, y) && (corners || edge)) {
                largest = std::max(largest, std::abs(qGray(a.pixel(x, y)) - qGray(b.pixel(x, y))));
            }
        }
    }
    return largest;
}

int darkness(const QImage &image, int x, int y)
{
    return 255 - qGray(image.pixel(x, y));
}

} // namespace

TEST_CASE("An icon casts the shadow a panel of its shape would cast", "[icon-shadow]")
{
    Scene s;
    const QImage panel = s.grabPanelShadow();
    REQUIRE(darkness(panel, 184, 170) > 150);

    // The box itself, without a picture.
    CHECK(largestDifference(s.grab(), panel, true) <= 2);

    // The same box as a picture, whose blur is approximate: 5% of the light.
    s.usePicture();
    CHECK(largestDifference(s.grab(), panel, false) <= 13);

    // At rest half as large, and magnified around a point of its own.
    s.shadow->setProperty("icon", QVector4D(135, 135, 30, 0));
    s.shadow->setProperty("origin", QPointF(120, 120));
    s.shadow->setProperty("zoom", 2.0);
    CHECK(largestDifference(s.grab(), panel, false) <= 13);
}

TEST_CASE("The shadow falls closer on the panel than past its edge", "[icon-shadow]")
{
    Scene s;
    s.usePicture();
    s.layer->setProperty("lightRadius", 0.5);
    // An icon hanging over the right edge of a panel 20 px above the desktop.
    s.layer->setProperty("panel", QRectF(90, 90, 60, 120));
    s.layer->setProperty("panelCatches", true);
    s.layer->setProperty("panelElevation", 20.0);
    s.layer->setProperty("iconElevation", 20.0);
    s.shadow->setProperty("icon", QVector4D(150, 150, 60, 0));
    const QImage image = s.grab();

    // The lamp stands at (40, 30). On the panel, 20 px below the icon, its
    // lower edge at 180 lands at 30 + 150 * 180 / 160 = 199; on the desktop,
    // 40 px below, at 30 + 150 * 200 / 160 = 217, but the panel's own shadow
    // covers that up to x = 40 + 110 * 200 / 180 = 162.
    CHECK(darkness(image, 130, 195) > 150);
    CHECK(darkness(image, 130, 203) < 20);
    CHECK(darkness(image, 170, 212) > 150);
    CHECK(darkness(image, 170, 222) < 20);
}

TEST_CASE("The desktop is not darkened twice where the panel shades it", "[icon-shadow]")
{
    Scene s;
    // The panel's shadow reaches past the panel to the lower right; the icon's
    // falls on the same spot. This layer draws only what the panel leaves lit.
    s.layer->setProperty("panelElevation", 20.0);
    s.layer->setProperty("panelCatches", true);
    s.layer->setProperty("iconElevation", 5.0);
    s.layer->setProperty("lightRadius", 0.5);
    CHECK(darkness(s.grab(), 184, 184) < 10);
    // A preview that leaves the panel's shadow out shows all of the icon's.
    s.layer->setProperty("panelCasts", false);
    CHECK(darkness(s.grab(), 184, 184) > 150);
    s.layer->setProperty("panelCasts", true);
    s.layer->setProperty("panelElevation", 0.0);
    s.layer->setProperty("iconElevation", 25.0);
    CHECK(darkness(s.grab(), 184, 184) > 150);
}

TEST_CASE("Under a translucent icon there is no shadow", "[icon-shadow]")
{
    Scene s;
    s.usePicture();
    s.shadow->setProperty("cutout", 1.0);
    const QImage image = s.grab();
    CHECK(darkness(image, 160, 160) == 0);
    CHECK(darkness(image, 185, 185) > 100);
}

TEST_CASE("A picture of the desktop leaves out what a flat panel catches", "[icon-shadow]")
{
    Scene s;
    s.layer->setProperty("panel", QRectF(120, 120, 60, 66));
    s.layer->setProperty("lightRadius", 0.5);
    s.layer->setProperty("iconsCover", false);
    s.layer->setProperty("footprintShown", false);
    const QImage image = s.grab();
    CHECK(darkness(image, 150, 183) == 0);
    CHECK(darkness(image, 150, 190) > 150);
}

TEST_CASE("The whole shadow shows if the icon is drawn elsewhere", "[icon-shadow]")
{
    Scene s;
    s.usePicture();
    s.shadow->setProperty("cutout", 1.0);
    s.layer->setProperty("iconsCover", false);
    const QImage image = s.grab();
    CHECK(darkness(image, 160, 160) > 150);
    CHECK(darkness(image, 185, 185) > 100);
}

int main(int argc, char *argv[])
{
    krema::test::requireIsolatedSession();

    QGuiApplication application(argc, argv);
    IconShadowLayer::registerTypes();
    return Catch::Session().run(argc, argv);
}

TEST_CASE("The panel meets its shadow without a line between them", "[panel-shadow]")
{
    // A dark panel on white, 100 px wide, whose shadow covers the space beside its
    // lower right corner.
    constexpr auto panelScene = R"(
import QtQuick
import com.bhyoo.krema 1.0

Window {
    width: 300; height: 300
    visible: true
    color: "white"
    flags: Qt.FramelessWindowHint
    property alias panel: panel

    ShaderEffect {
        property real panelWidth: panel.width
        property real panelHeight: panel.height
        property real cornerRadius: panel.radius
        property real smoothCorners: panel.smoothCorners ? 1 : 0
        property real elevation: 20
        property real lightX: -80
        property real lightY: -120
        property real lightZ: 200
        property real lightRadius: 2
        property real shadowR: 0
        property real shadowG: 0
        property real shadowB: 0
        property real shadowA: 0.8
        property real margin: 50
        property real panelAlpha: panel.edgeOpacity
        anchors.fill: panel
        anchors.margins: -margin
        fragmentShader: "qrc:/qml/shaders/outer_shadow.frag.qsb"
    }
    PanelBackground {
        id: panel
        x: 100; y: 100
        width: 100; height: 100
        cornerRadius: 28
        borderEnabled: false
        borderWidth: 2
        borderColor: "#e6000000"
        glassDiffusion: 0
    }
}
)";
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(panelScene, QUrl(QStringLiteral("qrc:/qml/test.qml")));
    const std::unique_ptr<QQuickWindow> window(qobject_cast<QQuickWindow *>(component.create()));
    INFO(component.errorString().toStdString());
    REQUIRE(window);
    REQUIRE(QTest::qWaitForWindowExposed(window.get(), kTimeoutMs));
    auto *panel = window->property("panel").value<QQuickItem *>();
    REQUIRE(panel);
    const auto grab = [&window] {
        return window->grabWindow().scaled(300, 300).convertToFormat(QImage::Format_Grayscale8);
    };

    for (const bool smooth : {false, true}) {
        INFO((smooth ? "smooth" : "round"));
        panel->setProperty("smoothCorners", smooth);

        // The panel is darker than the shadow: nothing lighter than the shadow
        // where they meet, with or without a border.
        panel->setProperty("fillColor", QColor(0, 0, 0, 230));
        for (const bool border : {false, true}) {
            INFO((border ? "border" : "no border"));
            panel->setProperty("borderEnabled", border);
            const QImage image = grab();
            const int shadow = qGray(image.pixel(204, 150));
            REQUIRE(shadow < 60);
            int lightest = 0;
            for (int y = 150; y < 200; ++y) {
                for (int x = 150; x < 200; ++x) {
                    lightest = std::max(lightest, qGray(image.pixel(x, y)));
                }
            }
            // Qt antialiases a Rectangle a little differently. A shadow that ends
            // where the panel begins leaves pixels 30 lighter.
            CHECK(lightest <= shadow + 12);
        }

        // No shadow shows through the outermost pixels of a translucent panel.
        panel->setProperty("borderEnabled", false);
        panel->setProperty("fillColor", QColor(255, 255, 255, 128));
        const QImage image = grab();
        CHECK(darkness(image, 199, 150) <= 1);
        CHECK(darkness(image, 150, 199) <= 1);
        CHECK(darkness(image, 200, 150) > 150);
    }
}
