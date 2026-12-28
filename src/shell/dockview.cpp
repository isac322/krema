// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockview.h"

#include "config/screensettings.h"
#include "dockvisibilitycontroller.h"
#include "draglayer.h"
#include "krema.h"
#include "models/taskiconprovider.h"
#include "platform/dragfiles.h"
#include "platform/kwinpanelwatcher.h"
#include "platform/pointerfocustracker.h"
#include "style/iconshadow.h"
#include "style/systemcolors.h"
#include "utils/pointerglide.h"
#include "utils/qmlenginesingleton.h"
#include "utils/surfacegeometry.h"
#include "utils/zoomlayoutvariant.h"
#include "windowhider.h"

#include <QDBusConnection>
#include <QEvent>
#include <QGuiApplication>
#include <QLoggingCategory>

#include <KIconLoader>
#include <KLocalizedQmlContext>

#include <QQmlEngine>
#include <QScreen>
#include <QTimer>
#include <QtQml>

#include <utility>

Q_LOGGING_CATEGORY(lcDockView, "krema.shell.dockview", QtInfoMsg)

namespace krema
{

DockView::DockView(std::unique_ptr<DockPlatform> platform, KremaSettings *settings, QWindow *parent)
    : QQuickView(parent)
    , m_platform(std::move(platform))
    , m_hider(new WindowHider(this))
    , m_settings(settings)
{
    setColor(Qt::transparent);
    connect(SystemColors::instance(), &SystemColors::changed, this, &DockView::backgroundColorChanged);
    connect(SystemColors::instance(), &SystemColors::changed, this, &DockView::borderColorChanged);
    setResizeMode(QQuickView::SizeRootObjectToView);

    // Qt Quick ends the mouse grabs of every window when the application loses
    // the keyboard focus. The dock is clicked without ever having it, so a
    // popup or the settings window closing must not cancel a click here.
    disconnect(qGuiApp, &QGuiApplication::applicationStateChanged, this, nullptr);
}

DockView::~DockView()
{
    // QQuickView::~QQuickView hides the window (emitting visibleChanged(false))
    // before QObject::~QObject destroys its children, after DockView's own
    // members (m_platform) are already destroyed. Hide first while both the
    // platform and the visibility controller are still alive.
    hide();
}

void DockView::initialize(QAbstractItemModel *tasksModel,
                          QObject *virtualDesktopInfo,
                          QObject *activityInfo,
                          DockPlatform::Edge edge,
                          DockPlatform::VisibilityMode visibilityMode)
{
    // Capture the screen MultiDockManager assigned before setupWindow():
    // LayerShellQt < 6.6 creates the platform window in Window::get(), and
    // QtWayland then re-derives screen() from the still-empty geometry.
    QScreen *targetScreen = screen();

    // Configure the platform layer (LayerShellQt on Wayland)
    m_platform->setupWindow(this);
    m_platform->setEdge(edge);
    // Pin the layer surface to this dock's screen before show():
    // QWindow::setScreen alone does not bind the layer surface on QtWayland,
    // so the platform pins it (LayerShellQt::Window screen, or the Qt screen
    // and position on LayerShellQt < 6.6). Layer-shell surfaces bind their
    // wl_output when the surface is created on show().
    m_platform->setScreen(targetScreen);

    // Store edge for QML access (must be set before QML loading)
    m_edge = edge;
    m_iconSize = fittedIconSize();

    // Create visibility controller (manages show/hide logic for all modes)
    m_visibilityController = new DockVisibilityController(m_platform.get(), tasksModel, virtualDesktopInfo, activityInfo, this, this);
    m_visibilityController->setMode(visibilityMode);

    // Created once, before show(), so it already holds the compositor's
    // focus when a context menu's popup grab fakes a leave.
    m_pointerFocusTracker = std::make_unique<PointerFocusTracker>(this);
    connect(m_pointerFocusTracker.get(), &PointerFocusTracker::pointerInsideChanged, this, &DockView::pointerInsideChanged);

    // Register the icon image provider for QML
    m_iconProvider = new TaskIconProvider(m_settings->iconNormalization());
    m_iconProvider->setIconScale(m_settings->iconScale());
    engine()->addImageProvider(QStringLiteral("icon"), m_iconProvider);

    // Invalidate icon normalization cache when icon theme changes
    connect(KIconLoader::global(), &KIconLoader::iconChanged, this, [this]() {
        m_iconProvider->clearCache();
        bumpIconCacheVersion();
    });

    // Refresh provider URLs when task artwork arrives or changes.
    connect(tasksModel, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &, const QModelIndex &, const QList<int> &roles) {
        if (roles.isEmpty() || roles.contains(Qt::DecorationRole)) {
            bumpIconCacheVersion();
        }
    });

    // Enable i18n() in QML (required for Accessible.name/description strings)
    KLocalization::setupLocalizedContext(engine());

    setEngineSingleton(engine(), "DockVisibility", m_visibilityController);

    // Apply background effects (blur, contrast)
    applyBackgroundStyle();

    // Load the QML UI
    PointerGlide::registerType();
    IconShadowLayer::registerTypes();
    setSource(QUrl(QStringLiteral("qrc:/qml/main.qml")));

    if (status() == QQuickView::Error) {
        const auto errs = errors();
        for (const auto &err : errs) {
            qCCritical(lcDockView) << "QML load error:" << err.toString();
        }
        return;
    }

    // Set initial window size, for the row the QML just reported
    fitIcons();
    updateSize();

    // React to screen changes (e.g. DPMS off/on replaces QScreen objects)
    connect(this, &QWindow::screenChanged, this, &DockView::handleScreenChanged);
    if (screen()) {
        m_screenGeometryConnection = connect(screen(), &QScreen::geometryChanged, this, &DockView::handleScreenGeometryChanged);
    }

    // React to screen lock/unlock (QScreen object stays the same, so screenChanged doesn't fire)
    QDBusConnection::sessionBus().connect(QStringLiteral("org.freedesktop.ScreenSaver"),
                                          QStringLiteral("/ScreenSaver"),
                                          QStringLiteral("org.freedesktop.ScreenSaver"),
                                          QStringLiteral("ActiveChanged"),
                                          this,
                                          SLOT(handleScreenLockChanged(bool)));

    // Measure the gap from panels when configured. Before show(): measured
    // from panels, the dock surface must never map with a reservation of its
    // own (the probe carries it; it follows the dock surface onto the screen).
    applyMarginReference();

    fitIcons();
    if (!m_fitWatcher || !m_fitWatcher->isAvailable() || !m_fitWatcher->output(targetScreen ? targetScreen->name() : QString()).geometry.isEmpty()) {
        show();
        return;
    }
    // A long dock comes up once the panels beside it are known, or its icons
    // would change their size right after. KWin answers within a few
    // milliseconds; one that does not must not keep the dock away.
    m_awaitingPanels = true;
    connect(m_fitWatcher.get(), &KWinPanelWatcher::panelsChanged, this, &DockView::endPanelWait);
    connect(m_fitWatcher.get(), &KWinPanelWatcher::availableChanged, this, &DockView::endPanelWait);
    QTimer::singleShot(firstReportTimeoutMs, this, &DockView::endPanelWait);
}

void DockView::endPanelWait()
{
    if (!std::exchange(m_awaitingPanels, false)) {
        return;
    }
    fitIcons();
    if (m_shown) {
        show();
    }
}

QColor DockView::backgroundColor() const
{
    auto type = static_cast<BackgroundStyleType>(backgroundStyleType());
    qreal opacity = m_settings->backgroundOpacity();

    return computeBackgroundColor(type, m_settings->tintColor(), opacity, m_settings->useAccentColor(), m_settings->useSystemColor());
}

QQuickItem *DockView::dragLayer() const
{
    return m_dragLayer && m_dragLayer->isShown() ? m_dragLayer->contentItem() : nullptr;
}

void DockView::showDragLayer()
{
    if (!m_dragLayer) {
        m_dragLayer = std::make_unique<DragLayer>();
        connect(m_dragLayer.get(), &DragLayer::painted, this, &DockView::dragLayerPainted);
    }
    if (m_dragLayer->isShown()) {
        return;
    }
    m_dragLayer->showOver(this, m_edge);
    Q_EMIT dragLayerChanged();
}

void DockView::hideDragLayer()
{
    if (dragLayer()) {
        m_dragLayer->dismiss();
        Q_EMIT dragLayerChanged();
    }
}

bool DockView::isPointerInside() const
{
    return m_pointerFocusTracker && m_pointerFocusTracker->isPointerInside();
}

QColor DockView::borderColor() const
{
    return computeBorderColor(static_cast<BorderColorSource>(m_settings->borderColorSource()), m_settings->borderColor());
}

int DockView::backgroundStyleType() const
{
    return m_screenSettings ? m_screenSettings->backgroundStyle() : m_settings->backgroundStyle();
}

int DockView::panelElevation() const
{
    // Transparent has no panel to cast a shadow: the icons float over the desktop.
    return backgroundStyleType() == static_cast<int>(BackgroundStyleType::Transparent) ? 0 : m_settings->shadowElevation();
}

qreal DockView::displayedEdgeDistance() const
{
    return m_displayedEdgeDistance;
}

void DockView::setDisplayedEdgeDistance(qreal distance)
{
    distance = std::max<qreal>(0, distance);
    if (qFuzzyCompare(m_displayedEdgeDistance, distance)) {
        return;
    }
    m_displayedEdgeDistance = distance;
    if (qFuzzyCompare(m_displayedEdgeDistance, qreal(floatingPadding()))) {
        releaseFloatingPaddingEnvelope();
    }
    Q_EMIT displayedEdgeDistanceChanged();
}

int DockView::floatingPadding() const
{
    const bool floating = m_screenSettings ? m_screenSettings->floating() : m_settings->floating();
    return m_panelInset.total + (floating ? m_settings->floatingMargin() : 0);
}

int DockView::shadowOverflow() const
{
    return shadowOverflow(iconSize());
}

int DockView::shadowOverflow(int iconSize) const
{
    if (!m_settings->shadowEnabled()) {
        return 0;
    }

    return krema::shadowOverflowHeight(iconSize + s_padding * 2,
                                       isVertical() ? m_settings->shadowLightX() : m_settings->shadowLightY(),
                                       m_settings->shadowLightZ(),
                                       panelElevation(),
                                       m_settings->shadowLightRadius());
}

int DockView::iconShadowOverflow() const
{
    return iconShadowOverflow(iconSize(), animationOverflowHeight());
}

int DockView::iconShadowOverflow(int iconSize, int iconReach) const
{
    if (!m_settings->shadowEnabled() || m_settings->shadowIntensity() <= 0) {
        return 0;
    }
    // Screen coordinates grow to the right and down.
    const int light = isVertical() ? m_settings->shadowLightX() : m_settings->shadowLightY();
    const bool towardsOrigin = m_edge == DockPlatform::Edge::Bottom || m_edge == DockPlatform::Edge::Right;
    return krema::iconShadowOverflowHeight(iconSize + s_padding * 2,
                                           iconReach,
                                           towardsOrigin ? -light : light,
                                           m_settings->shadowLightZ(),
                                           panelElevation(),
                                           m_settings->shadowIconElevation(),
                                           m_settings->shadowLightRadius());
}

void DockView::updateIconShadowRoom()
{
    if (iconShadowOverflow() != m_appliedIconShadow) {
        updateSize();
    }
}

int DockView::reservedPanelInset() const
{
    return m_panelInset.reserved;
}

bool DockView::isPanelRelative() const
{
    return m_panelWatcher && m_panelWatcher->isAvailable();
}

void DockView::applyMarginReference()
{
    const bool wanted = m_settings->floatingMarginReference() == 1;
    if (wanted && !m_panelWatcher) {
        m_panelWatcher = KWinPanelWatcher::acquire();
        connect(m_panelWatcher.get(), &KWinPanelWatcher::panelsChanged, this, &DockView::refreshPanelInset);
        connect(m_panelWatcher.get(), &KWinPanelWatcher::availableChanged, this, &DockView::applyMarginReference);
    } else if (!wanted && m_panelWatcher) {
        disconnect(m_panelWatcher.get(), &KWinPanelWatcher::panelsChanged, this, &DockView::refreshPanelInset);
        disconnect(m_panelWatcher.get(), &KWinPanelWatcher::availableChanged, this, &DockView::applyMarginReference);
        m_panelWatcher.reset();
    }

    m_platform->setPanelRelative(isPanelRelative());
    m_panelInset = PanelInset{};
    refreshPanelInset();
    // The reservation moved between the dock surface and the probe even
    // when the inset did not change.
    refreshFloatingPadding();
    scheduleFit();
}

void DockView::refreshPanelInset()
{
    PanelInset inset;
    if (isPanelRelative() && screen()) {
        const auto panels = m_panelWatcher->output(screen()->name());
        inset = computePanelInset(panels.geometry, panels.anchor, panels.panels, static_cast<int>(m_edge));
    }
    if (inset == m_panelInset) {
        return;
    }
    m_panelInset = inset;
    refreshFloatingPadding();
}

void DockView::beginFloatingPaddingTransition()
{
    const int target = floatingPadding();
    if (m_surfaceFloatingPadding < target) {
        m_surfaceFloatingPadding = target;
    }
}

void DockView::releaseFloatingPaddingEnvelope()
{
    const int target = floatingPadding();
    if (m_surfaceFloatingPadding == target) {
        return;
    }
    m_surfaceFloatingPadding = target;
    updateSize();
}

void DockView::refreshFloatingPadding()
{
    beginFloatingPaddingTransition();
    // Release the envelope immediately when cancellation leaves the displayed
    // distance at the new target before the animation callback can run.
    if (qFuzzyCompare(m_displayedEdgeDistance, qreal(floatingPadding()))) {
        m_surfaceFloatingPadding = floatingPadding();
    }
    updateSize();
    if (m_visibilityController) {
        // Keep the panels' band click-through (the dock surface covers it).
        m_visibilityController->setEdgeInset(m_panelInset.total);
        m_visibilityController->setRestEdgeDistance(floatingPadding());
    }
    // Exclusive-zone state is double-buffered; publish it with a frame.
    update();
    Q_EMIT floatingPaddingChanged();
}

QObject *DockView::readDrag()
{
    auto *files = new DragFiles(this, this);
    QQmlEngine::setObjectOwnership(files, QQmlEngine::CppOwnership);
    return files;
}

int DockView::iconCacheVersion() const
{
    return m_iconCacheVersion;
}

qreal DockView::maxZoomFactor() const
{
    return maxZoomFactor(iconSize());
}

qreal DockView::maxZoomFactor(int iconSize) const
{
    const qreal wanted = m_screenSettings ? m_screenSettings->maxZoomFactor() : m_settings->maxZoomFactor();
    if (!screen()) {
        return wanted;
    }
    const QSize size = screen()->geometry().size();
    return krema::fittingZoomFactor(wanted,
                                    iconSize,
                                    s_padding,
                                    tooltipReserve(),
                                    floatingPadding(),
                                    isVertical() ? size.width() : size.height(),
                                    isVertical() ? size.height() : size.width());
}

int DockView::tooltipReserve() const
{
    return isVertical() ? std::max(s_tooltipReserve, m_sideTooltipReserve) : s_tooltipReserve;
}

int DockView::iconSize() const
{
    return m_iconSize;
}

int DockView::surfaceLength() const
{
    const QSize size = screen() ? screen()->geometry().size() : QSize();
    const int screenLength = isVertical() ? size.height() : size.width();
    return m_grantedLength > 0 ? std::min(m_grantedLength, screenLength) : screenLength;
}

int DockView::clearLength() const
{
    const int length = surfaceLength();
    if (!m_fitWatcher || !ignoresPanels() || !screen()) {
        return length;
    }
    const auto panels = m_fitWatcher->output(screen()->name());
    if (panels.free.isEmpty()) {
        return length;
    }
    const QMargins reserved(panels.free.left() - panels.geometry.left(),
                            panels.free.top() - panels.geometry.top(),
                            panels.geometry.right() - panels.free.right(),
                            panels.geometry.bottom() - panels.free.bottom());
    return length - 2 * (isVertical() ? std::max(reserved.top(), reserved.bottom()) : std::max(reserved.left(), reserved.right()));
}

int DockView::wantedIconSize() const
{
    if (m_resizedIconSize > 0) {
        return m_resizedIconSize;
    }
    return m_screenSettings ? m_screenSettings->iconSize() : m_settings->iconSize();
}

int DockView::fittedIconSize() const
{
    const int wanted = wantedIconSize();
    if (!m_settings->shrinkToFit() || m_rowSlots == 0) {
        return wanted;
    }
    return krema::fittingIconSize(wanted, m_rowSlots, m_rowSpacing, m_rowDividers, s_padding, clearLength());
}

bool DockView::ignoresPanels() const
{
    return isPanelRelative() || m_visibilityController->mode() != static_cast<int>(DockPlatform::VisibilityMode::AlwaysVisible);
}

void DockView::watchPanelsForFit()
{
    // A dock over no more than half of its edge has room beside panels up to a
    // quarter of the screen thick.
    const int wantedSize = wantedIconSize();
    const bool wanted = m_settings->shrinkToFit() && ignoresPanels() && m_rowSlots > 0
        && krema::fittingIconSize(wantedSize, m_rowSlots, m_rowSpacing, m_rowDividers, s_padding, surfaceLength() / 2) < wantedSize;
    if (wanted && !m_fitWatcher) {
        m_fitWatcher = KWinPanelWatcher::acquire();
        KWinPanelWatcher::keepUntilQuit();
        connect(m_fitWatcher.get(), &KWinPanelWatcher::panelsChanged, this, &DockView::scheduleFit);
    }
    m_platform->setLengthProbed(wanted);
}

void DockView::fitIcons()
{
    watchPanelsForFit();
    const int size = fittedIconSize();
    if (m_iconSize != size) {
        m_iconSize = size;
        updateSize();
        Q_EMIT iconSizeChanged();
    }
}

void DockView::scheduleFit()
{
    if (!m_fitScheduled) {
        m_fitScheduled = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_fitScheduled = false;
                if (!m_fitHeld) {
                    fitIcons();
                }
            },
            Qt::QueuedConnection);
    }
}

void DockView::holdFit(bool hold)
{
    m_fitHeld = hold;
    if (!hold) {
        scheduleFit();
    }
}

void DockView::resizeEvent(QResizeEvent *event)
{
    QQuickView::resizeEvent(event);
    // The depth is Krema's own choice; the length is the compositor's.
    if (const int length = isVertical() ? height() : width(); m_grantedLength != length) {
        m_grantedLength = length;
        scheduleFit();
    }
}

void DockView::setRow(int slots, int spacing, const QList<int> &dividers)
{
    m_rowSlots = slots;
    m_rowSpacing = spacing;
    const bool hadDividers = !m_rowDividers.isEmpty();
    m_rowDividers = dividers;
    if (hadDividers == dividers.isEmpty() && m_resizedIconSize == 0 && m_surfaceFloatingPadding >= 0) {
        updateSize();
    }
    scheduleFit();
}

int DockView::edge() const
{
    return static_cast<int>(m_edge);
}

bool DockView::isVertical() const
{
    return m_edge == DockPlatform::Edge::Left || m_edge == DockPlatform::Edge::Right;
}

int DockView::sideTooltipReserve() const
{
    return m_sideTooltipReserve;
}

qreal DockView::displayScale() const
{
    return devicePixelRatio();
}

bool DockView::event(QEvent *event)
{
    const bool handled = QQuickView::event(event);
    switch (event->type()) {
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::DragLeave:
    case QEvent::Drop:
        keepDragCopyOnly(event);
        break;
    case QEvent::DevicePixelRatioChange:
        Q_EMIT displayScaleChanged();
        if (iconShadowOverflow() > 0 || !m_rowDividers.isEmpty()) {
            updateSize();
        }
        break;
    case QEvent::ApplicationPaletteChange:
        Q_EMIT SystemColors::instance()->changed();
        break;
    default:
        break;
    }
    return handled;
}

void DockView::keepDragCopyOnly(QEvent *event)
{
    const int current = ++m_dragEvent;
    // QGuiApplication sends a DragMove after each DragEnter and answers with that.
    if (event->type() != QEvent::DragMove) {
        return;
    }
    auto *drag = static_cast<QDragMoveEvent *>(event);
    if (!drag->isAccepted() || !drag->possibleActions().testFlag(Qt::MoveAction)) {
        return;
    }
    // Qt would accept with the source's actions, Move included. Refuse, which
    // names none, and accept again as Copy: a resting pointer sends no event.
    drag->ignore();
    if (!drag->possibleActions().testFlag(Qt::CopyAction)) {
        return;
    }
    DragFiles::withholdMove(this);
    QMetaObject::invokeMethod(
        this,
        [this, current] {
            if (current == m_dragEvent) {
                DragFiles::acceptCopy(this);
            }
        },
        Qt::QueuedConnection);
}

void DockView::setSideTooltipReserve(int reserve)
{
    if (m_sideTooltipReserve == reserve) {
        return;
    }
    m_sideTooltipReserve = reserve;
    if (isVertical()) {
        updateSize();
    }
    Q_EMIT sideTooltipReserveChanged();
}

void DockView::setEdge(DockPlatform::Edge edge)
{
    if (m_edge == edge) {
        return;
    }
    const bool wasVertical = isVertical();
    m_edge = edge;
    if (isVertical() != wasVertical) {
        m_grantedLength = 0;
    }
    fitIcons();
    updateSize();
    // The inset is per edge; this may resize again and emit floatingPaddingChanged.
    refreshPanelInset();
    Q_EMIT edgeChanged();
}

TaskIconProvider *DockView::iconProvider() const
{
    return m_iconProvider;
}

void DockView::bumpIconCacheVersion()
{
    ++m_iconCacheVersion;
    Q_EMIT iconCacheVersionChanged();
}

void DockView::setScreenSettings(ScreenSettings *screenSettings)
{
    m_screenSettings = screenSettings;
}

int DockView::panelBarHeight() const
{
    return krema::panelBarHeight(iconSize(), s_padding, floatingPadding());
}

int DockView::displayedPanelBarHeight() const
{
    return krema::panelBarHeight(iconSize(), s_padding, qRound(m_displayedEdgeDistance));
}

DockPlatform *DockView::platform() const
{
    return m_platform.get();
}

DockVisibilityController *DockView::visibilityController() const
{
    return m_visibilityController;
}

QVariantMap DockView::zoomLayout(int count,
                                 qreal restStart,
                                 qreal iconSize,
                                 qreal spacing,
                                 int boundary,
                                 qreal boundaryGap,
                                 qreal restBackgroundStart,
                                 qreal restBackgroundEnd,
                                 qreal maxZoomFactor,
                                 int style,
                                 qreal spread,
                                 bool active,
                                 qreal cursor,
                                 qreal minEdge,
                                 qreal maxEdge,
                                 int endBoundary,
                                 qreal endGap) const
{
    return zoomLayoutVariant(count,
                             restStart,
                             iconSize,
                             spacing,
                             boundary,
                             boundaryGap,
                             restBackgroundStart,
                             restBackgroundEnd,
                             maxZoomFactor,
                             style,
                             spread,
                             active,
                             cursor,
                             minEdge,
                             maxEdge,
                             endBoundary,
                             endGap);
}

void DockView::resizeIcons(int size)
{
    const KConfigSkeletonItem *item = m_settings->findItem(QStringLiteral("IconSize"));
    size = std::clamp(size, item->minValue().toInt(), item->maxValue().toInt());
    m_resizedIconSize = size;
    fitIcons();
}

void DockView::finishIconResize(bool keep)
{
    if (std::exchange(m_resizedIconSize, 0) == 0) {
        return;
    }
    const int shown = m_iconSize;
    // The set size may be larger than fits and show the same.
    if (keep && shown != fittedIconSize()) {
        if (m_screenSettings) {
            m_screenSettings->changeIconSize(shown);
        } else {
            m_settings->setIconSize(shown);
        }
    }
    fitIcons();
    updateSize();
}

int DockView::resizeDepth() const
{
    if (m_rowDividers.isEmpty()) {
        return 0;
    }
    const int largest = m_settings->findItem(QStringLiteral("IconSize"))->maxValue().toInt();
    // Nothing magnifies or has a tooltip meanwhile.
    const int bounce = krema::animationOverflowHeight(largest, s_padding, 1.0);
    return largest + s_padding * 2 + m_surfaceFloatingPadding + std::max({bounce, shadowOverflow(largest), iconShadowOverflow(largest, bounce)});
}

int DockView::surfaceDepth() const
{
    const int iconSize = m_iconSize;
    int depth = krema::surfaceHeight(iconSize, s_padding, maxZoomFactor(), tooltipReserve(), m_surfaceFloatingPadding, shadowOverflow());
    const int needed = std::max(iconSize + s_padding * 2 + iconShadowOverflow() + m_surfaceFloatingPadding, resizeDepth());
    depth += krema::wholeDevicePixels(std::max(0, needed - depth), displayScale());
    // What the reserve for bouncing icons and the shadow adds past the screen
    // is never seen, but would cost graphics memory.
    const QSize screenSize = screen() ? screen()->geometry().size() : QSize();
    const int screenDepth = isVertical() ? screenSize.width() : screenSize.height();
    return screenDepth > 0 ? std::min(depth, screenDepth) : depth;
}

void DockView::updateSize()
{
    const int iconSize = m_iconSize;
    const double maxZoom = maxZoomFactor();
    // Allocate the largest edge distance seen during a displayed transition;
    // the QML panel itself follows displayedEdgeDistance independently.
    const int targetPadding = floatingPadding();
    if (m_surfaceFloatingPadding < 0) {
        m_surfaceFloatingPadding = targetPadding;
    }
    m_appliedIconShadow = iconShadowOverflow();
    const bool resizing = m_resizedIconSize > 0;
    // The pointer's positions count from the far side of the surface at the
    // bottom and right edges, and nothing tells which size they were sent for.
    // So it keeps its depth while they set the icon size; resizeDepth() is there.
    const int h = resizing ? (isVertical() ? width() : height()) : surfaceDepth();
    if (isVertical()) {
        // Vertical dock: h becomes width
        resize(h, surfaceLength());
        // Layer-shell: 0 on double-anchored axis (Top+Bottom) lets compositor decide
        m_platform->setSize(QSize(h, 0));
    } else {
        // Horizontal dock: h becomes height
        resize(surfaceLength(), h);
        // Layer-shell: 0 on double-anchored axis (Left+Right) lets compositor decide
        m_platform->setSize(QSize(0, h));
    }

    // Reserve only the visible panel bar; panel-relative insets are subtracted
    // when the dock is measured past existing panels.
    if (!resizing) {
        const int exclusiveZone = krema::screenReserveDepth(iconSize, s_padding, floatingPadding(), m_panelInset.reserved);
        m_platform->setExclusiveZone(m_settings->reserveScreenSpace() ? exclusiveZone : 0);
    }
    Q_EMIT shadowOverflowChanged();

    if (m_appliedZoomFactor != maxZoom) {
        m_appliedZoomFactor = maxZoom;
        Q_EMIT maxZoomFactorChanged();
    }
}

int DockView::animationOverflowHeight() const
{
    return krema::animationOverflowHeight(iconSize(), s_padding, maxZoomFactor());
}

int DockView::zoomOverflowHeight() const
{
    return std::max(0, static_cast<int>(std::ceil(krema::zoomedCellGrowth(iconSize(), maxZoomFactor()))) - s_padding);
}

void DockView::handleScreenChanged(QScreen *newScreen)
{
    // Disconnect from old screen's geometry signal
    disconnect(m_screenGeometryConnection);

    if (!newScreen) {
        qCDebug(lcDockView) << "Screen changed to nullptr (DPMS off / placeholder)";
        return;
    }

    // Connect to new screen's geometry signal
    m_screenGeometryConnection = connect(newScreen, &QScreen::geometryChanged, this, &DockView::handleScreenGeometryChanged);

    const QRect geo = newScreen->geometry();
    qCDebug(lcDockView) << "Screen changed:" << newScreen->name() << "geometry=" << geo;

    // Skip recovery if geometry is invalid (placeholder screen during DPMS off)
    if (geo.width() <= 0 || geo.height() <= 0) {
        return;
    }

    // Not created yet: this is the screen assignment made while the platform
    // window is being created, and the surface will be created on newScreen.
    // Recreating it here would re-enter QWindow::create() and leak a second
    // platform window whose QWindow pointer dangles after this view is destroyed.
    if (!handle()) {
        return;
    }

    // The compositor destroys the layer-shell surface when the associated
    // output is removed.
    recreateSurface();
}

void DockView::setShown(bool shown)
{
    if (m_shown != shown) {
        m_shown = shown;
        Q_EMIT shownChanged();
    }
    if (!shown) {
        if (!m_hider->isPending()) {
            m_hider->hide();
        }
    } else if (!m_recreating && !m_awaitingPanels) { // else shown once that is done
        m_hider->cancel();
        show();
    }
}

bool DockView::isShown() const
{
    return m_shown;
}

void DockView::recreateSurface()
{
    // hide()+show() creates a fresh surface.
    m_recreating = true;
    m_hider->hide([this]() {
        m_recreating = false;
        m_awaitingPanels = false;
        // The new surface gets a length of its own.
        m_grantedLength = 0;
        fitIcons();
        updateSize();
        refreshPanelInset();
        applyBackgroundStyle();
        if (m_shown) {
            show();
        }
        if (m_visibilityController) {
            m_visibilityController->updateEdgeTriggerStrip();
            m_visibilityController->requestEvaluate();
        }
    });
}

void DockView::handleScreenGeometryChanged()
{
    if (!screen()) {
        return;
    }

    const QRect geo = screen()->geometry();
    qCDebug(lcDockView) << "Screen geometry changed:" << geo;

    if (geo.width() <= 0 || geo.height() <= 0) {
        return;
    }

    if (!isVisible()) {
        // Nobody resizes a hidden dock along with its screen.
        m_grantedLength = 0;
    }
    fitIcons();
    updateSize();
    refreshPanelInset();
    applyBackgroundStyle();
    if (m_visibilityController) {
        m_visibilityController->updateEdgeTriggerStrip();
        m_visibilityController->requestEvaluate();
    }
}

void DockView::handleScreenLockChanged(bool active)
{
    if (active) {
        return;
    }

    qCDebug(lcDockView) << "Screen unlocked — recovering dock";
    // Surface may have been destroyed during DPMS-off while locked.
    recreateSurface();
}

void DockView::setFillRect(const QRectF &rect, qreal cornerRadius)
{
    if (m_fillRect == rect && m_fillRadius == cornerRadius) {
        return;
    }
    m_fillRect = rect;
    m_fillRadius = cornerRadius;
    if (m_settings->borderEnabled()) {
        applyBackgroundStyle();
    }
}

void DockView::applyBackgroundStyle()
{
    updateCompositorEffects();
    Q_EMIT backgroundColorChanged();
    Q_EMIT backgroundStyleTypeChanged();
}

void DockView::updateBackgroundRegion()
{
    // Runs on every frame of the zoom animation. The other styles have no
    // compositor effect that follows the panel.
    if (styleUsesBlur(static_cast<BackgroundStyleType>(backgroundStyleType()))) {
        updateCompositorEffects();
    }
}

void DockView::updateCompositorEffects()
{
    auto type = static_cast<BackgroundStyleType>(backgroundStyleType());
    qreal opacity = m_settings->backgroundOpacity();

    // When opacity is 0, compositor effects (blur/contrast) must also be disabled.
    // Otherwise KWindowEffects creates a visible frosted layer even with transparent QML color.
    if (styleUsesBlur(type) && qFuzzyIsNull(opacity)) {
        removeBackgroundFromWindow(this);
        return;
    }

    // Restrict blur/contrast to the panel rectangle only.
    // Without a region, KWindowEffects applies effects to the entire layer-shell surface,
    // which covers the full screen width and causes a colored bar across the bottom.
    // The region is rounded like the panel and leaves out its border.
    QRegion region;
    if (m_settings->borderEnabled()) {
        region = computeInnerRegion(m_fillRect, m_fillRadius);
    } else if (m_visibilityController) {
        region = computePanelRegion(m_visibilityController->panelRect(), m_settings->cornerRadius());
    }

    // An empty region means "whole surface" to KWin, which would blur the entire
    // (mostly transparent) layer-shell surface. Until QML reports the panel rect,
    // keep compositor effects off; panelRectChanged re-applies them.
    if (region.isEmpty() && styleUsesBlur(type)) {
        removeBackgroundFromWindow(this);
    } else {
        applyBackgroundToWindow(this, type, region);
    }
}

} // namespace krema
