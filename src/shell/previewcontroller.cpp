// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "previewcontroller.h"

#include "dockview.h"
#include "dockvisibilitycontroller.h"
#include "krema.h"
#include "models/backgroundapps.h"
#include "models/dockmodel.h"
#include "models/taskbackend.h"
#include "platform/waylanddockplatform.h"
#include "style/backgroundstyle.h"
#include "utils/inputregion.h"

#include <KWindowEffects>
#include <LayerShellQt/Window>

#include <cmath>

#include <QAbstractItemModel>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QQuickView>
#include <QScreen>

Q_LOGGING_CATEGORY(lcPreview, "krema.shell.preview", QtInfoMsg)

namespace krema
{

namespace
{
/// The reach of PreviewShadow.qml.
constexpr int kShadowRoom = 20;
}

PreviewController::PreviewController(DockModel *model, DockView *dockView, KremaSettings *settings, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_dockView(dockView)
    , m_settings(settings)
    , m_media(new MediaSession(model->media(), this))
{
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(200);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        qCDebug(lcPreview) << "Hide timer fired, previewHovered:" << m_previewHovered;
        if (!m_previewHovered) {
            doHide();
        }
    });
}

PreviewController::~PreviewController() = default;

void PreviewController::initialize()
{
    // Share the dock's QQmlEngine so QML types are available.
    // m_previewView is a std::unique_ptr so the preview surface is destroyed
    // with this controller (DockShell owns it) instead of leaking on the old
    // output across a topology change.
    m_previewView = std::make_unique<QQuickView>(m_dockView->engine(), nullptr);
    m_previewView->setColor(Qt::transparent);
    m_previewView->setResizeMode(QQuickView::SizeRootObjectToView);

    // Layer-shell configuration: overlay above the dock
    auto *layerWindow = LayerShellQt::Window::get(m_previewView.get());
    if (layerWindow) {
        // Pin the preview surface to the dock's output. QWindow::setScreen
        // alone does not pin a layer surface on QtWayland: the platform window
        // re-derives its screen from the window geometry at creation, so the
        // position must also land on the target output (layer-shell ignores
        // absolute position). The LayerShellQt-level screen is what
        // get_layer_surface() binds to.
        if (auto *screen = m_dockView->screen()) {
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
            // LayerShellQt < 6.6: get_layer_surface() binds QWindow::screen()
            // (ScreenFromQWindow), so the Qt-side screen below is the pin.
            layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
            layerWindow->setScreen(screen);
#endif
            m_previewView->setScreen(screen);
            // Only before the platform window exists: LayerShellQt < 6.6
            // already created it in Window::get(), and QtWayland then pins a
            // toplevel to its screen origin, so a setPosition() from the stale
            // origin would re-derive the old screen.
            if (!m_previewView->handle()) {
                m_previewView->setPosition(screen->geometry().topLeft());
            }
        } else {
            qCWarning(lcPreview) << "Dock view has no screen; preview surface not pinned";
        }
        layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
        // KWin types a layer surface only from its scope (layershellv1window.cpp
        // scopeToType); an unknown name such as "krema-preview" becomes a Normal
        // window. This surface stays mapped, so as a Normal window it would
        // permanently top Slide Back's usable-window list (normal || dialog) and
        // the effect would never fire. Plasma's own task-manager previews are
        // tooltips too.
        layerWindow->setScope(QStringLiteral("tooltip"));
        layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layerWindow->setExclusiveZone(0);
        layerWindow->setCloseOnDismissed(false);
    }

    // Configure anchors/margins/size for the current edge
    applyEdgeLayout();

    // The popup also calls followItem() from its own handlers, which run first.
    auto *items = m_model->items();
    connect(items, &QAbstractItemModel::rowsInserted, this, &PreviewController::followItem);
    connect(items, &QAbstractItemModel::rowsRemoved, this, &PreviewController::followItem);
    connect(items, &QAbstractItemModel::rowsMoved, this, &PreviewController::followItem);
    connect(items, &QAbstractItemModel::layoutChanged, this, &PreviewController::followItem);
    connect(items, &QAbstractItemModel::modelReset, this, &PreviewController::followItem);

    // Load the preview QML
    m_previewView->setSource(QUrl(QStringLiteral("qrc:/qml/PreviewPopup.qml")));

    if (m_previewView->status() == QQuickView::Error) {
        const auto errs = m_previewView->errors();
        for (const auto &err : errs) {
            qCCritical(lcPreview) << "Preview QML error:" << err.toString();
        }
    }

    // Block all meaningful input with a 1x1 region in the top-left corner.
    // IMPORTANT: QRegion() / QRegion(0,0,0,0) is empty → clears mask → accepts ALL input!
    const QRegion hiddenInputRegion(0, 0, 1, 1);
    m_previewView->setMask(hiddenInputRegion);
    m_inputRegion = hiddenInputRegion;

    // The compositor can change the native size after a layer-shell configure.
    // Bottom/right popup placement depends on that size even when its content
    // dimensions stay fixed.
    connect(m_previewView.get(), &QWindow::widthChanged, this, &PreviewController::refreshPopupGeometry);
    connect(m_previewView.get(), &QWindow::heightChanged, this, &PreviewController::refreshPopupGeometry);

    connect(m_dockView, &DockView::backgroundStyleTypeChanged, this, &PreviewController::updateFrost);

    // Pre-show the surface so compositor has it mapped and ready for input routing.
    // The 1x1 mask above prevents it from intercepting any meaningful input.
    m_previewView->show();

    qCDebug(lcPreview) << "Preview controller initialized (surface pre-shown)";
}

bool PreviewController::isVisible() const
{
    return m_visible;
}

int PreviewController::parentIndex() const
{
    return m_parentIndex;
}

QModelIndex PreviewController::rootModelIndex() const
{
    if (m_parentIndex < 0) {
        return {};
    }
    return m_model->taskModelIndex(m_parentIndex);
}

bool PreviewController::isGrouped() const
{
    if (m_parentIndex < 0) {
        return false;
    }
    return m_model->childCount(m_parentIndex) > 1;
}

QVariantList PreviewController::windowIds() const
{
    if (m_parentIndex < 0) {
        return {};
    }
    return m_model->windowIds(m_parentIndex);
}

QString PreviewController::appName() const
{
    if (m_parentIndex < 0) {
        return {};
    }
    return m_model->appName(m_parentIndex);
}

qreal PreviewController::itemCenter() const
{
    return m_itemPos + m_itemExtent / 2.0;
}

qreal PreviewController::lift() const
{
    return m_lift;
}

qreal PreviewController::contentX() const
{
    return m_contentX;
}

qreal PreviewController::contentY() const
{
    return m_contentY;
}

qreal PreviewController::contentWidth() const
{
    return m_contentWidth;
}

qreal PreviewController::contentHeight() const
{
    return m_contentHeight;
}

qreal PreviewController::maxContentLength() const
{
    return m_maxContentLength;
}

qreal PreviewController::maxContentDepth() const
{
    return m_maxContentDepth;
}

qreal PreviewController::popupDistance() const
{
    return m_popupDistance;
}

void PreviewController::showPreview(int index, qreal itemGlobalPos, qreal itemExtent)
{
    if (m_held) {
        // The preview is an Overlay surface and would cover the context menu.
        qCDebug(lcPreview) << "showPreview ignored: held by context menu";
        return;
    }

    m_hideTimer.stop();
    m_occupied = {};

    const bool indexChanged = (m_parentIndex != index);
    m_parentIndex = index;
    setItemGeometry(itemGlobalPos, itemExtent);
    m_windowIds = m_model->windowIds(index);
    m_launcher = m_model->launcherUrl(index);
    m_media->setItem(m_windowIds, m_launcher);
    m_model->backgroundApps()->hold(this, m_launcher);

    // The output may have changed its mode since the last preview.
    applyEdgeLayout();
    recalcContentPosition();

    if (indexChanged) {
        Q_EMIT parentIndexChanged();
    }
    Q_EMIT positionChanged();

    doShow();
}

void PreviewController::setItemGeometry(qreal globalPos, qreal extent)
{
    // globalPos comes from QML mapToGlobal(); on outputs whose origin is
    // not (0,0) it includes the dock window's position on the virtual desktop.
    // recalcContentPosition() works in surface-local coordinates (clamped to
    // the preview surface size), so undo the window offset here.
    const auto dockEdge = m_dockView->platform()->edge();
    const bool dockVertical = (dockEdge == DockPlatform::Edge::Left || dockEdge == DockPlatform::Edge::Right);
    m_itemPos = globalPos - (dockVertical ? m_dockView->y() : m_dockView->x());
    m_itemExtent = extent;
}

bool PreviewController::movePreview(qreal itemGlobalPos, qreal itemExtent)
{
    if (!m_visible || m_previewHovered) {
        return false;
    }
    setItemGeometry(itemGlobalPos, itemExtent);
    refreshPopupGeometry();
    return true;
}

void PreviewController::followItem()
{
    if (!m_visible) {
        return;
    }
    const int row = m_model->findItem(m_windowIds, m_windowIds.isEmpty() ? m_launcher : QUrl());
    if (row < 0) {
        hidePreview();
        return;
    }
    m_windowIds = m_model->windowIds(row);
    m_media->updateItem(m_windowIds, m_launcher);
    if (row != m_parentIndex) {
        m_parentIndex = row;
        Q_EMIT parentIndexChanged();
    }
}

void PreviewController::hidePreview()
{
    m_hideTimer.stop();
    doHide();
}
void PreviewController::hidePreviewDelayed()
{
    if (!m_visible || m_held) {
        return;
    }
    qCDebug(lcPreview) << "hidePreviewDelayed: starting" << m_hideTimer.interval() << "ms timer";
    m_hideTimer.start();
}

void PreviewController::cancelHide()
{
    m_hideTimer.stop();
}

void PreviewController::setPreviewHovered(bool hovered)
{
    qCDebug(lcPreview) << "setPreviewHovered:" << hovered;
    m_previewHovered = hovered;
    if (hovered) {
        m_hideTimer.stop();
    } else {
        if (m_visible && !m_held) {
            m_hideTimer.start();
        }
        if (!m_occupied.isNull()) {
            m_occupied = {};
            updateInputRegion();
        }
    }
}

void PreviewController::setHeld(bool held)
{
    if (m_held == held) {
        return;
    }
    m_held = held;
    qCDebug(lcPreview) << "setHeld:" << held;
    if (held) {
        hidePreview();
    }
}

bool PreviewController::isVertical() const
{
    const auto edge = m_dockView->platform()->edge();
    return edge == DockPlatform::Edge::Left || edge == DockPlatform::Edge::Right;
}

void PreviewController::setContentSize(qreal width, qreal height, const QPointF &pointer)
{
    const bool vertical = isVertical();
    const qreal oldLength = vertical ? m_contentHeight : m_contentWidth;
    const qreal oldDepth = vertical ? m_contentWidth : m_contentHeight;
    const QRectF covered(vertical ? m_contentY : m_contentX, 0, oldLength, m_lift + oldDepth);

    bool changed = false;
    if (!qFuzzyCompare(m_contentWidth, width)) {
        m_contentWidth = width;
        changed = true;
    }
    if (!qFuzzyCompare(m_contentHeight, height)) {
        m_contentHeight = height;
        changed = true;
    }
    if (changed) {
        if (m_visible && m_previewHovered) {
            m_occupied = m_occupied.united(covered);
            // The windows behind a closed one move up to the pointer. Behind
            // the last one there are none: the ones before it do.
            const qreal length = vertical ? height : width;
            if ((vertical ? pointer.y() : pointer.x()) > covered.x() + length) {
                (vertical ? m_contentY : m_contentX) += oldLength - length;
            }
            // The same away from the dock, where the popup leaves its place
            // only for a list or if the pointer would be off it.
            const qreal depth = vertical ? width : height;
            const auto edge = m_dockView->platform()->edge();
            const bool startsAtDock = edge == DockPlatform::Edge::Top || edge == DockPlatform::Edge::Left;
            const qreal across = (vertical ? pointer.x() : pointer.y()) - kShadowRoom;
            const qreal distance = startsAtDock ? across : (vertical ? m_previewView->width() : m_previewView->height()) - 2 * kShadowRoom - across;
            const qreal lifted = m_lift + oldDepth - depth;
            if (distance > m_lift + depth || (m_listed && !startsAtDock && distance >= lifted)) {
                m_lift = lifted;
            }
            // One that grows again needs the room for itself.
            m_lift = std::max(0.0, std::min(m_lift, m_maxContentDepth - depth));
        }

        // The popup reports its laid-out extent after QML completes the
        // thumbnail row. Resize the native surface before recalculating the
        // popup position and publishing the corresponding input region.
        applyEdgeLayout();

        // Recalculate position to stay centered on the icon, also for a popup
        // that is about to open.
        if (m_parentIndex >= 0) {
            recalcContentPosition();
            Q_EMIT positionChanged();
        }
        Q_EMIT contentSizeChanged();

        // Update input region to match new content size
        if (m_visible) {
            updateInputRegion();
        }
    }
}

void PreviewController::doShow()
{
    if (!m_previewView) {
        return;
    }

    // Reapply edge layout (margins may change with icon size / zoom)
    applyEdgeLayout();

    if (!m_visible) {
        m_visible = true;
        // Surface is always pre-shown — no need to call show().
        // Just update the input region to accept events in the popup area.

        // Lock dock visibility while preview is open
        if (m_dockView->visibilityController()) {
            m_dockView->visibilityController()->setInteracting(true);
        }

        Q_EMIT visibleChanged(true);
    }

    updateInputRegion();
}

void PreviewController::doHide()
{
    if (!m_visible) {
        return;
    }

    m_visible = false;
    m_previewHovered = false;
    m_occupied = {};
    m_parentIndex = -1;

    // End preview keyboard nav if active
    if (m_previewKeyboardActive) {
        m_previewKeyboardActive = false;
        m_focusedThumbnailIndex = -1;
        Q_EMIT previewKeyboardActiveChanged();
        Q_EMIT focusedThumbnailIndexChanged();
    }

    // Block input on the preview surface (keep it mapped for fast re-show)
    updateInputRegion();

    // Release dock visibility lock
    if (m_dockView->visibilityController()) {
        m_dockView->visibilityController()->setInteracting(false);
    }

    Q_EMIT visibleChanged(false);
    Q_EMIT parentIndexChanged();
    m_windowIds.clear();
    m_launcher.clear();
    m_media->setItem({}, {});
    m_model->backgroundApps()->hold(this, {});
}

// --- Preview keyboard navigation (driven from dock surface) ---

bool PreviewController::isPreviewKeyboardActive() const
{
    return m_previewKeyboardActive;
}

int PreviewController::focusedThumbnailIndex() const
{
    return m_focusedThumbnailIndex;
}

void PreviewController::startPreviewKeyboardNav()
{
    if (!m_visible || m_parentIndex < 0) {
        return;
    }
    m_previewKeyboardActive = true;
    m_focusedThumbnailIndex = 0;
    Q_EMIT previewKeyboardActiveChanged();
    Q_EMIT focusedThumbnailIndexChanged();
}

void PreviewController::endPreviewKeyboardNav()
{
    if (!m_previewKeyboardActive) {
        return;
    }
    m_previewKeyboardActive = false;
    m_focusedThumbnailIndex = -1;
    Q_EMIT previewKeyboardActiveChanged();
    Q_EMIT focusedThumbnailIndexChanged();
}

void PreviewController::navigatePreviewThumbnail(int delta)
{
    if (!m_previewKeyboardActive) {
        return;
    }
    const int count = previewThumbnailCount();
    if (count == 0) {
        return;
    }
    int newIndex = m_focusedThumbnailIndex + delta;
    newIndex = qBound(0, newIndex, count - 1);
    if (newIndex != m_focusedThumbnailIndex) {
        m_focusedThumbnailIndex = newIndex;
        Q_EMIT focusedThumbnailIndexChanged();
    }
}

void PreviewController::activatePreviewThumbnail()
{
    const QModelIndex idx = focusedThumbnailModelIndex();
    if (!idx.isValid()) {
        return;
    }
    m_model->tasks().requestActivate(idx);
    Q_EMIT thumbnailChosen(m_focusedThumbnailIndex);
    hidePreview();
}

void PreviewController::closePreviewThumbnail()
{
    const QModelIndex idx = focusedThumbnailModelIndex();
    if (!idx.isValid()) {
        return;
    }
    m_model->tasks().requestClose(idx);

    // Adjust focus index if needed
    const int count = previewThumbnailCount();
    if (m_focusedThumbnailIndex >= count - 1) {
        m_focusedThumbnailIndex = qMax(0, count - 2);
        Q_EMIT focusedThumbnailIndexChanged();
    }
}

QList<QModelIndex> PreviewController::shownWindows() const
{
    QList<QModelIndex> windows;
    if (m_parentIndex < 0) {
        return windows;
    }
    // The popup leaves out a window as long as KWin has not told its id.
    const auto add = [&windows](const QModelIndex &index) {
        if (!index.data(tasks::roles().WinIdList).toList().value(0).toString().isEmpty()) {
            windows.append(index);
        }
    };
    const int childCount = m_model->childCount(m_parentIndex);
    if (childCount == 0) {
        // A window on its own is the row itself, which may also be a launcher.
        const QModelIndex index = m_model->taskModelIndex(m_parentIndex);
        if (index.data(tasks::roles().IsWindow).toBool()) {
            add(index);
        }
    }
    for (int child = 0; child < childCount; ++child) {
        add(m_model->tasks().makeModelIndex(m_model->taskRow(m_parentIndex), child));
    }
    return windows;
}

int PreviewController::previewThumbnailCount() const
{
    return static_cast<int>(shownWindows().size());
}

QString PreviewController::focusedThumbnailTitle() const
{
    const QModelIndex idx = focusedThumbnailModelIndex();
    if (!idx.isValid()) {
        return {};
    }
    return idx.data(Qt::DisplayRole).toString();
}

bool PreviewController::focusedThumbnailIsActive() const
{
    const QModelIndex idx = focusedThumbnailModelIndex();
    if (!idx.isValid()) {
        return false;
    }
    return idx.data(tasks::roles().IsActive).toBool();
}

bool PreviewController::focusedThumbnailIsMinimized() const
{
    const QModelIndex idx = focusedThumbnailModelIndex();
    if (!idx.isValid()) {
        return false;
    }
    return idx.data(tasks::roles().IsMinimized).toBool();
}

QModelIndex PreviewController::focusedThumbnailModelIndex() const
{
    return shownWindows().value(m_focusedThumbnailIndex);
}

void PreviewController::setHideDelay(int ms)
{
    m_hideTimer.setInterval(ms);
}

void PreviewController::updateEdge()
{
    if (!m_previewView) {
        return;
    }
    m_occupied = {};
    applyEdgeLayout();
    refreshPopupGeometry();
    if (m_previewView->isVisible()) {
        m_previewView->update();
    }
}

void PreviewController::refreshPopupGeometry()
{
    if (m_visible && m_parentIndex >= 0) {
        recalcContentPosition();
        Q_EMIT positionChanged();
    }
    updateInputRegion();
}

void PreviewController::applyEdgeLayout()
{
    if (!m_previewView) {
        return;
    }

    auto *layerWindow = LayerShellQt::Window::get(m_previewView.get());
    if (!layerWindow) {
        return;
    }

    const auto edge = m_dockView->platform()->edge();
    const bool vertical = (edge == DockPlatform::Edge::Left || edge == DockPlatform::Edge::Right);
    // The margin puts the popup past the dock's visible panel bar and the
    // whole extent of its animations. Exclusive zones and existing panel insets
    // still determine where the compositor places the surface.
    const auto *visibility = m_dockView->visibilityController();
    const bool dockReservesPanelBar =
        visibility && visibility->mode() == static_cast<int>(DockPlatform::VisibilityMode::AlwaysVisible) && m_settings->reserveScreenSpace();
    const int animationOverflow = m_dockView->animationOverflowHeight();
    const int otherPanels = m_dockView->reservedPanelInset();
    const int displayedPanelBar = m_dockView->displayedPanelBarHeight();
    const int nativeReservedBehind = dockReservesPanelBar ? m_dockView->panelBarHeight() : otherPanels;
    const QRect screenGeo = m_dockView->screen() ? m_dockView->screen()->geometry() : QRect(0, 0, 1920, 1080);
    const int screenDepth = vertical ? screenGeo.width() : screenGeo.height();
    const int contentExtent = static_cast<int>(std::ceil(std::max((vertical ? m_contentWidth : m_contentHeight) + m_lift, m_occupied.height())));

    // Where a strong zoom leaves too little depth, the popup gives up the room
    // for bouncing icons first and shrinks its thumbnails to what is left past
    // the magnified icon. It covers the end of the icon only when not even a
    // small thumbnail would fit.
    constexpr int kScreenPadding = 8;
    constexpr int kMinPopupDepth = 160;
    const int pastIcon = displayedPanelBar + std::min(animationOverflow, m_dockView->zoomOverflowHeight() + kScreenPadding);
    const QSizeF available(std::max(1, (vertical ? screenGeo.height() : screenGeo.width()) - 2 * kScreenPadding),
                           std::max(screenDepth - pastIcon - kScreenPadding, std::min(kMinPopupDepth, screenDepth)));
    const int distance = std::clamp(screenDepth - kScreenPadding - contentExtent, displayedPanelBar, displayedPanelBar + animationOverflow);
    // The native reservation moves immediately, so compensate for its target
    // position to follow the displayed bar.
    const int dockMargin = distance - kShadowRoom - nativeReservedBehind;

    // Anchors: same edge as dock + stretch along that edge
    LayerShellQt::Window::Anchors anchors;
    QMargins margins;

    switch (edge) {
    case DockPlatform::Edge::Bottom:
        anchors.setFlag(LayerShellQt::Window::AnchorBottom);
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        anchors.setFlag(LayerShellQt::Window::AnchorRight);
        margins.setBottom(dockMargin);
        break;
    case DockPlatform::Edge::Top:
        anchors.setFlag(LayerShellQt::Window::AnchorTop);
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        anchors.setFlag(LayerShellQt::Window::AnchorRight);
        margins.setTop(dockMargin);
        break;
    case DockPlatform::Edge::Left:
        anchors.setFlag(LayerShellQt::Window::AnchorLeft);
        anchors.setFlag(LayerShellQt::Window::AnchorTop);
        anchors.setFlag(LayerShellQt::Window::AnchorBottom);
        margins.setLeft(dockMargin);
        break;
    case DockPlatform::Edge::Right:
        anchors.setFlag(LayerShellQt::Window::AnchorRight);
        anchors.setFlag(LayerShellQt::Window::AnchorTop);
        anchors.setFlag(LayerShellQt::Window::AnchorBottom);
        margins.setRight(dockMargin);
        break;
    }

    layerWindow->setAnchors(anchors);
    layerWindow->setMargins(margins);

    // Surface size: stretch along dock axis. Keep the historical 400px
    // minimum for the transition from hidden/default geometry, then grow the
    // perpendicular extent from the popup's actual laid-out size. The
    // available extent excludes the dock-side margin imposed by the anchor.
    constexpr int previewDepth = 400;
    const int availableExtent = screenDepth - distance + kShadowRoom;
    const int depth = qBound(1, qMax(previewDepth, contentExtent + 2 * kShadowRoom), qMax(1, availableExtent));
    QSize size;
    if (vertical) {
        size = QSize(depth, screenGeo.height());
    } else {
        size = QSize(screenGeo.width(), depth);
    }

#ifdef KREMA_COMPAT_NO_LAYERSHELL_DESIRED_SIZE
    m_previewView->resize(size);
#else
    layerWindow->setDesiredSize(size);
    if (!m_previewView->isVisible()) {
        m_previewView->resize(size);
    } else {
        // Commits the request, also one for the size the window still has: the
        // compositor may be about to answer an earlier one. The window resizes
        // when the configure arrives: resized ahead of it, a popup that keeps
        // its place in the scene would draw no frame to acknowledge that
        // configure, and the surface would keep its old size and cut the popup
        // off.
        m_previewView->update();
    }
#endif

    if (m_popupDistance != distance) {
        m_popupDistance = distance;
        Q_EMIT popupDistanceChanged();
    }
    // Last: QML resizes the popup in response, which comes back here.
    if (m_maxContentLength != available.width() || m_maxContentDepth != available.height()) {
        m_maxContentLength = available.width();
        m_maxContentDepth = available.height();
        Q_EMIT availableSizeChanged();
    }
}

void PreviewController::recalcContentPosition()
{
    if (!m_previewView) {
        return;
    }

    // Centered on the icon and inside the screen along the dock. Away from the
    // dock QML places the popup, at the surface's edge.
    const bool vertical = isVertical();
    const qreal length = vertical ? m_contentHeight : m_contentWidth;
    qreal &start = vertical ? m_contentY : m_contentX;
    if (m_occupied.isNull()) {
        start = itemCenter() - length / 2.0;
        m_lift = 0;
    }

    constexpr qreal pad = 8;
    const int room = vertical ? m_previewView->height() : m_previewView->width();
    start = std::min(std::max(start, pad), room - pad - length);
}

void PreviewController::updateInputRegion()
{
    if (!m_previewView) {
        return;
    }

    QRegion inputRegion;
    if (!m_visible) {
        // Hidden: block all meaningful input with a 1x1 region in the corner.
        // IMPORTANT: empty QRegion (including QRegion(0,0,0,0)) clears the mask,
        // which makes the entire surface accept ALL input — the opposite of intended!
        inputRegion = QRegion(0, 0, 1, 1);
    } else {
        // Input region = the visible popup only. The surface depth is at
        // least 400 px and grows when the popup's layout needs more room;
        // it spans the whole dock axis. Any transparent part in the region
        // would take pointer focus (e.g. when KWin re-picks focus after a
        // window closes) and the surface HoverHandler would then end preview
        // keyboard navigation.
        const bool vertical = isVertical();
        PreviewInputRegionParams params{};
        params.surfaceWidth = m_previewView->width();
        params.surfaceHeight = m_previewView->height();
        params.contentX = m_contentX;
        params.contentY = m_contentY;
        params.contentWidth = m_contentWidth;
        params.contentHeight = m_contentHeight;
        params.edge = static_cast<int>(m_dockView->platform()->edge());
        // The way from the dock to a popup that is not at its place belongs to it.
        (vertical ? params.contentWidth : params.contentHeight) += m_lift;
        params.inset = kShadowRoom;
        inputRegion = computePreviewInputRegion(params);
        if (!m_occupied.isNull()) {
            (vertical ? params.contentY : params.contentX) = m_occupied.x();
            params.contentWidth = vertical ? m_occupied.height() : m_occupied.width();
            params.contentHeight = vertical ? m_occupied.width() : m_occupied.height();
            inputRegion += computePreviewInputRegion(params);
        }
    }

    updateFrost();
    if (inputRegion == m_inputRegion) {
        return;
    }

    // setMask() only queues the region. Publish it before the popup's first
    // frame: KWin sends no pointer enter for a region that appears under a
    // resting pointer, and the hide timer would close the popup (#55).
    m_previewView->setMask(inputRegion);
    m_inputRegion = inputRegion;
    commitSurfaceNow(m_previewView.get());
}

void PreviewController::updateFrost()
{
    if (!m_previewView) {
        return;
    }
    // Without KWin's blur a translucent popup would be unreadable, so it stays opaque.
    const auto style = static_cast<BackgroundStyleType>(m_dockView->backgroundStyleType());
    const bool frosted = (style == BackgroundStyleType::LiquidGlass || (style == BackgroundStyleType::Acrylic && m_dockView->backgroundColor().alpha() > 0))
        && KWindowEffects::isEffectAvailable(KWindowEffects::BlurBehind);
    QRegion region;
    if (frosted && !m_panelRect.isEmpty()) {
        // Only the panel: the surface spans the whole dock axis.
        region = computePanelRegion(m_panelRect.toRect(), qRound(m_cornerRadius));
    }
    if (region != m_blurRegion) {
        m_blurRegion = region;
        KWindowEffects::enableBlurBehind(m_previewView.get(), !region.isEmpty(), region);
        m_previewView->update();
    }
    if (frosted != m_frosted) {
        m_frosted = frosted;
        Q_EMIT frostedChanged();
    }
}

void PreviewController::setPanelRect(const QRectF &rect)
{
    if (rect != m_panelRect) {
        m_panelRect = rect;
        updateFrost();
    }
}

int PreviewController::shadowRoom() const
{
    return kShadowRoom;
}

void PreviewController::setCornerRadius(qreal radius)
{
    if (!qFuzzyCompare(m_cornerRadius, radius)) {
        m_cornerRadius = radius;
        updateFrost();
    }
}

MediaSession *PreviewController::media() const
{
    return m_media;
}

bool PreviewController::isFrosted() const
{
    return m_frosted;
}

} // namespace krema
