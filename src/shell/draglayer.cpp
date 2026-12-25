// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "draglayer.h"

#include "windowhider.h"

#include <LayerShellQt/Window>

#include <QScreen>

#include <algorithm>

namespace krema
{

DragLayer::DragLayer()
    : m_hider(new WindowHider(this))
{
    setColor(Qt::transparent);
    // QtWayland sends an empty input region for WindowTransparentForInput.
    setFlags(Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
    // frameSwapped comes from the render thread.
    connect(this, &QQuickWindow::frameSwapped, this, &DragLayer::painted, Qt::QueuedConnection);
}

void DragLayer::showOver(QWindow *dock, DockPlatform::Edge edge)
{
    auto *dockLayer = LayerShellQt::Window::get(dock);
    auto *layer = LayerShellQt::Window::get(this);
    QScreen *targetScreen = dock->screen();
    if (!dockLayer || !layer || !targetScreen) {
        return;
    }

#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
    layer->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
    layer->setScreen(targetScreen);
#endif
    setScreen(targetScreen);
    // Once the platform window exists, QtWayland pins it to its screen itself.
    if (!handle()) {
        setPosition(targetScreen->geometry().topLeft());
    }
    resize(targetScreen->size());

    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    // A known non-Normal KWin window type (see PreviewController::initialize).
    layer->setScope(QStringLiteral("tooltip"));
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setCloseOnDismissed(false);
    layer->setAnchors(
        {LayerShellQt::Window::AnchorTop, LayerShellQt::Window::AnchorBottom, LayerShellQt::Window::AnchorLeft, LayerShellQt::Window::AnchorRight});

    // End at the same line as the dock surface. A dock that ignores other
    // panels (-1) spans the whole output, and so does this layer. Otherwise
    // KWin places a zone-0 surface inside all reserved space, the dock's own
    // included: a negative margin takes that part back.
    const int dockZone = dockLayer->exclusionZone();
    layer->setExclusiveZone(std::min(dockZone, 0));
    const int ownReserve = std::max(dockZone, 0);
    QMargins margins = dockLayer->margins();
    switch (edge) {
    case DockPlatform::Edge::Top:
        margins.setTop(margins.top() - ownReserve);
        break;
    case DockPlatform::Edge::Bottom:
        margins.setBottom(margins.bottom() - ownReserve);
        break;
    case DockPlatform::Edge::Left:
        margins.setLeft(margins.left() - ownReserve);
        break;
    case DockPlatform::Edge::Right:
        margins.setRight(margins.right() - ownReserve);
        break;
    }
    layer->setMargins(margins);
    m_hider->cancel();

    show();
}

void DragLayer::dismiss()
{
    m_hider->hide();
}

bool DragLayer::isShown() const
{
    return isVisible() && !m_hider->isPending();
}

} // namespace krema
