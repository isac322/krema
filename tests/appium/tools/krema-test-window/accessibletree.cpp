// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Qt plugin that hands the accessibility tree of the application it is loaded
// into to the E2E tests, over a Unix socket. Over AT-SPI a lookup costs several
// D-Bus calls for every node, a quarter of the CPU time of the whole suite.
//
// It reads the QAccessible interfaces that Qt's AT-SPI bridge reads, by the
// bridge's rules (qtbase/src/gui/accessible/linux/atspiadaptor.cpp).
// test_smoke.py compares both trees on every distro.
//
// Loaded with QT_QPA_GENERIC_PLUGINS=kremaaccessibletree:<socket path>. One
// request per line, one reply each, preceded by its size (32 bits, native):
//   role <QAccessible::Role> <tag>  names the elements of a role; empty reply
//   tree <levels>                   the tree below the application, 0 for all
//   node <id>                       one element without children; empty if gone
//   focus <id>                      its SetFocus action; "1" if it has one
//   rest                            "1" if nothing on screen is about to change
//   watch <id>                      records one element at every frame from now on
//   watched                         its different states so far, with their time in ms,
//                                   and when the pointer first moved or left (or -1)
//   hold <ms>                       how long a still press takes to open a menu

#include <QAccessible>
#include <QElapsedTimer>
#include <QGenericPlugin>
#include <QGuiApplication>
#include <QHash>
#include <QPointer>
#include <QSocketNotifier>
#include <QStyleHints>
#include <QTimer>
#include <QXmlStreamWriter>
#include <QtCore/private/qabstractanimation_p.h>
#include <QtGui/private/qwindow_p.h>
#include <QtGui/qguiapplication_platform.h>

#include <algorithm>
#include <array>
#include <functional>
#include <glib.h>
#include <memory>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>

using namespace Qt::StringLiterals;

namespace
{

/// spiStatesFromQState() and AtSpiAdaptor's "GetState", in the order and with
/// the names of AT-SPI's state enumeration.
QString states(QAccessibleInterface *node)
{
    const QAccessible::State s = node->state();
    const QAccessible::Role role = node->role();
    const bool visible = !s.invisible && !s.offscreen;
    bool horizontal = false;
    bool vertical = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
    if (const auto *attributes = node->attributesInterface()) {
        const QVariant orientation = attributes->attributeValue(QAccessible::Attribute::Orientation);
        horizontal = orientation.isValid() && orientation.value<Qt::Orientation>() == Qt::Horizontal;
        vertical = orientation.isValid() && !horizontal;
    }
#endif
    const std::pair<bool, QLatin1StringView> all[] = {
        {s.active, "active"_L1},
        {s.busy, "busy"_L1},
        {s.checked, "checked"_L1},
        {s.collapsed, "collapsed"_L1},
        {s.editable, "editable"_L1},
        {!s.disabled, "enabled"_L1},
        {s.expandable, "expandable"_L1},
        {s.expanded, "expanded"_L1},
        {s.focusable, "focusable"_L1},
        {s.focused, "focused"_L1},
        {horizontal, "horizontal"_L1},
        {s.modal, "modal"_L1},
        {s.multiLine, "multi line"_L1},
        {s.multiSelectable, "multiselectable"_L1},
        {s.pressed, "pressed"_L1},
        {s.sizeable, "resizable"_L1},
        {s.selectable || s.extSelectable, "selectable"_L1},
        {s.selected, "selected"_L1},
        {!s.disabled, "sensitive"_L1},
        {visible, "showing"_L1},
        {role == QAccessible::TreeItem || role == QAccessible::ListItem, "transient"_L1},
        {vertical, "vertical"_L1},
        {visible, "visible"_L1},
        {node->tableInterface() != nullptr, "manages descendants"_L1},
        {s.checkStateMixed, "indeterminate"_L1},
        {s.marqueed || s.animated, "animated"_L1},
        {s.defaultButton, "is default"_L1},
        {s.traversed, "visited"_L1},
        {s.checkable, "checkable"_L1},
        {s.hasPopup, "has popup"_L1},
        {s.readOnly, "read only"_L1},
    };
    QStringList names;
    for (const auto &[set, name] : all) {
        if (set) {
            names.append(name);
        }
    }
    return names.join(", "_L1);
}

/// Calls @p done once this application has handled everything that the
/// compositor had sent it, and what that posted.
void whenCaughtUp(QObject *context, std::function<void()> done)
{
    static const wl_callback_listener listener{.done = [](void *data, wl_callback *callback, uint32_t) {
        wl_callback_destroy(callback);
        const std::unique_ptr<std::function<void()>> caughtUp(static_cast<std::function<void()> *>(data));
        (*caughtUp)();
    }};
    // An animation starts one pass of the event loop after what triggers it.
    // The last step is a source of its own: Qt's always has work while it runs.
    auto *caughtUp = new std::function<void()>([context = QPointer(context), done = std::move(done)]() {
        QTimer::singleShot(0, context, [context, done]() {
            const auto run = [](void *data) -> gboolean {
                const std::unique_ptr<std::function<void()>> last(static_cast<std::function<void()> *>(data));
                (*last)();
                return G_SOURCE_REMOVE;
            };
            g_idle_add_full(G_PRIORITY_DEFAULT,
                            run,
                            new std::function<void()>([context, done]() {
                                if (context) {
                                    done();
                                }
                            }),
                            nullptr);
        });
    });
    wl_display *display = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display();
    wl_callback_add_listener(wl_display_sync(display), &listener, caughtUp);
    wl_display_flush(display);
}

/// Whether a timer ends within this, e.g. the delay that keeps the dock zoomed
/// after the pointer has left. The settle time of the tests without this plugin.
constexpr int Soon = 300;

/// No animation runs, no window waits to lay itself out and draw, and the event
/// loop has nothing to do soon.
bool atRest()
{
    int priority = 0;
    int next = 0;
    // As before a nested event loop.
    if (g_main_context_prepare(g_main_context_default(), &priority)) {
        return false;
    }
    g_main_context_query(g_main_context_default(), priority, &next, nullptr, 0);
    if (next >= 0 && next <= Soon) {
        return false;
    }
    const QUnifiedTimer *animations = QUnifiedTimer::instance(false);
    if (animations && const_cast<QUnifiedTimer *>(animations)->runningAnimationCount() > 0) {
        return false;
    }
    return std::ranges::none_of(QGuiApplication::allWindows(), [](const QWindow *window) {
        return window->isExposed() && QWindowPrivate::get(const_cast<QWindow *>(window))->updateRequestPending;
    });
}

class AccessibleTree : public QObject
{
    Q_OBJECT
public:
    explicit AccessibleTree(const QByteArray &path)
    {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        const int server = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (size_t(path.size()) >= sizeof(address.sun_path)) {
            qFatal("The accessible tree's socket path is too long: %s", path.constData());
        }
        qstrncpy(address.sun_path, path.constData(), sizeof(address.sun_path));
        ::unlink(path.constData());
        if (::bind(server, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 || ::listen(server, 1) != 0) {
            qFatal("The accessible tree cannot listen on %s: %s", path.constData(), strerror(errno));
        }
        connect(new QSocketNotifier(server, QSocketNotifier::Read, this), &QSocketNotifier::activated, this, [this, server]() {
            const int client = ::accept4(server, nullptr, nullptr, SOCK_CLOEXEC);
            auto *notifier = new QSocketNotifier(client, QSocketNotifier::Read, this);
            connect(notifier, &QSocketNotifier::activated, this, [this, client, notifier, line = QByteArray()]() mutable {
                std::array<char, 4096> buffer;
                const ssize_t size = ::read(client, buffer.data(), buffer.size());
                if (size <= 0) {
                    delete notifier;
                    ::close(client);
                    return;
                }
                line.append(buffer.data(), size);
                for (qsizetype end = 0; (end = line.indexOf('\n')) >= 0; line.remove(0, end + 1)) {
                    if (line.first(end) == "rest") {
                        whenCaughtUp(notifier, [client]() {
                            send(client, atRest() ? "1" : "0");
                        });
                    } else {
                        send(client, reply(line.first(end)));
                    }
                }
            });
        });
    }

private:
    static void send(int client, const QByteArray &data)
    {
        const quint32 size = data.size();
        QByteArray message(reinterpret_cast<const char *>(&size), sizeof(size));
        message.append(data);
        for (qsizetype sent = 0; sent < message.size();) {
            const ssize_t part = ::send(client, message.constData() + sent, message.size() - sent, MSG_NOSIGNAL);
            if (part < 0) {
                return; // the test is gone
            }
            sent += part;
        }
    }

    QByteArray reply(const QByteArray &request)
    {
        const QList<QByteArray> words = request.split(' ');
        const uint argument = words.value(1).toUInt();
        QByteArray data;
        QXmlStreamWriter xml(&data);
        if (words.first() == "role") {
            m_tags.insert(int(argument), QString::fromUtf8(words.value(2)));
        } else if (words.first() == "tree") {
            write(xml, QAccessible::queryAccessibleInterface(qApp), argument == 0 ? -1 : int(argument));
        } else if (words.first() == "watch") {
            watch(argument);
        } else if (words.first() == "watched") {
            data = "<watched pointer=\"" + QByteArray::number(m_pointerMoved) + "\">" + m_frames + "</watched>";
        } else if (words.first() == "hold") {
            QGuiApplication::styleHints()->setMousePressAndHoldInterval(int(argument));
        } else if (QAccessibleInterface *node = QAccessible::accessibleInterface(argument); node && node->isValid()) {
            if (words.first() == "node") {
                write(xml, node, 0);
            } else if (auto *actions = node->actionInterface(); actions && actions->actionNames().contains(QAccessibleActionInterface::setFocusAction())) {
                actions->doAction(QAccessibleActionInterface::setFocusAction());
                data = "1";
            }
        }
        return data;
    }

    /// A test that looks from outside can miss what is on screen for a moment.
    void watch(uint id)
    {
        m_watched = id;
        m_frames.clear();
        m_lastFrame.clear();
        m_pointerMoved = -1;
        m_clock.start();
        qApp->installEventFilter(this);
        for (QWindow *window : QGuiApplication::allWindows()) {
            // Of QQuickWindow: the items are as this frame will show them.
            if (window->metaObject()->indexOfSignal("afterAnimating()") >= 0) {
                connect(window, SIGNAL(afterAnimating()), this, SLOT(recordFrame()), Qt::UniqueConnection);
            }
        }
    }

    bool eventFilter(QObject *receiver, QEvent *event) override
    {
        if (m_pointerMoved < 0 && receiver->isWindowType() && (event->type() == QEvent::MouseMove || event->type() == QEvent::Leave)) {
            m_pointerMoved = m_clock.elapsed();
        }
        return false;
    }

    Q_SLOT void recordFrame()
    {
        QAccessibleInterface *node = QAccessible::accessibleInterface(m_watched);
        if (!node || !node->isValid()) {
            return;
        }
        QByteArray frame;
        QXmlStreamWriter xml(&frame);
        write(xml, node, 0);
        if (frame != m_lastFrame) {
            m_lastFrame = frame;
            m_frames += "<frame ms=\"" + QByteArray::number(m_clock.elapsed()) + "\">" + frame + "</frame>";
        }
    }

    void write(QXmlStreamWriter &xml, QAccessibleInterface *node, int levels)
    {
        const int role = node->role();
        xml.writeStartElement(m_tags.value(role, u"role-%1"_s.arg(role)));
        xml.writeAttribute("id"_L1, QString::number(QAccessible::uniqueId(node)));
        xml.writeAttribute("name"_L1, node->text(QAccessible::Name));
        xml.writeAttribute("description"_L1, node->text(QAccessible::Description));
        xml.writeAttribute("states"_L1, states(node));
        const QRect rect = node->rect();
        xml.writeAttribute("x"_L1, QString::number(rect.x()));
        xml.writeAttribute("y"_L1, QString::number(rect.y()));
        xml.writeAttribute("width"_L1, QString::number(rect.width()));
        xml.writeAttribute("height"_L1, QString::number(rect.height()));
        if (auto *value = node->valueInterface()) {
            xml.writeAttribute("value"_L1, QString::number(value->currentValue().toDouble(), 'g', 17));
        }
        for (int i = 0, count = levels == 0 ? 0 : node->childCount(); i < count; ++i) {
            if (QAccessibleInterface *child = node->child(i); child && child->isValid()) {
                write(xml, child, levels - 1);
            }
        }
        xml.writeEndElement();
    }

    QHash<int, QString> m_tags;
    uint m_watched = 0;
    QByteArray m_frames;
    QByteArray m_lastFrame;
    QElapsedTimer m_clock;
    qint64 m_pointerMoved = -1;
};

} // namespace

class AccessibleTreePlugin : public QGenericPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "accessibletree.json")

public:
    QObject *create(const QString &, const QString &specification) override
    {
        // Not for the applications this one starts.
        qunsetenv("QT_QPA_GENERIC_PLUGINS");
        return new AccessibleTree(specification.toLocal8Bit());
    }
};

#include "accessibletree.moc"
