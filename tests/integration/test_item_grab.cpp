// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// An item can be deleted while the render thread draws its picture (#328).
//
// QML's Item.grabToImage() crashes here with Qt 6.12, and passes with older
// versions. The ctest image of CI (Fedora 43) has Qt 6.10, so there this only
// checks that krema::grabItemImage() works. No CI job runs it with Qt 6.12.
//
// Draws nothing real: main() selects Qt's null renderer, on its own thread.

#include "../waitlimit.h"

#include "utils/itemgrab.h"

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QGuiApplication>
#include <QImage>
#include <QJSValue>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGNode>
#include <QSemaphore>
#include <QTest>

#include <atomic>
#include <memory>

using namespace Qt::StringLiterals;
using krema::test::kTimeoutMs;

namespace
{

/// Stops the render thread in the drawing of a grab.
struct Gate {
    std::atomic<bool> armed = false; ///< from the end of a frame on, when grabs are drawn
    QSemaphore reached;
    QSemaphore open;
};

class GateNode : public QSGNode
{
public:
    explicit GateNode(std::shared_ptr<Gate> gate)
        : m_gate(std::move(gate))
    {
        setFlag(UsePreprocess);
    }

    void preprocess() override
    {
        if (m_gate->armed.exchange(false)) {
            m_gate->reached.release();
            m_gate->open.tryAcquire(1, kTimeoutMs);
        }
    }

private:
    std::shared_ptr<Gate> m_gate;
};

class GateItem : public QQuickItem
{
public:
    explicit GateItem(std::shared_ptr<Gate> gate, QQuickItem *parent)
        : QQuickItem(parent)
        , m_gate(std::move(gate))
    {
        setFlag(ItemHasContents);
        setSize({64, 32});
    }

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override
    {
        return old ? old : new GateNode(m_gate);
    }

private:
    std::shared_ptr<Gate> m_gate;
};

struct Fixture {
    Fixture()
    {
        window.resize(200, 100);
        window.show();
        REQUIRE(QTest::qWaitForWindowExposed(&window, kTimeoutMs));
        QQmlComponent component(&engine);
        component.setData("import QtQuick; Item { width: 64; height: 32 }", {});
        item = qobject_cast<QQuickItem *>(component.create());
        REQUIRE(item);
        item->setParentItem(window.contentItem());
        new GateItem(gate, item);
        engine.globalObject().setProperty(u"images"_s, engine.newArray());
        callback = engine.evaluate(u"image => images.push(image)"_s);
    }

    ~Fixture()
    {
        gate->open.release(); // a failed check must not leave the thread there
    }

    [[nodiscard]] int calls() const
    {
        return engine.globalObject().property(u"images"_s).property(u"length"_s).toInt();
    }

    [[nodiscard]] QImage image() const
    {
        return engine.globalObject().property(u"images"_s).property(0).toVariant().value<QImage>();
    }

    std::shared_ptr<Gate> gate = std::make_shared<Gate>();
    QQmlEngine engine;
    QQuickWindow window;
    QQuickItem *item = nullptr;
    QJSValue callback;
};

} // namespace

TEST_CASE("The image of an item reaches the callback once", "[grab]")
{
    Fixture f;
    REQUIRE(krema::grabItemImage(f.item, f.callback, QSize(32, 16)));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return f.calls() > 0;
        },
        kTimeoutMs));
    CHECK(f.image().size() == QSize(32, 16));

    // Its own size, and nothing left of the first one.
    REQUIRE(krema::grabItemImage(f.item, f.callback, {}));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return f.calls() > 1;
        },
        kTimeoutMs));
    CHECK(f.calls() == 2);
}

TEST_CASE("An item that cannot be grabbed is reported", "[grab]")
{
    Fixture f;
    f.item->setSize({});
    CHECK_FALSE(krema::grabItemImage(f.item, f.callback, {}));
    f.item->setSize({64, 32});
    f.item->setParentItem(nullptr);
    CHECK_FALSE(krema::grabItemImage(f.item, f.callback, {}));
    delete f.item;
}

TEST_CASE("An item can be deleted while its image is drawn", "[grab]")
{
    Fixture f;
    // Connected before the grab connects its own drawing to the same signal.
    QObject::connect(
        &f.window,
        &QQuickWindow::afterRendering,
        &f.window,
        [gate = f.gate] {
            gate->armed = true;
        },
        Qt::DirectConnection);
    REQUIRE(krema::grabItemImage(f.item, f.callback, {}));
    REQUIRE(QTest::qWaitFor(
        [&] {
            return f.gate->reached.tryAcquire();
        },
        kTimeoutMs));

    delete f.item;
    f.gate->open.release();
    REQUIRE(QTest::qWaitFor(
        [&] {
            return f.calls() > 0;
        },
        kTimeoutMs));
}

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QSG_RENDER_LOOP", "threaded");
    qputenv("QSG_RHI_BACKEND", "null");
    QGuiApplication application(argc, argv);
    return Catch::Session().run(argc, argv);
}
