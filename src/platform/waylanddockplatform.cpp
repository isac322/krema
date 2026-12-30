// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "waylanddockplatform.h"

#include <LayerShellQt/Window>

#include <QGuiApplication>
#include <QHideEvent>
#include <QLoggingCategory>
#include <QPainter>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QQuickWindow>
#include <QRasterWindow>
#include <QRunnable>
#include <QSemaphore>
#include <QThread>
#include <QTimer>
#include <qpa/qplatformnativeinterface.h>
#include <qpa/qplatformwindow.h>
#include <qpa/qwindowsysteminterface.h>

#include <wayland-client.h>

#include <algorithm>
#include <functional>
#include <utility>

Q_LOGGING_CATEGORY(lcWayland, "krema.platform.wayland", QtInfoMsg)

namespace krema
{

namespace
{
/// Transparent 1 px surface: it only has to be mapped for the compositor to
/// place it (and apply its exclusive zone).
class ProbeWindow : public QRasterWindow
{
public:
    ProbeWindow()
    {
        QSurfaceFormat surfaceFormat = format();
        surfaceFormat.setAlphaBufferSize(8);
        setFormat(surfaceFormat);
        // No input at all: QtWayland sends an empty input region for this flag
        // (an empty mask would accept everything).
        setFlags(Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    }

    /// Called when the surface is mapped (first buffer committed) or unmapped.
    std::function<void(bool)> mappedChanged;
    /// Called when the probe is genuinely hidden or its native surface is torn down.
    std::function<void()> surfaceUnmapped;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(QRect(QPoint(0, 0), size()), Qt::transparent);
    }

    void exposeEvent(QExposeEvent *event) override
    {
        // QRasterWindow paints and commits its buffer here, synchronously.
        QRasterWindow::exposeEvent(event);
        if (isExposed() != m_mapped) {
            m_mapped = isExposed();
            if (mappedChanged) {
                mappedChanged(m_mapped);
            }
        }
    }

    void hideEvent(QHideEvent *event) override
    {
        m_mapped = false;
        if (surfaceUnmapped) {
            surfaceUnmapped();
        }
        QRasterWindow::hideEvent(event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::PlatformSurface) {
            const auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
            if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
                m_mapped = false;
                if (surfaceUnmapped) {
                    surfaceUnmapped();
                }
            }
        }
        return QRasterWindow::event(event);
    }

private:
    bool m_mapped = false;
};

/// Commit @p window's pending layer-surface state (exclusive zone) now,
/// without waiting for its next frame. Only for a surface with no buffer swap
/// in progress (see publishSurfaceState). The native surface must already
/// exist; unlike exposure, a native handle is still available during
/// transient configure/unexpose transitions.
void commitMappedSurface(QWindow *window)
{
    auto *nativeInterface = QGuiApplication::platformNativeInterface();
    if (!window || !window->handle() || !nativeInterface) {
        return;
    }
    if (auto *surface = static_cast<wl_surface *>(nativeInterface->nativeResourceForWindow(QByteArrayLiteral("surface"), window))) {
        wl_surface_commit(surface);
    }
}

/// Holds the scene-graph render thread of a Qt Quick window between two frames
/// for the guard's lifetime, so the GUI thread can commit that window's
/// wl_surface without landing inside a buffer swap (see publishSurfaceState).
///
/// The guard posts a render job (QQuickWindow::scheduleRenderJob, NoStage),
/// which runs only while the render thread is not rendering a frame, and
/// keeps that job parked until the guard ends. Nested guards for the same
/// window are no-ops. Use it only for state that must reach the compositor
/// without waiting for a frame; everything else goes through
/// publishSurfaceState.
class RenderPause
{
public:
    explicit RenderPause(QWindow *window)
    {
        auto *quickWindow = qobject_cast<QQuickWindow *>(window);
        // Not exposed: the render loop has finished the in-flight frame and
        // renders nothing more for this window. Raster windows commit on the
        // GUI thread anyway.
        if (!quickWindow || !quickWindow->isExposed() || s_paused.contains(window)) {
            return;
        }
        m_state = std::make_shared<State>();
        quickWindow->scheduleRenderJob(new ParkJob(m_state), QQuickWindow::NoStage);
        // A frame may block in the swap for a while (Qt waits up to 100 ms for
        // a frame callback); a render thread that never parks must not hang
        // the dock.
        if (!m_state->parked.tryAcquire(1, kParkTimeoutMs)) {
            qCWarning(lcWayland) << "Render thread did not pause; publishing surface state with the next frame instead";
            m_safe = false;
            return;
        }
        m_window = window;
        s_paused.append(window);
    }

    ~RenderPause()
    {
        if (m_state) {
            m_state->resume.release();
        }
        if (m_window) {
            s_paused.removeOne(m_window);
        }
    }

    RenderPause(const RenderPause &) = delete;
    RenderPause &operator=(const RenderPause &) = delete;

    /// The GUI thread may commit the window's surface now.
    [[nodiscard]] bool safe() const
    {
        return m_safe;
    }

private:
    static constexpr int kParkTimeoutMs = 1000;

    struct State {
        QSemaphore parked;
        QSemaphore resume;
    };

    class ParkJob : public QRunnable
    {
    public:
        explicit ParkJob(std::shared_ptr<State> state)
            : m_state(std::move(state))
        {
        }

        ~ParkJob() override
        {
            // Qt drops the job without running it when nothing renders the
            // window any more (lost exposure, render thread gone): no swap can
            // be in progress then either.
            if (!m_ran) {
                m_state->parked.release();
            }
        }

        void run() override
        {
            m_ran = true;
            m_state->parked.release();
            // The non-threaded render loop runs jobs synchronously on the GUI
            // thread; there is no other thread to hold.
            if (QThread::currentThread() != QCoreApplication::instance()->thread()) {
                m_state->resume.acquire();
            }
        }

    private:
        std::shared_ptr<State> m_state;
        bool m_ran = false;
    };

    /// Windows paused by an enclosing guard (GUI thread only).
    static inline QList<QWindow *> s_paused;

    std::shared_ptr<State> m_state;
    QWindow *m_window = nullptr;
    bool m_safe = true;
};

/// Commit @p window now if its renderer is paused or idle, else with its next frame.
void commitWithPause(QWindow *window, const RenderPause &pause)
{
    if (pause.safe()) {
        commitMappedSurface(window);
    } else {
        publishSurfaceState(window);
    }
}

LayerShellQt::Window::Anchors edgeAnchor(DockPlatform::Edge edge)
{
    switch (edge) {
    case DockPlatform::Edge::Top:
        return LayerShellQt::Window::AnchorTop;
    case DockPlatform::Edge::Left:
        return LayerShellQt::Window::AnchorLeft;
    case DockPlatform::Edge::Right:
        return LayerShellQt::Window::AnchorRight;
    case DockPlatform::Edge::Bottom:
        break;
    }
    return LayerShellQt::Window::AnchorBottom;
}

/// Anchored to @p edge and stretched between the two beside it.
LayerShellQt::Window::Anchors stretchedAnchors(DockPlatform::Edge edge)
{
    const auto sides = edge == DockPlatform::Edge::Left || edge == DockPlatform::Edge::Right
        ? LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom)
        : LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight);
    return sides | edgeAnchor(edge);
}

/// The probe lies along its edge (2x1 on a horizontal edge, 1x2 on a
/// vertical one), so a report shows which edge it was placed for.
QSize probeSize(DockPlatform::Edge edge)
{
    return edge == DockPlatform::Edge::Left || edge == DockPlatform::Edge::Right ? QSize(1, 2) : QSize(2, 1);
}
} // namespace

void publishSurfaceState(QWindow *window)
{
    if (!window) {
        return;
    }
    if (auto *quickWindow = qobject_cast<QQuickWindow *>(window); quickWindow && quickWindow->isExposed()) {
        // update(), not requestUpdate(): it renders and swaps even when the
        // scene itself has no changes.
        quickWindow->update();
        return;
    }
    commitMappedSurface(window);
}

void commitSurfaceNow(QWindow *window)
{
    const RenderPause pause(window);
    commitWithPause(window, pause);
}

void afterCompositorCaughtUp(QObject *context, std::function<void()> done)
{
    auto *waylandApp = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!waylandApp) {
        QTimer::singleShot(0, context, std::move(done));
        return;
    }
    // QtWayland answers a keyboard focus event with a sync of its own and
    // changes the active window after that, so one round trip is not enough.
    struct Request {
        wl_display *display;
        QPointer<QObject> context;
        std::function<void()> done;
        int roundTrips = 2;
    };
    static constexpr auto sync = [](Request *request, const wl_callback_listener *listener) {
        wl_callback_add_listener(wl_display_sync(request->display), listener, request);
    };
    static const wl_callback_listener listener = {
        .done =
            [](void *data, wl_callback *callback, uint32_t) {
                wl_callback_destroy(callback);
                auto *request = static_cast<Request *>(data);
                if (--request->roundTrips > 0) {
                    sync(request, &listener);
                    return;
                }
                if (request->context) {
                    // Qt has the change of the active window in its own queue by
                    // now. A timer alone can fire before that is processed.
                    QTimer::singleShot(0, request->context, [context = request->context, done = std::move(request->done)]() {
                        QWindowSystemInterface::flushWindowSystemEvents();
                        // A flushed click can change the settings and destroy the dock.
                        if (context) {
                            done();
                        }
                    });
                }
                delete request;
            },
    };
    sync(new Request{waylandApp->display(), context, std::move(done)}, &listener);
}

void restoreLostFocus(QWindow *window)
{
    // QtWayland loses this change if Qt has not handled the one before it yet:
    // the window has the keyboard, but Qt has no focus window, or the closed
    // context menu, which makes isActive() true.
    if (const auto *surface = window->handle(); surface && surface->isActive() && QGuiApplication::focusWindow() != window) {
        QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(window);
    }
}

WaylandDockPlatform::WaylandDockPlatform() = default;

void WaylandDockPlatform::setupWindow(QWindow *window)
{
    m_window = window;
    m_layerWindow = LayerShellQt::Window::get(window);

    if (!m_layerWindow) {
        qCCritical(lcWayland) << "LayerShellQt::Window::get() returned null!";
        return;
    }

    m_layerWindow->setLayer(LayerShellQt::Window::LayerTop);
    // KWin derives a layer surface's window type only from its namespace, and
    // only "dock" maps to a Dock. Any other value makes the dock a normal
    // window, which Show Desktop hides (issue #16).
    m_layerWindow->setScope(QStringLiteral("dock"));
    m_layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    m_layerWindow->setCloseOnDismissed(false);

    applyAnchors();
}

void WaylandDockPlatform::setScreen(QScreen *screen)
{
    m_screen = screen;
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
    // LayerShellQt < 6.6 has no Window::setScreen. With ScreenFromQWindow its
    // get_layer_surface() binds the wl_output of QWindow::screen() when the
    // surface is created on show(), so the Qt screen is the pin.
    if (m_window) {
        m_window->setScreen(screen);
        // Before the platform window exists QtWayland re-derives the screen
        // from the window geometry, so the position must sit on the target
        // output (layer-shell ignores absolute position). Once it exists
        // (LayerShellQt < 6.6 creates it in Window::get()), QtWayland pins a
        // toplevel to its screen origin, and a setPosition() from the stale
        // origin would re-derive the old screen instead.
        if (screen && !m_window->handle()) {
            m_window->setPosition(screen->geometry().topLeft());
        }
    }
    if (m_layerWindow) {
        m_layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
    }
#else
    // The LayerShellQt-level screen is what get_layer_surface() binds to;
    // QWindow::setScreen alone does not pin the surface on QtWayland (the
    // platform window re-derives its screen from the window geometry when it
    // is created). The QWindow screen is still set so Qt-side geometry reads
    // see the right screen.
    if (m_window) {
        m_window->setScreen(screen);
    }
    if (m_layerWindow) {
        m_layerWindow->setScreen(screen);
    }
#endif
}

void WaylandDockPlatform::setEdge(Edge edge)
{
    if (m_edge == edge) {
        return;
    }
    // Keep LayerShellQt's current positive desired size while the compositor
    // replaces the old anchor set. Without this intermediate size, changing
    // orientation can briefly leave both old and new stretch axes unset and
    // KWin can reject a zero-width set_size state/commit.
    if (m_window && m_window->width() > 0 && m_window->height() > 0) {
        setSize(m_window->size());
    }
    m_edge = edge;
    if (m_layerWindow) {
        applyAnchors();
    }
    if (m_lengthProbing) {
        placeLengthProbe();
    }
}

void WaylandDockPlatform::setExclusiveZone(int zone)
{
    m_exclusiveZone = zone;
    applyExclusiveZone();
}

void WaylandDockPlatform::setPanelRelative(bool enabled)
{
    if (m_panelRelative == enabled) {
        return;
    }
    m_panelRelative = enabled;

    if (!enabled) {
        // Hand the reservation back to the dock surface: clear the probe's
        // reservation and commit it while its native surface still exists,
        // even if Qt transiently reports it as unexposed.
        // Both surfaces change in one flush (lesson 21): hold the dock's
        // renderer between frames until the dock has committed its zone.
        const RenderPause pause(m_window);
        m_probeResetting = true;
        if (m_probeLayerWindow) {
            m_probeLayerWindow->setExclusiveZone(0);
            commitMappedSurface(m_probe.get());
        }
        m_probeMapped = false;
        m_probeOwnsReservation = false;
        applyExclusiveZone();
        m_probeLayerWindow = nullptr;
        m_probe.reset();
        m_probeResetting = false;
        return;
    }

    if (!m_window) {
        return;
    }
    auto probe = std::make_unique<ProbeWindow>();
    probe->resize(probeSize(m_edge));
    // The dock surface keeps the reservation until the probe is mapped and
    // placed; then both change in one flush (see applyExclusiveZone).
    probe->mappedChanged = [this](bool mapped) {
        m_probeMapped = mapped;
        if (mapped) {
            // A true expose follows the probe's first committed buffer. Once
            // that happens, exposure loss during an edge/configure transition
            // must not give the dock a chance to reacquire the reservation.
            m_probeOwnsReservation = true;
        }
        applyExclusiveZone();
    };
    probe->surfaceUnmapped = [this] {
        const RenderPause pause(m_window);
        if (!m_probeResetting && m_probeLayerWindow) {
            m_probeLayerWindow->setExclusiveZone(0);
            commitMappedSurface(m_probe.get());
        }
        m_probeMapped = false;
        m_probeOwnsReservation = false;
        if (!m_probeResetting) {
            applyExclusiveZone();
        }
    };
    m_probeLayerWindow = LayerShellQt::Window::get(probe.get());
    if (m_probeLayerWindow) {
        // The Bottom layer is what makes KWin place the probe after every
        // Top-layer panel, i.e. right inside the space they reserve,
        // whichever started first. Anchored to the edge only, it is never
        // stretched along it, so no perpendicular panel moves it.
        m_probeLayerWindow->setLayer(LayerShellQt::Window::LayerBottom);
        // "dock" keeps it a Dock window for KWin: Show Desktop leaves it
        // alone, and the panel watcher only looks at dock windows.
        m_probeLayerWindow->setScope(QStringLiteral("dock"));
        m_probeLayerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        m_probeLayerWindow->setCloseOnDismissed(false);
        m_probeLayerWindow->setAnchors(edgeAnchor(m_edge));
#ifndef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
        m_probeLayerWindow->setDesiredSize(probeSize(m_edge));
#endif
    }
    m_probe = std::move(probe);
    applyExclusiveZone();
    // Follow the dock surface: it is re-created (hide + show) on screen
    // changes and after the output went away, and so is the probe.
    QObject::connect(m_window, &QWindow::visibleChanged, m_probe.get(), [this](bool visible) {
        if (visible) {
            showProbe();
        } else if (m_probe) {
            const RenderPause pause(m_window);
            m_probeResetting = true;
            if (m_probeLayerWindow) {
                m_probeLayerWindow->setExclusiveZone(0);
                commitMappedSurface(m_probe.get());
            }
            m_probe->hide();
            m_probeResetting = false;
            m_probeMapped = false;
            m_probeOwnsReservation = false;
            applyExclusiveZone();
        }
    });
    if (m_window->isVisible()) {
        showProbe();
    }
}

void WaylandDockPlatform::showProbe()
{
    if (!m_probe || !m_window) {
        return;
    }
    // The screen the dock surface is pinned to; QWindow::screen() can still
    // report another one right after creation (see DockView::initialize).
    QScreen *screen = m_screen ? m_screen.data() : m_window->screen();
    // The layer surface binds its output when it is (re)created on show().
    // QtWayland derives the Qt-side screen from the window position until the
    // compositor reports the output, so also place the window on the target
    // screen. (The platform window itself must survive: LayerShellQt set its
    // shell integration when it was created.)
    const RenderPause pause(m_window);
    m_probeResetting = true;
    if (m_probeLayerWindow) {
        m_probeLayerWindow->setExclusiveZone(0);
        commitMappedSurface(m_probe.get());
    }
    m_probe->hide();
    m_probeResetting = false;
    m_probeMapped = false;
    m_probeOwnsReservation = false;
    applyExclusiveZone();
    m_probe->setScreen(screen);
    if (screen) {
        m_probe->setPosition(screen->geometry().topLeft());
    }
    if (m_probeLayerWindow) {
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
        m_probeLayerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
        m_probeLayerWindow->setScreen(screen);
#endif
    }
    m_probe->show();
}

void WaylandDockPlatform::setLengthProbed(bool enabled)
{
    if (enabled == bool(m_lengthProbing) || !m_window) {
        return;
    }
    if (enabled) {
        m_lengthProbing = std::make_unique<QObject>();
        QObject::connect(m_window, &QWindow::visibleChanged, m_lengthProbing.get(), [this] {
            placeLengthProbe();
        });
    } else {
        m_lengthProbing.reset();
    }
    placeLengthProbe();
}

void WaylandDockPlatform::placeLengthProbe()
{
    m_lengthProbe.reset();
    if (!m_lengthProbing || !m_window->isVisible()) {
        return;
    }
    QScreen *screen = m_screen ? m_screen.data() : m_window->screen();
    auto probe = std::make_unique<ProbeWindow>();
    probe->resize(1, 1);
    probe->setScreen(screen);
    if (screen) {
        probe->setPosition(screen->geometry().topLeft());
    }
    auto *layer = LayerShellQt::Window::get(probe.get());
    if (!layer) {
        return;
    }
    // KWin places the surfaces that reserve nothing after all that do.
    layer->setLayer(LayerShellQt::Window::LayerBottom);
    // KWinPanelWatcher only looks at dock windows.
    layer->setScope(QStringLiteral("dock"));
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setCloseOnDismissed(false);
    layer->setAnchors(stretchedAnchors(m_edge));
    layer->setExclusiveZone(0);
#ifndef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
    layer->setDesiredSize(m_edge == Edge::Left || m_edge == Edge::Right ? QSize(1, 0) : QSize(0, 1));
#endif
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
    layer->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
    layer->setScreen(screen);
#endif
    m_lengthProbe = std::move(probe);
    m_lengthProbe->show();
}

void WaylandDockPlatform::setMargin(int margin)
{
    m_margin = margin;
    if (m_layerWindow) {
        QMargins margins;
        switch (m_edge) {
        case Edge::Bottom:
            margins.setBottom(margin);
            break;
        case Edge::Top:
            margins.setTop(margin);
            break;
        case Edge::Left:
            margins.setLeft(margin);
            break;
        case Edge::Right:
            margins.setRight(margin);
            break;
        }
        m_layerWindow->setMargins(margins);
    }
}

void WaylandDockPlatform::setVisibilityMode(VisibilityMode mode)
{
    m_visibilityMode = mode;
    applyExclusiveZone();
}

void WaylandDockPlatform::applyExclusiveZone()
{
    if (!m_layerWindow) {
        return;
    }

    // Commits below must reach KWin in one flush and before the dock's next
    // frame; the dock's renderer stays between frames meanwhile.
    const RenderPause pause(m_window);
    const bool reserve = m_visibilityMode == VisibilityMode::AlwaysVisible;
    const int probeZone = reserve ? std::max(m_exclusiveZone, 0) : 0;
    if (m_panelRelative && (m_probeMapped || m_probeOwnsReservation) && m_probeLayerWindow) {
        // The dock stays at the screen edge and draws its offset from the
        // panels itself; the probe sits right past their reserved space and
        // carries the dock's reservation from there. Both surfaces commit
        // together so KWin re-arranges once (see setPanelRelative). Keep this
        // owner branch active across transient exposure loss during re-anchor.
        m_probeLayerWindow->setExclusiveZone(probeZone);
        m_layerWindow->setExclusiveZone(-1);
        commitMappedSurface(m_probe.get());
        if (m_window && m_window->isExposed()) {
            commitWithPause(m_window, pause);
        }
        return;
    }

    if (m_panelRelative && m_probeLayerWindow) {
        // The probe maps with its reservation. A dock surface that is not
        // mapped yet (startup, re-creation) never reserves; a mapped one (the
        // setting was just switched) keeps its reservation until the probe
        // maps and takes it over in the same flush.
        m_probeLayerWindow->setExclusiveZone(probeZone);
        if (!m_window || !m_window->isExposed()) {
            m_layerWindow->setExclusiveZone(-1);
            return;
        }
    }

    if (reserve) {
        // Reserve the panel thickness at the anchored edge (the surface is
        // anchored to that edge and both perpendicular ones, so the compositor
        // applies the zone there) so maximized windows end above the dock.
        m_layerWindow->setExclusiveZone(std::max(m_exclusiveZone, 0));
    } else {
        // AutoHide / DodgeWindows: ignore other surfaces' exclusive zones and
        // stay at the real screen edge.
        m_layerWindow->setExclusiveZone(-1);
    }
    commitWithPause(m_window, pause);
}

void WaylandDockPlatform::setSize(const QSize &size)
{
#ifdef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
    // LayerShellQt < 6.4 derives the layer-surface set_size from the QWindow
    // geometry (zeroing anchor-constrained axes itself), so size the window.
    // A 0 here means "stretch" for the layer surface, not a 0 px window: keep
    // the window's current extent on that axis. A 0 px wide window is never
    // rendered again, so the new size would never be committed.
    if (m_window) {
        m_window->resize(size.width() > 0 ? size.width() : m_window->width(), size.height() > 0 ? size.height() : m_window->height());
    }
#else
    if (m_layerWindow) {
        m_layerWindow->setDesiredSize(size);
    }
#endif
}

void WaylandDockPlatform::setInputRegion(const QRegion &region)
{
    if (m_window && m_window->mask() != region) {
        m_window->setMask(region);
        publishSurfaceState(m_window);
    }
}

DockPlatform::Edge WaylandDockPlatform::edge() const
{
    return m_edge;
}

void WaylandDockPlatform::setKeyboardInteractivity(bool enabled)
{
    if (!m_layerWindow) {
        return;
    }
    m_layerWindow->setKeyboardInteractivity(enabled ? LayerShellQt::Window::KeyboardInteractivityExclusive : LayerShellQt::Window::KeyboardInteractivityNone);
}

void WaylandDockPlatform::applyAnchors()
{
    if (!m_layerWindow) {
        return;
    }

    m_layerWindow->setAnchors(stretchedAnchors(m_edge));

    // Reapply margin after anchor change
    setMargin(m_margin);

    if (m_probeLayerWindow) {
        // Its orientation tells the panel watcher which edge it measures.
        m_probeLayerWindow->setAnchors(edgeAnchor(m_edge));
        m_probe->resize(probeSize(m_edge));
#ifndef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
        m_probeLayerWindow->setDesiredSize(probeSize(m_edge));
#endif
        static_cast<QPaintDeviceWindow *>(m_probe.get())->update();
    }
}

} // namespace krema
