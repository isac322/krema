// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "materialbackdrop.h"

#include "platform/kwinversion.h"
#include "qwayland-krema-material-v1.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KWindowSystem>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QPlatformSurfaceEvent>
#include <QQmlProperty>
#include <QQuickWindow>
#include <QScreen>
#include <QtWaylandClient/QWaylandClientExtension>
#include <qpa/qplatformwindow_p.h>

#include <wayland-client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>

Q_LOGGING_CATEGORY(lcMaterial, "krema.shell.material", QtInfoMsg)

using namespace std::chrono_literals;
using namespace Qt::StringLiterals;

namespace krema
{

using WaylandWindow = QNativeInterface::Private::QWaylandWindow;

namespace
{

/// The material reads this far around the panel (see MaterialRenderer).
constexpr int s_backdropMargin = 14;
/// Around the panel, for the dark line beside it.
constexpr int s_overhang = 2;
/// Room beyond the zoom at each end of the panel. A new area takes a new stream,
/// which every icon that comes or goes should not need.
constexpr int s_slack = 64;

/// How long KWin has to run with the effect until the effect counts as safe.
constexpr auto s_trialTime = 10s;
constexpr auto s_trialKey = "EffectOnTrial";

KConfigGroup trialState()
{
    return KSharedConfig::openStateConfig()->group(u"Material"_s);
}

/// Logical pixels between two that are on whole device pixels. Wayland scales are
/// multiples of 1/120.
int wholePixelStep(qreal scale)
{
    return 120 / std::gcd(qRound(scale * 120), 120);
}

QRect alignedOut(const QRectF &rect, const QPoint &origin, int step)
{
    const auto down = [step](qreal value, int from) {
        return from + int(std::floor((value - from) / step)) * step;
    };
    const auto up = [step](qreal value, int from) {
        return from + int(std::ceil((value - from) / step)) * step;
    };
    const QPoint topLeft(down(rect.left(), origin.x()), down(rect.top(), origin.y()));
    const QPoint end(up(rect.right(), origin.x()), up(rect.bottom(), origin.y()));
    return {topLeft, QSize(end.x() - topLeft.x(), end.y() - topLeft.y())};
}

} // namespace

class MaterialExtension : public QWaylandClientExtensionTemplate<MaterialExtension, &QtWayland::krema_material_manager_v1::destroy>,
                          public QtWayland::krema_material_manager_v1
{
public:
    /// The first version that has every request Krema sends.
    static constexpr int s_neededVersion = 2;

    MaterialExtension()
        : QWaylandClientExtensionTemplate(s_neededVersion)
    {
        connect(this, &QWaylandClientExtension::activeChanged, this, [this] {
            if (!isActive()) {
                // Binding an older global has lowered it, also for the next one.
                setVersion(s_neededVersion);
            }
        });
        initialize();
    }
};

MaterialManager *MaterialManager::instance()
{
    static auto *manager = new MaterialManager;
    return manager;
}

MaterialManager::MaterialManager()
{
    if (!KWindowSystem::isPlatformWayland()) {
        return;
    }
    m_trial.setSingleShot(true);
    m_trial.setInterval(s_trialTime);
    connect(&m_trial, &QTimer::timeout, this, &MaterialManager::endTrial);

    m_extension = std::make_unique<MaterialExtension>();
    connect(m_extension.get(), &QWaylandClientExtension::activeChanged, this, [this] {
        qCDebug(lcMaterial) << "KWin draws the material:" << isEffectActive();
        Q_EMIT drawerChanged();
    });
}

MaterialManager::~MaterialManager() = default;

bool MaterialManager::isEffectActive() const
{
    return m_extension && m_extension->isActive() && m_extension->QWaylandClientExtension::version() >= MaterialExtension::s_neededVersion;
}

MaterialManager::Drawer MaterialManager::drawer() const
{
    if (isEffectActive()) {
        return Drawer::KWin;
    }
    if (m_extension && !m_decided) {
        return Drawer::Undecided;
    }
    return !m_gaveUp && MaterialRenderer::isSupported() ? Drawer::Krema : Drawer::Nobody;
}

void MaterialManager::giveUp()
{
    if (!m_gaveUp) {
        m_gaveUp = true;
        qCInfo(lcMaterial) << "Krema cannot draw Acrylic and Liquid Glass here either; using KWin's blur";
        Q_EMIT drawerChanged();
    }
}

void MaterialManager::setWanted(const MaterialBackdrop *dock, bool wanted)
{
    if (dock) {
        // The docks know better than who asked before there was one.
        m_docks.remove(nullptr);
    }
    if (wanted) {
        m_docks.insert(dock);
    } else {
        m_docks.remove(dock);
    }
    if (m_wanted == !m_docks.isEmpty()) {
        return;
    }
    m_wanted = !m_docks.isEmpty();
    if (!m_wanted || !m_extension) {
        return;
    }
    if (!m_watchingKWin) {
        m_watchingKWin = true;
        connect(KWinVersion::instance(), &KWinVersion::answered, this, &MaterialManager::loadEffect);
        connect(KWinVersion::instance(), &KWinVersion::lost, this, [this] {
            // The state file keeps a trial that KWin did not survive.
            m_onTrial = false;
            m_trial.stop();
        });
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
            if (m_onTrial) {
                endTrial();
            }
        });
        // After a graphics reset KWin loads only the effects that are enabled.
        QDBusConnection::sessionBus()
            .connect(u"org.kde.KWin"_s, u"/Compositor"_s, u"org.kde.kwin.Compositing"_s, u"compositingToggled"_s, this, SLOT(onCompositingToggled(bool)));
    }
    // KWin keeps the effect when Krema quits, so it can be there from the start.
    m_decided = isEffectActive();
    if (!m_decided) {
        m_gaveUp = false;
        Q_EMIT drawerChanged();
        loadEffect();
    }
}

void MaterialManager::forget(const MaterialBackdrop *dock)
{
    m_docks.remove(dock);
}

void MaterialManager::onCompositingToggled(bool active)
{
    if (active) {
        loadEffect();
    }
}

void MaterialManager::loadEffect()
{
    // The answer of KWin leads here again.
    if (!m_wanted || KWinVersion::instance()->isPending()) {
        return;
    }
    const QVersionNumber kwin = KWinVersion::instance()->version();
    if (kwin.isNull()) {
        decide();
        return;
    }
    // An effect that crashes KWin would do so at every login.
    const QString trial = QCoreApplication::applicationVersion() + u' ' + kwin.toString();
    auto state = trialState();
    if (!m_onTrial && state.readEntry(s_trialKey, QString()) == trial) {
        qCWarning(lcMaterial) << "KWin" << kwin.toString() << "ended soon after it had loaded Krema's effect; not loading it again";
        decide();
        return;
    }
    m_onTrial = true;
    state.writeEntry(s_trialKey, trial);
    state.sync();

    auto load = QDBusMessage::createMethodCall(u"org.kde.KWin"_s, u"/Effects"_s, u"org.kde.kwin.Effects"_s, u"loadEffect"_s);
    load << effectName(kwin);
    load.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(load), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *finished) {
        finished->deleteLater();
        const QDBusPendingReply<bool> reply = *finished;
        if (reply.isError()) {
            // KWin may have crashed: the trial goes on.
            qCInfo(lcMaterial) << "KWin cannot load Krema's effect:" << reply.error().message();
        } else if (reply.value()) {
            m_trial.start();
        } else {
            qCInfo(lcMaterial) << "KWin did not load Krema's effect, unless it was loaded already";
            endTrial();
        }
        decide();
    });
}

void MaterialManager::endTrial()
{
    m_onTrial = false;
    m_trial.stop();
    auto state = trialState();
    state.deleteEntry(s_trialKey);
    state.sync();
}

QString MaterialManager::effectName(const QVersionNumber &kwin)
{
    return u"krema_material_%1_%2_%3"_s.arg(kwin.majorVersion()).arg(kwin.minorVersion()).arg(kwin.microVersion());
}

void MaterialManager::decide()
{
    // The global of an effect that KWin has loaded comes before the answer to a
    // request that is sent now.
    static constexpr wl_callback_listener listener{
        .done =
            [](void *data, wl_callback *callback, uint32_t) {
                wl_callback_destroy(callback);
                auto *manager = static_cast<MaterialManager *>(data);
                // Qt also dispatches Wayland events while it shows a window.
                QMetaObject::invokeMethod(
                    manager,
                    [manager] {
                        if (!std::exchange(manager->m_decided, true)) {
                            qCDebug(lcMaterial) << "The material is drawn by" << int(manager->drawer());
                            Q_EMIT manager->drawerChanged();
                        }
                    },
                    Qt::QueuedConnection);
            },
    };
    auto *display = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()->display();
    wl_callback_add_listener(wl_display_sync(display), &listener, this);
}

krema_material_v1 *MaterialManager::createMaterial(wl_surface *surface) const
{
    return isEffectActive() ? m_extension->get_material(surface) : nullptr;
}

MaterialBackdrop::MaterialBackdrop(QQuickWindow *window)
    : QObject(window)
    , m_window(window)
{
    window->installEventFilter(this);
    connect(window, &QQuickWindow::afterSynchronizing, this, &MaterialBackdrop::publish, Qt::DirectConnection);
    connect(
        window,
        &QQuickWindow::afterRendering,
        this,
        [this] {
            if (m_renderer) {
                m_renderer->finish();
            }
        },
        Qt::DirectConnection);
    connect(
        window,
        &QQuickWindow::frameSwapped,
        this,
        [this] {
            if (m_renderer) {
                m_renderer->release();
            }
        },
        Qt::DirectConnection);
    connect(MaterialManager::instance(), &MaterialManager::drawerChanged, this, [this] {
        if (!MaterialManager::instance()->isEffectActive() && m_material) {
            // The material is gone with the effect, and the next one needs a new object.
            krema_material_v1_destroy(std::exchange(m_material, nullptr));
        }
        Q_EMIT belowChanged();
        requestFrame();
    });
}

MaterialBackdrop::~MaterialBackdrop()
{
    MaterialManager::instance()->forget(this);
    dropMaterial();
}

bool MaterialBackdrop::isBelow() const
{
    return m_ready || MaterialManager::instance()->isEffectActive();
}

void MaterialBackdrop::setEnabled(bool enabled)
{
    MaterialManager::instance()->setWanted(this, enabled);
    if (m_enabled != enabled) {
        m_enabled = enabled;
        // publish() removes the material with the frame that draws the other style.
        m_window->update();
    }
}

void MaterialBackdrop::setPlace(const Place &place)
{
    if (m_place != place) {
        m_place = place;
        requestFrame();
    }
}

void MaterialBackdrop::setPanelItem(QQuickItem *panel)
{
    if (m_panel) {
        disconnect(m_panel, nullptr, this, nullptr);
    }
    m_panel = panel;
    if (!panel) {
        return;
    }
    // Moving or fading an item changes the scene. Its size and radius do not
    // while it draws nothing.
    connect(panel, &QQuickItem::widthChanged, this, &MaterialBackdrop::requestFrame);
    connect(panel, &QQuickItem::heightChanged, this, &MaterialBackdrop::requestFrame);
    QQmlProperty(panel, u"cornerRadius"_s).connectNotifySignal(this, SLOT(updateRadius()));
    updateRadius();
}

void MaterialBackdrop::updateRadius()
{
    m_radius = m_panel->property("cornerRadius").toReal();
    requestFrame();
}

void MaterialBackdrop::setLook(const MaterialLook &look, qreal inset)
{
    if (m_look == look && m_inset == inset) {
        return;
    }
    m_look = look;
    m_inset = inset;
    requestFrame();
}

void MaterialBackdrop::requestFrame()
{
    if (m_enabled) {
        m_window->update();
    }
}

bool MaterialBackdrop::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::PlatformSurface) {
        if (static_cast<QPlatformSurfaceEvent *>(event)->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            dropMaterial();
        } else if (auto *native = m_window->nativeInterface<WaylandWindow>()) {
            // Hiding the window destroys the wl_surface but not the platform window.
            connect(native, &WaylandWindow::surfaceDestroyed, this, &MaterialBackdrop::dropMaterial);
        }
    }
    return QObject::eventFilter(watched, event);
}

void MaterialBackdrop::dropMaterial()
{
    if (m_material) {
        krema_material_v1_destroy(std::exchange(m_material, nullptr));
    }
    m_renderer.reset();
    setNotReady();
}

void MaterialBackdrop::setNotReady()
{
    if (m_ready) {
        m_ready = false;
        // Not at once: publish() comes here in the middle of a frame.
        QMetaObject::invokeMethod(this, &MaterialBackdrop::belowChanged, Qt::QueuedConnection);
    }
}

void MaterialBackdrop::publish()
{
    QRectF rect;
    qreal opacity = 0;
    if (m_enabled && m_panel) {
        rect = m_panel->mapRectToScene(QRectF(QPointF(), m_panel->size())).adjusted(m_inset, m_inset, -m_inset, -m_inset);
        opacity = m_panel->isVisible() ? 1 : 0;
        for (const QQuickItem *item = m_panel; item; item = item->parentItem()) {
            opacity *= item->opacity();
        }
    }
    publishToKWin(rect, opacity);
    publishToRenderer(rect, opacity);
}

void MaterialBackdrop::publishToKWin(const QRectF &rect, qreal opacity)
{
    if (!m_enabled) {
        if (m_material) {
            krema_material_v1_destroy(std::exchange(m_material, nullptr));
        }
        return;
    }
    if (!m_panel) {
        return;
    }
    if (!m_material) {
        const auto *native = m_window->nativeInterface<WaylandWindow>();
        wl_surface *surface = native ? native->surface() : nullptr;
        m_material = surface ? MaterialManager::instance()->createMaterial(surface) : nullptr;
        if (!m_material) {
            return;
        }
        m_sentPanel.reset();
        m_sentMaterial.reset();
    }

    const Panel panel{
        .x = wl_fixed_from_double(rect.x()),
        .y = wl_fixed_from_double(rect.y()),
        .width = wl_fixed_from_double(rect.width()),
        .height = wl_fixed_from_double(rect.height()),
        .radius = wl_fixed_from_double(std::max(0.0, m_radius - m_inset)),
    };
    if (m_sentPanel != panel) {
        m_sentPanel = panel;
        krema_material_v1_set_panel(m_material, panel.x, panel.y, panel.width, panel.height, panel.radius);
    }
    const Material material{.look = m_look, .opacity = wl_fixed_from_double(opacity)};
    if (m_sentMaterial != material) {
        m_sentMaterial = material;
        krema_material_v1_set_corners(m_material, m_look.smoothCorners ? KREMA_MATERIAL_V1_CORNERS_SMOOTH : KREMA_MATERIAL_V1_CORNERS_ROUND);
        if (const auto &acrylic = m_look.acrylic) {
            krema_material_v1_set_acrylic(m_material,
                                          acrylic->tint & RGB_MASK,
                                          wl_fixed_from_double(acrylic->luminosity),
                                          wl_fixed_from_double(acrylic->color),
                                          wl_fixed_from_double(acrylic->blur),
                                          material.opacity);
        } else {
            krema_material_v1_set_liquid_glass(m_material,
                                               m_look.light ? KREMA_MATERIAL_V1_APPEARANCE_LIGHT : KREMA_MATERIAL_V1_APPEARANCE_DARK,
                                               wl_fixed_from_double(m_look.diffusion),
                                               material.opacity);
        }
    }
}

void MaterialBackdrop::publishToRenderer(const QRectF &rect, qreal opacity)
{
    if (!m_enabled || !m_panel || MaterialManager::instance()->drawer() != MaterialManager::Drawer::Krema) {
        if (m_renderer) {
            if (std::exchange(m_replaceRenderer, true)) {
                m_renderer.reset();
                m_replaceRenderer = false;
            } else {
                // Its material goes with this frame, and the renderer with the next.
                m_renderer->setMaterial(std::nullopt);
                QMetaObject::invokeMethod(m_window, &QQuickWindow::update, Qt::QueuedConnection);
            }
        }
        setNotReady();
        return;
    }
    if (std::exchange(m_replaceRenderer, false)) {
        m_renderer.reset();
        setNotReady();
    }

    const QRectF window(QPointF(), m_window->size());
    if (opacity <= 0 || !rect.intersects(window)) {
        if (m_renderer) {
            m_renderer->setMaterial(std::nullopt);
            m_renderer->pause();
        }
        setNotReady();
        return;
    }

    if (!m_renderer) {
        const auto *native = m_window->nativeInterface<WaylandWindow>();
        wl_surface *surface = native ? native->surface() : nullptr;
        if (!surface || !m_window->screen()) {
            return;
        }
        m_renderer = std::make_unique<MaterialRenderer>(surface, [this, id = ++m_rendererId](MaterialRenderer::Event event) {
            QMetaObject::invokeMethod(
                this,
                [this, id, event] {
                    if (m_renderer && id == m_rendererId) {
                        onRendererEvent(event);
                    }
                },
                Qt::QueuedConnection);
        });
        m_area = {};
    }
    placeRenderer(rect);
    m_renderer->resume();
    if (m_ready) {
        m_renderer->setMaterial(MaterialRenderer::Material{
            .dock = QRect(m_place.origin, m_window->size()),
            .surface = m_area.surface,
            .panel = rect,
            .radius = std::max(0.0, m_radius - m_inset),
            .opacity = opacity,
            .look = m_look,
        });
    }
}

void MaterialBackdrop::placeRenderer(const QRectF &rect)
{
    const QRect screen = m_window->screen()->geometry();
    const qreal scale = m_window->devicePixelRatio();
    const QRectF window(QPointF(), m_window->size());
    const QRectF needed = rect.adjusted(-s_overhang, -s_overhang, s_overhang, s_overhang) & window;
    const bool vertical = m_place.edge == Qt::LeftEdge || m_place.edge == Qt::RightEdge;
    const int room = m_place.growth + s_slack;

    if (m_area.place == m_place && m_area.screen == screen && m_area.scale == scale && QRectF(m_area.surface).contains(needed)) {
        // Too large an area only costs memory, and pictures of what nobody sees.
        const qreal length = vertical ? m_area.surface.height() - needed.height() : m_area.surface.width() - needed.width();
        if (length <= 4 * room) {
            return;
        }
    }

    QRectF area = vertical ? needed.adjusted(0, -room, 0, room) : needed.adjusted(-room, 0, room, 0);
    // The whole depth: a panel that slides in is not all there yet.
    const int depth = m_place.depth + s_overhang;
    switch (m_place.edge) {
    case Qt::TopEdge:
        area |= QRectF(area.left(), window.top(), area.width(), depth);
        break;
    case Qt::LeftEdge:
        area |= QRectF(window.left(), area.top(), depth, area.height());
        break;
    case Qt::RightEdge:
        area |= QRectF(window.right() - depth, area.top(), depth, area.height());
        break;
    case Qt::BottomEdge:
        area |= QRectF(area.left(), window.bottom() - depth, area.width(), depth);
        break;
    }
    const int step = wholePixelStep(scale);
    m_area = {.place = m_place, .screen = screen, .scale = scale, .surface = alignedOut(area & window, QPoint(), step)};
    const QRectF reads = QRectF(m_area.surface.translated(m_place.origin)).adjusted(-s_backdropMargin, -s_backdropMargin, s_backdropMargin, s_backdropMargin);
    auto *output = m_window->screen()->nativeInterface<QNativeInterface::QWaylandScreen>()->output();
    m_renderer->setRegion(alignedOut(reads, screen.topLeft(), step) & screen, screen, scale, output);
}

void MaterialBackdrop::onRendererEvent(MaterialRenderer::Event event)
{
    switch (event) {
    case MaterialRenderer::Event::Ready:
        if (!m_ready) {
            // The scene and publish() change over in the same frame.
            m_ready = true;
            Q_EMIT belowChanged();
        }
        break;
    case MaterialRenderer::Event::Lost:
        m_replaceRenderer = true;
        break;
    case MaterialRenderer::Event::Failed:
        MaterialManager::instance()->giveUp();
        break;
    }
    requestFrame();
}

} // namespace krema
