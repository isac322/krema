// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dragoverlaycontroller.h"

#include "dockview.h"
#include "platform/dockplatform.h"

#include <LayerShellQt/Window>

#include <QLoggingCategory>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include <QScreen>

Q_LOGGING_CATEGORY(lcDragOverlay, "krema.shell.dragoverlay")

namespace krema
{

DragOverlayController::DragOverlayController(DockView *dockView, QObject *parent)
    : QObject(parent)
    , m_dockView(dockView)
{
}

DragOverlayController::~DragOverlayController() = default;

bool DragOverlayController::isActive() const
{
    return m_active;
}

QString DragOverlayController::iconName() const
{
    return m_iconName;
}

QStringList DragOverlayController::stackIcons() const
{
    return m_stackIcons;
}

qreal DragOverlayController::iconSize() const
{
    return m_iconSize;
}

qreal DragOverlayController::posX() const
{
    return m_x;
}

qreal DragOverlayController::posY() const
{
    return m_y;
}

bool DragOverlayController::isRemoving() const
{
    return m_removing;
}

void DragOverlayController::setRemoving(bool removing)
{
    if (m_removing == removing) {
        return;
    }
    m_removing = removing;
    Q_EMIT removingChanged();
}

void DragOverlayController::ensureView()
{
    if (m_view || !m_dockView) {
        return;
    }
    // Share the dock's engine for its icon provider and QML types.
    m_view = std::make_unique<QQuickView>(m_dockView->engine(), nullptr);
    m_view->setColor(Qt::transparent);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);
    // Never takes input: the pointer stays with the dock (and the windows below).
    m_view->setFlag(Qt::WindowTransparentForInput);
    if (auto *layerWindow = LayerShellQt::Window::get(m_view.get())) {
        if (auto *screen = m_dockView->screen()) {
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
            layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
            layerWindow->setScreen(screen);
#endif
            m_view->setScreen(screen);
        }
        layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
        // Part of the dock: KWin does not fade it in and out.
        layerWindow->setScope(QStringLiteral("dock"));
        layerWindow->setExclusiveZone(-1);
        layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        LayerShellQt::Window::Anchors anchors;
        anchors.setFlag(LayerShellQt::Window::AnchorTop);
        anchors.setFlag(LayerShellQt::Window::AnchorBottom);
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        anchors.setFlag(LayerShellQt::Window::AnchorRight);
        layerWindow->setAnchors(anchors);
        layerWindow->setCloseOnDismissed(false);
    }
    m_view->rootContext()->setContextProperty(QStringLiteral("DockDragOverlay"), this);
    m_view->setSource(QUrl(QStringLiteral("qrc:/qml/DragOverlay.qml")));
    if (m_view->status() == QQuickView::Error) {
        const auto errors = m_view->errors();
        for (const auto &error : errors) {
            qCCritical(lcDragOverlay) << "Drag overlay QML error:" << error.toString();
        }
    }
}

void DragOverlayController::syncScreen()
{
    if (!m_view || !m_dockView) {
        return;
    }
    QScreen *screen = m_dockView->screen();
    if (!screen || m_view->screen() == screen) {
        return;
    }
    if (auto *layerWindow = LayerShellQt::Window::get(m_view.get())) {
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
        layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
        layerWindow->setScreen(screen);
#endif
    }
    m_view->setScreen(screen);
}

void DragOverlayController::begin(const QString &iconName, const QStringList &stackIcons, qreal size)
{
    ensureView();
    if (!m_view || !m_view->rootObject()) {
        return;
    }
    syncScreen();
    m_iconName = iconName;
    m_stackIcons = stackIcons;
    m_iconSize = size;
    m_removing = false;
    m_active = true;
    m_view->show();
    Q_EMIT iconSizeChanged();
    Q_EMIT removingChanged();
    Q_EMIT activeChanged();
}

void DragOverlayController::moveTo(qreal dockX, qreal dockY)
{
    if (!m_dockView) {
        return;
    }
    // The dock window is anchored to its screen edge: measure from there
    // (QtWayland does not know where a layer surface sits on the screen).
    const QSize screenSize = m_dockView->screen() ? m_dockView->screen()->geometry().size() : m_dockView->size();
    qreal x = dockX;
    qreal y = dockY;
    switch (m_dockView->platform()->edge()) {
    case DockPlatform::Edge::Bottom:
        y = screenSize.height() - (m_dockView->height() - dockY);
        break;
    case DockPlatform::Edge::Right:
        x = screenSize.width() - (m_dockView->width() - dockX);
        break;
    case DockPlatform::Edge::Top:
    case DockPlatform::Edge::Left:
        break;
    }
    m_x = x;
    m_y = y;
    Q_EMIT positionChanged();
}

void DragOverlayController::setIconSize(qreal size)
{
    if (qFuzzyCompare(m_iconSize, size)) {
        return;
    }
    m_iconSize = size;
    Q_EMIT iconSizeChanged();
}

void DragOverlayController::end(bool poof)
{
    if (!m_active) {
        return;
    }
    if (poof) {
        Q_EMIT poofRequested();
        return;
    }
    finish();
}

void DragOverlayController::finish()
{
    if (!m_active) {
        return;
    }
    m_active = false;
    m_removing = false;
    if (m_view) {
        m_view->hide();
    }
    Q_EMIT removingChanged();
    Q_EMIT activeChanged();
}

} // namespace krema
