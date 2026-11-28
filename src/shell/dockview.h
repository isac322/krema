// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "platform/dockplatform.h"
#include "style/backgroundstyle.h"
#include "utils/panelinset.h"

#include <QQuickView>
#include <QVariant>

#include <memory>

class QAbstractItemModel;

class KremaSettings;

namespace krema
{
class DockVisibilityController;
class KWinPanelWatcher;
class PointerFocusTracker;
class ScreenSettings;
class TaskIconProvider;

/**
 * Main dock window.
 *
 * DockView is a QQuickView that displays the dock QML UI.
 * It owns the platform backend and exposes configuration
 * properties to QML via Q_PROPERTY.
 */
class DockView : public QQuickView
{
    Q_OBJECT

    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY backgroundColorChanged)
    Q_PROPERTY(int backgroundStyleType READ backgroundStyleType NOTIFY backgroundStyleTypeChanged)
    Q_PROPERTY(int floatingPadding READ floatingPadding NOTIFY floatingPaddingChanged)
    Q_PROPERTY(qreal displayedEdgeDistance READ displayedEdgeDistance WRITE setDisplayedEdgeDistance NOTIFY displayedEdgeDistanceChanged)
    Q_PROPERTY(int shadowOverflow READ shadowOverflow NOTIFY shadowOverflowChanged)
    Q_PROPERTY(int iconCacheVersion READ iconCacheVersion NOTIFY iconCacheVersionChanged)
    Q_PROPERTY(int edge READ edge NOTIFY edgeChanged)
    Q_PROPERTY(bool isVertical READ isVertical NOTIFY edgeChanged)
    Q_PROPERTY(int sideTooltipReserve READ sideTooltipReserve WRITE setSideTooltipReserve NOTIFY sideTooltipReserveChanged)
    /// The screen's length along the dock (width for a horizontal dock): a
    /// dock with too many items shrinks its icons to fit it (macOS).
    Q_PROPERTY(int screenLength READ screenLength NOTIFY screenLengthChanged)
    /// Whether the compositor's pointer focus is on the dock surface. Unlike
    /// Qt's hover state this ignores the leave QtWayland fakes for a popup
    /// grab (see PointerFocusTracker). False without a Wayland pointer.
    Q_PROPERTY(bool pointerInside READ isPointerInside NOTIFY pointerInsideChanged)

public:
    explicit DockView(std::unique_ptr<DockPlatform> platform, KremaSettings *settings, QWindow *parent = nullptr);
    ~DockView() override;

    /// Initialize the dock view. @p tasksModel is used for visibility control.
    void initialize(QAbstractItemModel *tasksModel,
                    QObject *virtualDesktopInfo,
                    QObject *activityInfo,
                    DockPlatform::Edge edge,
                    DockPlatform::VisibilityMode visibilityMode);

    // --- Properties ---
    [[nodiscard]] QColor backgroundColor() const;
    [[nodiscard]] int backgroundStyleType() const;
    [[nodiscard]] int floatingPadding() const;
    [[nodiscard]] qreal displayedEdgeDistance() const;
    void setDisplayedEdgeDistance(qreal distance);
    [[nodiscard]] int shadowOverflow() const;
    [[nodiscard]] int iconCacheVersion() const;
    [[nodiscard]] int edge() const;
    [[nodiscard]] bool isVertical() const;
    [[nodiscard]] int sideTooltipReserve() const;

    /// Space the in-scene tooltip needs beside a vertical panel (gap + max tooltip width).
    /// Published by QML from the tooltip's font-derived max width; vertical docks size
    /// their perpendicular surface reserve to fit it so the tooltip is never clipped.
    void setSideTooltipReserve(int reserve);

    /// Update the dock edge and recalculate surface size.
    void setEdge(DockPlatform::Edge edge);

    /// Height of the visible panel bar + floating/shadow offset (excludes zoom overflow),
    /// measured from the screen edge, so it includes the panel inset.
    /// Used for preview surface margin to ensure seamless input region adjacency.
    [[nodiscard]] int panelBarHeight() const;
    /// Same depth as panelBarHeight(), following the displayed motion target.
    [[nodiscard]] int displayedPanelBarHeight() const;
    /// Outward visual extent needed by zoomed and bouncing icons.
    Q_INVOKABLE int animationOverflowHeight() const;

    /// Depth of the space other always-visible panels reserve on the dock's
    /// edge while the gap is measured from panels; 0 otherwise.
    [[nodiscard]] int reservedPanelInset() const;

    /// Recalculate surface size (called when iconSize/maxZoomFactor change).
    void updateSize();

    /// Re-apply a changed floating gap (Floating, margin, or panel inset):
    /// resize the surface, reflow the input region and reservation, and emit
    /// floatingPaddingChanged().
    void refreshFloatingPadding();
    /// Begin/end the native surface allocation envelope around a QML edge-distance animation.
    Q_INVOKABLE void beginFloatingPaddingTransition();
    Q_INVOKABLE void releaseFloatingPaddingEnvelope();

    /// Size the surface for icons up to @p maxIconSize (0 = the current icon
    /// size). The dock reserves this while the pointer is over a separator,
    /// before any press, so a live resize never resizes the surface under a
    /// held button (pointer coordinates would race the new surface size).
    Q_INVOKABLE void setIconResizeEnvelope(int maxIconSize);

    /// Live icon-size drag: settings are saved once, at endIconResize().
    Q_INVOKABLE void beginIconResize(int maxIconSize);
    Q_INVOKABLE void endIconResize();

    /// Apply the FloatingMarginReference setting: measure the gap from the
    /// screen edge, or from the always-visible panels on the dock's edge
    /// (watched through KWin scripting; the screen edge when unavailable).
    void applyMarginReference();

    /// Set per-screen settings overlay for size calculations.
    void setScreenSettings(ScreenSettings *screenSettings);

    // --- Platform access ---
    [[nodiscard]] DockPlatform *platform() const;
    [[nodiscard]] DockVisibilityController *visibilityController() const;
    [[nodiscard]] int screenLength() const;
    /// The icon size the dock's items fit the screen at (set by the QML
    /// layout); 0 when the configured size fits.
    Q_INVOKABLE void setFittedIconSize(int size);
    /// The configured icon size, shrunk to fit the screen when needed.
    [[nodiscard]] int effectiveIconSize() const;
    /// The magnification factor in use: with macOS magnification, the
    /// absolute magnified size over the icon size.
    [[nodiscard]] double effectiveMaxZoomFactor() const;
    [[nodiscard]] KremaSettings *settings() const
    {
        return m_settings;
    }
    [[nodiscard]] TaskIconProvider *iconProvider() const;

    /// Dock zoom layout for QML (see krema::computeDockZoom).
    /// @p style is a krema::ZoomStyle int (0=Parabolic, 1=InPlace);
    /// unknown values fall back to Parabolic. @p boundary is the first item
    /// in the second zone, or -1 when no separator is present. @p boundaryGap
    /// is the fixed extra primary-axis gap inserted before it.
    /// minEdge/maxEdge bound the grown background (pass -Infinity/Infinity for
    /// no bound).
    /// Returns keys: scales, offsets (QVariantList of double), leadingGrowth
    /// and trailingGrowth (double).
    Q_INVOKABLE QVariantMap zoomLayout(int count,
                                       qreal restStart,
                                       qreal iconSize,
                                       qreal spacing,
                                       int boundary,
                                       qreal boundaryGap,
                                       qreal restBackgroundStart,
                                       qreal restBackgroundEnd,
                                       qreal maxZoomFactor,
                                       int style,
                                       bool active,
                                       qreal cursor,
                                       qreal minEdge,
                                       qreal maxEdge) const;

    /// Like zoomLayout(), with any number of fixed section gaps: @p gaps is a
    /// list of {index, size} maps, each a gap inserted before item index.
    Q_INVOKABLE QVariantMap zoomLayoutWithGaps(int count,
                                               qreal restStart,
                                               qreal iconSize,
                                               qreal spacing,
                                               const QVariantList &gaps,
                                               qreal restBackgroundStart,
                                               qreal restBackgroundEnd,
                                               qreal maxZoomFactor,
                                               int style,
                                               bool active,
                                               qreal cursor,
                                               qreal minEdge,
                                               qreal maxEdge) const;

    /// See the pointerInside property.
    [[nodiscard]] bool isPointerInside() const;

public Q_SLOTS:
    void applyBackgroundStyle();
    void updateBackgroundRegion();
    void bumpIconCacheVersion();

Q_SIGNALS:
    void backgroundColorChanged();
    void backgroundStyleTypeChanged();
    void floatingPaddingChanged();
    void shadowOverflowChanged();
    void iconCacheVersionChanged();
    void edgeChanged();
    void sideTooltipReserveChanged();
    void screenLengthChanged();
    void pointerInsideChanged();
    void displayedEdgeDistanceChanged();

private:
    void handleScreenChanged(QScreen *newScreen);
    void handleScreenGeometryChanged();
    /// Whether the gap is currently measured from panels (setting on and KWin scripting available).
    [[nodiscard]] bool isPanelRelative() const;
    /// Recompute the panel inset for this dock's output and edge.
    void refreshPanelInset();

private Q_SLOTS:
    void handleScreenLockChanged(bool active);

private:
    std::unique_ptr<DockPlatform> m_platform;
    KremaSettings *m_settings = nullptr;
    ScreenSettings *m_screenSettings = nullptr;
    DockVisibilityController *m_visibilityController = nullptr;
    std::unique_ptr<PointerFocusTracker> m_pointerFocusTracker;
    TaskIconProvider *m_iconProvider = nullptr;
    int m_iconCacheVersion = 0;
    int m_sideTooltipReserve = 0;
    int m_fittedIconSize = 0;
    DockPlatform::Edge m_edge = DockPlatform::Edge::Bottom;
    std::shared_ptr<KWinPanelWatcher> m_panelWatcher;
    QMetaObject::Connection m_screenGeometryConnection;
    PanelInset m_panelInset;
    int m_surfaceFloatingPadding = -1;
    /// Icon size the surface is allocated for during a live resize (0 = none).
    int m_iconResizeEnvelope = 0;
    bool m_iconResizeActive = false;
    qreal m_displayedEdgeDistance = 0;

    static constexpr int s_padding = 8;
    /// Minimum tooltip reserve; covers the tooltip height above/below a horizontal panel.
    static constexpr int s_tooltipReserve = 36;
};

} // namespace krema
