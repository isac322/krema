// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "appmenucontroller.h"

#include "dockview.h"
#include "models/appmenumodel.h"
#include "models/desktopactions.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "platform/keyboardhandoff.h"
#include "platform/waylanddockplatform.h"
#include "utils/popupplacement.h"
#include "windowhider.h"

#include <KIconLoader>
#include <LayerShellQt/Window>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QScreen>
#include <qpa/qplatformwindow.h>
#include <qpa/qwindowsysteminterface.h>

Q_LOGGING_CATEGORY(lcAppMenu, "krema.shell.appmenu", QtInfoMsg)

namespace krema
{

namespace
{
/// The one open menu of all docks.
QPointer<AppMenuController> s_openMenu;
}

AppMenuController::AppMenuController(DockView *dockView, DockActions *actions, DockContextMenu *contextMenu, QObject *parent)
    : QObject(parent)
    , m_dockView(dockView)
    , m_actions(actions)
    , m_contextMenu(contextMenu)
{
    connect(KIconLoader::global(), &KIconLoader::iconChanged, this, &AppMenuController::iconNameChanged);
    // The dock left the screen (Follow Active, output removal): so does its menu.
    connect(m_dockView, &QWindow::visibleChanged, this, [this](bool visible) {
        if (!visible) {
            close();
        }
    });
    connect(m_dockView, &DockView::edgeChanged, this, &AppMenuController::close);
    m_dockView->installEventFilter(this);
    connect(m_contextMenu, &DockContextMenu::launched, this, &AppMenuController::close);

    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, &AppMenuController::hideView);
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

AppMenuController::~AppMenuController() = default;

bool AppMenuController::isOpen() const
{
    return m_open;
}

bool AppMenuController::isRevealed() const
{
    return m_revealed;
}

AppMenuModel *AppMenuController::model() const
{
    return m_model.get();
}

QRect AppMenuController::popupRect() const
{
    return m_popupRect;
}

QString AppMenuController::iconName() const
{
    const QString grid = QStringLiteral("applications-all");
    return QIcon::hasThemeIcon(grid) ? grid : QStringLiteral("start-here-kde");
}

void AppMenuController::toggle(qreal buttonCenter)
{
    if (m_open) {
        close();
    } else {
        openMenu(buttonCenter);
    }
}

void AppMenuController::openMenu(qreal buttonCenter)
{
    m_openTimer.start();
    if (!m_model) {
        m_model = std::make_unique<AppMenuModel>();
    }
    m_model->ensureLoaded();
    qCDebug(lcAppMenu) << "Applications ready after" << m_openTimer.elapsed() << "ms";
    if (!m_view && !createView()) {
        return;
    }
    // A press on this dock takes no focus from another dock's menu.
    closeAny();
    DockContextMenu::cancelAnyPending(); // the global shortcut is no press
    s_openMenu = this;
    m_model->setActive(true);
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
    if (!reopened) {
        placeSurface(buttonCenter);
    }
    Q_EMIT openChanged();
    if (reopened) {
        setInputRegion(QRegion(m_popupRect));
        publishSurfaceState(m_view.get());
        // Another window may have taken the focus meanwhile.
        m_handoff = std::make_unique<KeyboardHandoff>(m_view.get());
        reveal();
        return;
    }
    if (!m_settling) {
        showView();
    }
}

void AppMenuController::showView()
{
    // Animate from the first frame on screen, so that mapping the surface does
    // not eat into the animation.
    connect(m_view.get(),
            &QQuickWindow::frameSwapped,
            this,
            &AppMenuController::reveal,
            static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    m_view->show();
    m_handoff = std::make_unique<KeyboardHandoff>(m_view.get());
}

bool AppMenuController::createView()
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

    view->setSource(QUrl(QStringLiteral("qrc:/qml/AppMenuPopup.qml")));
    if (view->status() == QQuickView::Error) {
        const auto errors = view->errors();
        for (const auto &error : errors) {
            qCCritical(lcAppMenu) << "App menu QML error:" << error.toString();
        }
        return false;
    }
    connect(view.get(), &QWindow::activeChanged, this, &AppMenuController::closeIfFocusLost);
    view->installEventFilter(this);
    m_view = std::move(view);
    m_hider = new WindowHider(m_view.get());
    qCDebug(lcAppMenu) << "Created after" << m_openTimer.elapsed() << "ms";
    return true;
}

void AppMenuController::placeSurface(qreal buttonCenter)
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
    params.anchorCenter = buttonCenter;
    params.dockDepth = m_dockView->panelBarHeight(); // at rest, also while the gap animates
    params.reservedDepth = std::max(0, dockZone);
    params.gap = root->property("dockGap").toInt();
    params.shadow = root->property("shadowExtent").toInt();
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
    // Only the popup takes input; its shadow stays click-through.
    m_view->setMask(QRegion(placement.popupRect));
    if (m_popupRect != placement.popupRect) {
        m_popupRect = placement.popupRect;
        Q_EMIT popupRectChanged();
    }
}

void AppMenuController::reveal()
{
    if (!m_open || m_revealed) {
        return;
    }
    qCDebug(lcAppMenu) << "On screen after" << m_openTimer.elapsed() << "ms";
    m_revealed = true;
    Q_EMIT revealedChanged();
}

void AppMenuController::close()
{
    if (!m_open) {
        return;
    }
    m_open = false;
    m_handoff.reset();
    m_model->setActive(false);
    // From here on nothing may depend on the popup's animation: a closed menu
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

void AppMenuController::closeOnceActive()
{
    m_closeOnceActive = m_open;
    closeIfFocusLost();
}

void AppMenuController::closeAny()
{
    if (s_openMenu) {
        s_openMenu->close();
    }
}

void AppMenuController::hideView()
{
    // Unmapping makes KWin activate the previously active window, which would
    // dismiss a context menu just opened on the dock.
    if (m_contextMenu->isOpen()) {
        m_hideAfterContextMenu = true;
        return;
    }
    m_hider->hide([this]() {
        Q_EMIT hidden();
        if (m_settling) {
            return; // closed again before it was mapped
        }
        // Focus events of this surface may still arrive. A menu opened again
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

void AppMenuController::setKeyboardInteractive(bool interactive)
{
    LayerShellQt::Window::get(m_view.get())
        ->setKeyboardInteractivity(interactive ? LayerShellQt::Window::KeyboardInteractivityExclusive : LayerShellQt::Window::KeyboardInteractivityNone);
}

void AppMenuController::setInputRegion(const QRegion &region)
{
    if (m_view->mask() != region) {
        m_view->setMask(region);
    }
}

void AppMenuController::awaitFocusReturn()
{
    ++m_focusReturns;
    // Queued: the context menu is still on the screen, and its action runs
    // before this returns to the event loop. KWin hands the focus back after.
    QMetaObject::invokeMethod(
        this,
        [this]() {
            afterCompositorCaughtUp(this, [this]() {
                // QtWayland loses this change if Qt has not handled the one before
                // it yet: the menu has the keyboard, but Qt has no focus window, or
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

void AppMenuController::closeIfFocusLost()
{
    if (!m_open || m_settling) {
        return;
    }
    if (m_view->isActive()) {
        m_hadFocus = true;
        if (m_closeOnceActive) {
            // Queued: Qt is still busy moving the focus. A menu opened again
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
    // A click elsewhere activates another window. The menu's own context menu
    // takes the focus too, but only borrows it.
    if (m_hadFocus && !m_contextMenu->isOpen() && m_focusReturns == 0) {
        close();
    }
}

bool AppMenuController::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_dockView) {
        // Escape while the menu opens, but does not have the keyboard yet. Not
        // in the dock's QML: Qt may deliver the key only after the focus has
        // moved on, and then no item of the dock gets it. The dock still sees
        // the key: it cancels a drag.
        if (m_open && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            closeOnceActive();
        }
        return QObject::eventFilter(watched, event);
    }
    // QtWayland sends this along with the Menu key, which is a shortcut of the
    // popup. The search field would open its own menu as well.
    if (event->type() == QEvent::ContextMenu && static_cast<QContextMenuEvent *>(event)->reason() == QContextMenuEvent::Keyboard) {
        return true;
    }
    return QObject::eventFilter(watched, event);
}

bool AppMenuController::mayMissSearch() const
{
    return m_handoff && m_handoff->isSettling() && m_model->searchText().isEmpty();
}

void AppMenuController::launch(int row)
{
    if (!m_open) {
        return;
    }
    const KService::Ptr service = m_model->service(row);
    if (!service) {
        return;
    }
    // Before closing: the activation token is granted to the focused surface.
    launchApplication(service);
    close();
}

void AppMenuController::showContextMenu(int row, qreal x, qreal y)
{
    if (!m_open) {
        return;
    }
    if (const KService::Ptr service = m_model->service(row)) {
        m_contextMenu->showForApplication(service, m_view.get(), m_view->mapToGlobal(QPoint(qRound(x), qRound(y))));
    }
}

} // namespace krema
