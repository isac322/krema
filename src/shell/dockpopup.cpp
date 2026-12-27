// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockpopup.h"

#include "dockview.h"
#include "models/dockcontextmenu.h"
#include "platform/waylanddockplatform.h"
#include "utils/popupplacement.h"
#include "windowhider.h"

#include <LayerShellQt/Window>

#include <QGuiApplication>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <qpa/qplatformwindow.h>
#include <qpa/qwindowsysteminterface.h>

Q_LOGGING_CATEGORY(lcDockPopup, "krema.shell.popup", QtInfoMsg)

namespace krema
{

namespace
{
/// The one open popup of all docks.
QPointer<DockPopup> s_openPopup;
}

DockPopup::DockPopup(DockView *dockView, DockContextMenu *contextMenu, const QUrl &source, QObject *parent)
    : QObject(parent)
    , m_dockView(dockView)
    , m_contextMenu(contextMenu)
    , m_source(source)
{
    // The dock left the screen (Follow Active, output removal): so does its popup.
    connect(m_dockView, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            close();
        }
    });
    connect(m_dockView, &DockView::edgeChanged, this, &DockPopup::close);
    m_dockView->installEventFilter(this);

    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, &DockPopup::hideView);
    connect(m_contextMenu, &DockContextMenu::openChanged, this, [this]() {
        if (m_contextMenu->isOpen()) {
            if (m_hider && m_hider->isPending()) {
                m_hider->cancel();
                m_hideAfterContextMenu = true;
            }
            return;
        }
        if (m_open) {
            awaitFocusReturn();
        }
        if (m_hideAfterContextMenu) {
            m_hideAfterContextMenu = false;
            hideView();
        }
    });
}

DockPopup::~DockPopup() = default;

void DockPopup::destroyView()
{
    m_view.reset();
}

QQuickView *DockPopup::view() const
{
    return m_view.get();
}

bool DockPopup::isOpen() const
{
    return m_open;
}

bool DockPopup::isRevealed() const
{
    return m_revealed;
}

QRect DockPopup::popupRect() const
{
    return m_popupRect;
}

void DockPopup::openAt(qreal anchorCenter)
{
    m_openTimer.start();
    prepare();
    qCDebug(lcDockPopup) << m_source.fileName() << "content ready after" << m_openTimer.elapsed() << "ms";
    if (!m_view && !createView()) {
        return;
    }

    // A press on this dock takes no focus from another dock's popup.
    closeAny();
    DockContextMenu::cancelAnyPending(); // a global shortcut is no press
    s_openPopup = this;

    m_hideTimer.stop();
    m_hider->cancel();
    m_hideAfterContextMenu = false;
    m_open = true;
    m_closeOnceActive = false;
    const bool reopened = m_view->isVisible(); // still closing
    m_hadFocus = reopened && m_view->isActive();
    if (reopened) {
        // KWin activates a layer surface only when it starts to accept the
        // keyboard. Without a frame since close() KWin has not seen it stop,
        // and the keyboard would stay with the dock or whoever took it.
        commitSurfaceNow(m_view.get());
    }
    setKeyboardInteractive(true);
    const bool moved = !qFuzzyCompare(m_anchorCenter, anchorCenter);
    m_anchorCenter = anchorCenter;
    if (!reopened || moved) {
        placeSurface();
    }
    Q_EMIT openChanged();

    if (reopened) {
        setInputRegion(QRegion(inputRect()));
        publishSurfaceState(m_view.get());
        // Another window may have taken the focus meanwhile.
        keyboardRequested();
        reveal();
        return;
    }
    if (!m_settling) {
        showView();
    }
}

void DockPopup::placeAgain()
{
    if (m_open) {
        placeSurface();
        publishSurfaceState(m_view.get());
    }
}

void DockPopup::setDragging(bool dragging)
{
    if (m_dragging == dragging) {
        return;
    }
    m_dragging = dragging;
    if (dragging) {
        setInputRegion(QRegion(0, 0, 1, 1));
        setKeyboardInteractive(false);
        publishSurfaceState(m_view.get());
    } else if (m_open) {
        close();
    } else {
        hideView();
    }
}

void DockPopup::showView()
{
    // Animate from the first frame on screen, so that mapping the surface does
    // not eat into the animation.
    connect(m_view.get(),
            &QQuickWindow::frameSwapped,
            this,
            &DockPopup::reveal,
            static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    m_view->show();
    keyboardRequested();
}

bool DockPopup::createView()
{
    auto view = std::make_unique<QQuickView>(m_dockView->engine(), nullptr);
    view->setColor(Qt::transparent);
    view->setResizeMode(QQuickView::SizeRootObjectToView);

    auto *layerWindow = LayerShellQt::Window::get(view.get());
    if (!layerWindow) {
        return false;
    }
    layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
    // KWin types a layer surface by its scope; an unknown one is a Normal window.
    layerWindow->setScope(QStringLiteral("utility"));
    layerWindow->setCloseOnDismissed(false);

    view->setSource(m_source);
    if (view->status() == QQuickView::Error) {
        const auto errors = view->errors();
        for (const auto &error : errors) {
            qCCritical(lcDockPopup) << "Popup QML error:" << error.toString();
        }
        return false;
    }
    connect(view.get(), &QWindow::activeChanged, this, &DockPopup::closeIfFocusLost);
    view->installEventFilter(this);
    m_view = std::move(view);
    m_hider = new WindowHider(m_view.get());
    qCDebug(lcDockPopup) << m_source.fileName() << "created after" << m_openTimer.elapsed() << "ms";
    return true;
}

void DockPopup::placeSurface()
{
    auto *layerWindow = LayerShellQt::Window::get(m_view.get());
    const auto *dockLayer = LayerShellQt::Window::get(m_dockView);
    QScreen *screen = m_dockView->screen();
    if (!layerWindow || !dockLayer || !screen) {
        return;
    }

    // Pin the surface to the dock's output (see PreviewController::initialize()).
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
    layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
    layerWindow->setScreen(screen);
#endif
    m_view->setScreen(screen);
    if (!m_view->handle()) {
        m_view->setPosition(screen->geometry().topLeft());
    }

    // Take part in the dock's own arrangement: ignore other panels' space when
    // it does, else start past them and past the space the dock itself reserves.
    const int dockZone = dockLayer->exclusionZone();
    layerWindow->setExclusiveZone(dockZone < 0 ? -1 : 0);

    const QObject *root = m_view->rootObject();
    PopupPlacementParams params;
    params.edge = m_dockView->edge();
    params.outputSize = screen->geometry().size();
    params.dockLength = m_dockView->isVertical() ? m_dockView->height() : m_dockView->width();
    params.anchorCenter = m_anchorCenter;
    params.dockDepth = m_dockView->panelBarHeight(); // at rest, also while the gap animates
    params.reservedDepth = std::max(0, dockZone);
    params.gap = root->property("dockGap").toInt();
    params.shadow = root->property("shadowExtent").toInt();
    params.preferredSize = params.outputSize;
    setRoom(placePopup(params).popupRect.size());
    params.preferredSize = QSize(root->property("preferredWidth").toInt(), root->property("preferredHeight").toInt());
    const PopupPlacement placement = placePopup(params);

    LayerShellQt::Window::Anchors anchors;
    switch (static_cast<DockPlatform::Edge>(params.edge)) {
    case DockPlatform::Edge::Top:
        anchors = {LayerShellQt::Window::AnchorTop, LayerShellQt::Window::AnchorLeft};
        break;
    case DockPlatform::Edge::Bottom:
        anchors = {LayerShellQt::Window::AnchorBottom, LayerShellQt::Window::AnchorLeft};
        break;
    case DockPlatform::Edge::Left:
        anchors = {LayerShellQt::Window::AnchorLeft, LayerShellQt::Window::AnchorTop};
        break;
    case DockPlatform::Edge::Right:
        anchors = {LayerShellQt::Window::AnchorRight, LayerShellQt::Window::AnchorTop};
        break;
    }
    layerWindow->setAnchors(anchors);
    layerWindow->setMargins(placement.margins);
    m_view->resize(placement.surfaceSize);
#ifndef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
    layerWindow->setDesiredSize(placement.surfaceSize);
#endif
    if (m_popupRect != placement.popupRect) {
        m_popupRect = placement.popupRect;
        Q_EMIT popupRectChanged();
    }
    // Only the popup takes input; its shadow stays click-through.
    setInputRegion(m_dragging ? QRegion(0, 0, 1, 1) : QRegion(inputRect()));
}

void DockPopup::reveal()
{
    if (!m_open || m_revealed) {
        return;
    }
    qCDebug(lcDockPopup) << "On screen after" << m_openTimer.elapsed() << "ms";
    m_revealed = true;
    Q_EMIT revealedChanged();
}

void DockPopup::close()
{
    if (!m_open) {
        return;
    }
    m_open = false;
    closing();
    // From here on nothing may depend on the popup's animation: a closed popup
    // that kept its input would lock the user out of the desktop.
    // Not an empty region, which would accept all input.
    setInputRegion(QRegion(0, 0, 1, 1));
    setKeyboardInteractive(false);
    publishSurfaceState(m_view.get());
    const bool wasRevealed = m_revealed;
    if (m_revealed) {
        m_revealed = false;
        Q_EMIT revealedChanged();
    }
    Q_EMIT openChanged();
    m_hideTimer.start(wasRevealed ? m_view->rootObject()->property("closeDuration").toInt() : 0);
}

void DockPopup::closeOnceActive()
{
    m_closeOnceActive = m_open;
    closeIfFocusLost();
}

void DockPopup::closeAny()
{
    if (s_openPopup) {
        s_openPopup->close();
    }
}

void DockPopup::hideView()
{
    // Unmapping makes KWin activate the previously active window, which would
    // dismiss a context menu just opened on the dock.
    if (m_contextMenu->isOpen()) {
        m_hideAfterContextMenu = true;
        return;
    }
    if (m_dragging) {
        return; // setDragging() calls again
    }
    m_hider->hide([this]() {
        Q_EMIT hidden();
        if (m_settling) {
            return; // closed again before it was mapped
        }
        // Focus events of this surface may still arrive. A popup opened again
        // meanwhile would take them for a click elsewhere.
        m_settling = true;
        afterCompositorCaughtUp(this, [this]() {
            m_settling = false;
            if (m_open) {
                showView();
            }
        });
    });
}

void DockPopup::setKeyboardInteractive(bool interactive)
{
    LayerShellQt::Window::get(m_view.get())
        ->setKeyboardInteractivity(interactive ? LayerShellQt::Window::KeyboardInteractivityExclusive : LayerShellQt::Window::KeyboardInteractivityNone);
}

void DockPopup::setInputRegion(const QRegion &region)
{
    if (m_view->mask() != region) {
        m_view->setMask(region);
    }
}

void DockPopup::awaitFocusReturn()
{
    ++m_focusReturns;
    // Queued: the context menu is still on the screen, and its action runs
    // before this returns to the event loop. KWin hands the focus back after.
    QMetaObject::invokeMethod(
        this,
        [this]() {
            afterCompositorCaughtUp(this, [this]() {
                // QtWayland loses this change if Qt has not handled the one before
                // it yet: the popup has the keyboard, but Qt has no focus window, or
                // the closed context menu, which makes isActive() true.
                if (const auto *surface = m_view->handle(); surface && surface->isActive() && QGuiApplication::focusWindow() != m_view.get()) {
                    QWindowSystemInterface::handleFocusWindowChanged<QWindowSystemInterface::SynchronousDelivery>(m_view.get());
                }
                --m_focusReturns;
                closeIfFocusLost();
            });
        },
        Qt::QueuedConnection);
}

void DockPopup::closeIfFocusLost()
{
    if (!m_open || m_settling || m_dragging) {
        return;
    }
    if (m_view->isActive()) {
        m_hadFocus = true;
        if (m_closeOnceActive) {
            // Queued: Qt is still busy moving the focus. A popup opened again
            // meanwhile has reset the request.
            QMetaObject::invokeMethod(
                this,
                [this]() {
                    if (m_closeOnceActive) {
                        close();
                    }
                },
                Qt::QueuedConnection);
        }
        return;
    }
    // A click elsewhere activates another window. A context menu
    // takes the focus too, but only borrows it.
    if (m_hadFocus && !m_contextMenu->isOpen() && m_focusReturns == 0) {
        close();
    }
}

bool DockPopup::eventFilter(QObject *watched, QEvent *event)
{
    // Escape while the popup opens, but does not have the keyboard yet. Not
    // in the dock's QML: Qt may deliver the key only after the focus has moved
    // on, and then no item of the dock gets it. The dock still sees the key: it
    // cancels a drag.
    if (watched == m_dockView && m_open && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        closeOnceActive();
    }
    return QObject::eventFilter(watched, event);
}

} // namespace krema
