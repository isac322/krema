// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "platform/dockplatform.h"
#include "style/backgroundstyle.h"
#include "utils/panelinset.h"

#include <QJSValue>
#include <QList>
#include <QQuickItem>
#include <QQuickView>
#include <QVariant>

#include <memory>

class QAbstractItemModel;

class KremaSettings;

namespace krema
{
class DockVisibilityController;
class KWinPanelWatcher;
class DragLayer;
class MaterialBackdrop;
class PointerFocusTracker;
class ScreenSettings;
class TaskIconProvider;
class WindowHider;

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
    Q_PROPERTY(QColor borderColor READ borderColor NOTIFY borderColorChanged)
    Q_PROPERTY(int backgroundStyleType READ backgroundStyleType NOTIFY backgroundStyleTypeChanged)
    /// Whether Liquid Glass is light, after the color scheme.
    Q_PROPERTY(bool glassLight READ glassLight NOTIFY glassLightChanged)
    /// Whether Liquid Glass or Acrylic is below the surface, drawn by KWin or by Krema (see
    /// MaterialBackdrop). Else QML draws its tones.
    Q_PROPERTY(bool materialBelow READ materialBelow NOTIFY materialBelowChanged)
    Q_PROPERTY(int floatingPadding READ floatingPadding NOTIFY floatingPaddingChanged)
    Q_PROPERTY(qreal displayedEdgeDistance READ displayedEdgeDistance WRITE setDisplayedEdgeDistance NOTIFY displayedEdgeDistanceChanged)
    Q_PROPERTY(int shadowOverflow READ shadowOverflow NOTIFY shadowOverflowChanged)
    Q_PROPERTY(int iconCacheVersion READ iconCacheVersion NOTIFY iconCacheVersionChanged)
    /// The icon size of this dock's screen (per-screen override or global).
    Q_PROPERTY(int wantedIconSize READ wantedIconSize NOTIFY wantedIconSizeChanged)
    /// wantedIconSize, or with ShrinkToFit as much of it as fits
    /// (krema::fittingIconSize()).
    Q_PROPERTY(int iconSize READ iconSize NOTIFY iconSizeChanged)
    /// Length of the edge that the row is fitted to. After a change
    /// iconSizeFor() and rowCapacity() can answer otherwise.
    Q_PROPERTY(int fitLength READ fitLength NOTIFY fitLengthChanged)
    /// The zoom factor of this dock's screen (per-screen override or global),
    /// or as much of it as fits on the screen (krema::fittingZoomFactor()).
    Q_PROPERTY(qreal maxZoomFactor READ maxZoomFactor NOTIFY maxZoomFactorChanged)
    Q_PROPERTY(int edge READ edge NOTIFY edgeChanged)
    Q_PROPERTY(bool isVertical READ isVertical NOTIFY edgeChanged)
    Q_PROPERTY(int sideTooltipReserve READ sideTooltipReserve WRITE setSideTooltipReserve NOTIFY sideTooltipReserveChanged)
    /// Device pixels per logical pixel of the surface. Fractional, unlike
    /// Screen.devicePixelRatio, which is rounded up on Wayland.
    Q_PROPERTY(qreal displayScale READ displayScale NOTIFY displayScaleChanged)
    /// Whether the compositor's pointer focus is on the dock surface. Unlike
    /// Qt's hover state this ignores the leave QtWayland fakes for a popup
    /// grab (see PointerFocusTracker). False without a Wayland pointer.
    Q_PROPERTY(bool pointerInside READ isPointerInside NOTIFY pointerInsideChanged)
    /// False from the request to hide the dock on. It stays on the screen until
    /// its frame is out and must not react to input meanwhile.
    Q_PROPERTY(bool shown READ isShown NOTIFY shownChanged)
    /// Where QML draws an icon dragged beyond the dock surface: the content item
    /// of a surface over the whole screen, null while no drag needs it.
    Q_PROPERTY(QQuickItem *dragLayer READ dragLayer NOTIFY dragLayerChanged)
    /// Whether KWin's pictures of windows may be drawn right from its buffers.
    /// False until the renderer is known, and with Mesa's llvmpipe, which can
    /// read such a buffer after unmapping it and crash.
    Q_PROPERTY(bool importsDmaBufs READ importsDmaBufs NOTIFY importsDmaBufsChanged)

public:
    /// How long the first show of a long dock waits for KWin's report of the
    /// panels. Tests set it where they depend on that report.
    static inline int firstReportTimeoutMs = 300;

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
    [[nodiscard]] QColor borderColor() const;
    /// BackgroundStyleType of this screen, which may override the global one.
    [[nodiscard]] int backgroundStyleType() const;
    /// Height of the panel above the desktop as its shadow shows it: 0 for Transparent.
    [[nodiscard]] int panelElevation() const;
    [[nodiscard]] bool glassLight() const;
    [[nodiscard]] bool materialBelow() const;
    /// Whether the style is Liquid Glass or Acrylic, which MaterialBackdrop shows.
    [[nodiscard]] bool hasMaterial() const;
    [[nodiscard]] int floatingPadding() const;
    [[nodiscard]] qreal displayedEdgeDistance() const;
    void setDisplayedEdgeDistance(qreal distance);
    [[nodiscard]] int shadowOverflow() const;
    /// The same for the shadows of the icons.
    [[nodiscard]] int iconShadowOverflow() const;
    /// updateSize(), but only if that room changed.
    void updateIconShadowRoom();
    [[nodiscard]] int iconCacheVersion() const;
    [[nodiscard]] int wantedIconSize() const;
    [[nodiscard]] int iconSize() const;
    [[nodiscard]] int fitLength() const;
    [[nodiscard]] qreal maxZoomFactor() const;
    [[nodiscard]] int edge() const;
    [[nodiscard]] bool isVertical() const;
    [[nodiscard]] int sideTooltipReserve() const;
    [[nodiscard]] qreal displayScale() const;
    [[nodiscard]] bool importsDmaBufs() const;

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
    [[nodiscard]] int animationOverflowHeight() const;
    /// How far a fully magnified icon reaches past the panel, without bouncing.
    [[nodiscard]] int zoomOverflowHeight() const;

    /// Depth of the space other always-visible panels reserve on the dock's
    /// edge while the gap is measured from panels; 0 otherwise.
    [[nodiscard]] int reservedPanelInset() const;

    /// Recalculate surface size (called when iconSize/maxZoomFactor change).
    void updateSize();

    /// Follow a change of what the icon size depends on, once per event-loop
    /// turn: undo changes several settings, and a window takes the place of its
    /// launcher in two steps. Every resize moves the maximized windows beside a
    /// dock that reserves its space.
    void scheduleFit();
    /// Wait while the row is about to change again: a reopened app is there
    /// twice until its window has taken the place of its icon.
    void holdFit(bool hold);

    /// The row that has to fit on the screen: its icons, the spacing between
    /// them, the margins of its dividers in percent of the icon size and the
    /// space between its ends and those of the panel.
    Q_INVOKABLE void setRow(int slots, int spacing, const QList<int> &dividers, int endPadding);
    /// Icon size that such a row would get.
    Q_INVOKABLE int iconSizeFor(int slots, int spacing, const QList<int> &dividers, int endPadding) const;
    /// How many icons such a row can show, shrunk as far as they may.
    Q_INVOKABLE int rowCapacity(int spacing, const QList<int> &dividers, int endPadding) const;

    /// Re-apply a changed floating gap (Floating, margin, or panel inset):
    /// resize the surface, reflow the input region and reservation, and emit
    /// floatingPaddingChanged().
    void refreshFloatingPadding();
    /// Begin/end the native surface allocation envelope around a QML edge-distance animation.
    Q_INVOKABLE void beginFloatingPaddingTransition();
    Q_INVOKABLE void releaseFloatingPaddingEnvelope();

    /// Start reading the files of the drag that has entered the dock. The
    /// krema::DragFiles deletes itself after release() or discard().
    Q_INVOKABLE QObject *readDrag();

    /// See krema::grabItemImage(): use it instead of Item.grabToImage().
    Q_INVOKABLE bool grabItemImage(QQuickItem *item, const QJSValue &callback, const QSize &size = {});

    /// Apply the FloatingMarginReference setting: measure the gap from the
    /// screen edge, or from the always-visible panels on the dock's edge
    /// (watched through KWin scripting; the screen edge when unavailable).
    void applyMarginReference();

    /// Set per-screen settings overlay for size calculations.
    void setScreenSettings(ScreenSettings *screenSettings);

    /// Show or hide the dock on its output. While hidden it stays hidden
    /// through screen changes and unlocking.
    void setShown(bool shown);
    [[nodiscard]] bool isShown() const;

    // --- Platform access ---
    [[nodiscard]] DockPlatform *platform() const;
    [[nodiscard]] DockVisibilityController *visibilityController() const;
    [[nodiscard]] TaskIconProvider *iconProvider() const;

    /// Dock zoom layout for QML (see krema::computeDockZoom).
    /// @p style is a krema::ZoomStyle int (0=Parabolic, 1=InPlace);
    /// unknown values fall back to Parabolic. @p spread, @p shape and
    /// @p points are the zoom curve, see zoomCurveFor(). @p boundary is the first item
    /// in the second zone, or -1 when no separator is present. @p boundaryGap
    /// is the fixed extra primary-axis gap inserted before it, and @p endGap that
    /// before @p endBoundary, for a second divider.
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
                                       qreal spread,
                                       int shape,
                                       const QList<int> &points,
                                       bool active,
                                       qreal cursor,
                                       qreal minEdge,
                                       qreal maxEdge,
                                       int endBoundary = -1,
                                       qreal endGap = 0.0) const;

    /// Report the panel fill inside the border as drawn (surface frame,
    /// logical pixels). With a border, Liquid Glass or smooth corners it is
    /// the blur region.
    Q_INVOKABLE void setFillRect(const QRectF &rect, qreal cornerRadius);

    /// See the pointerInside property.
    [[nodiscard]] bool isPointerInside() const;

    /// See the dragLayer property.
    [[nodiscard]] QQuickItem *dragLayer() const;
    Q_INVOKABLE void showDragLayer();
    Q_INVOKABLE void hideDragLayer();

public Q_SLOTS:
    void applyBackgroundStyle();
    /// Move the blur behind the panel after the panel rect changed.
    void updateBackgroundRegion();
    void updateMaterial();
    /// Tell the material where the panel can go.
    void updateMaterialPlace();
    void bumpIconCacheVersion();

Q_SIGNALS:
    void backgroundColorChanged();
    void borderColorChanged();
    void backgroundStyleTypeChanged();
    void glassLightChanged();
    void materialBelowChanged();
    void floatingPaddingChanged();
    void shadowOverflowChanged();
    void iconCacheVersionChanged();
    void wantedIconSizeChanged();
    void iconSizeChanged();
    void fitLengthChanged();
    void maxZoomFactorChanged();
    void edgeChanged();
    void sideTooltipReserveChanged();
    void pointerInsideChanged();
    void shownChanged();
    void dragLayerChanged();
    /// The drag layer has drawn a frame.
    void dragLayerPainted();
    void displayScaleChanged();
    void importsDmaBufsChanged();
    void displayedEdgeDistanceChanged();

protected:
    bool event(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateCompositorEffects();
    [[nodiscard]] CornerShape cornerShape() const;
    /// Whether the blur region is the reported fill rather than the panel rect.
    [[nodiscard]] bool blursFill() const;
    /// Whether the background style needs KWin's blur.
    [[nodiscard]] bool blursBehind() const;
    /// Depth the in-scene tooltip needs past the panel.
    [[nodiscard]] int tooltipReserve() const;
    /// Never let a drag end as Move: its source may then delete the files.
    void keepDragCopyOnly(QEvent *event);

    /// Changes with every event of a drag from outside.
    int m_dragEvent = 0;
    void handleScreenChanged(QScreen *newScreen);
    void handleScreenGeometryChanged();
    /// Recreate the layer surface, which the compositor may have destroyed.
    void recreateSurface();

    /// Whether the gap is currently measured from panels (setting on and KWin scripting available).
    [[nodiscard]] bool isPanelRelative() const;
    /// Recompute the panel inset for this dock's output and edge.
    void refreshPanelInset();

private Q_SLOTS:
    void handleScreenLockChanged(bool active);

private:
    std::unique_ptr<DockPlatform> m_platform;
    WindowHider *m_hider;
    MaterialBackdrop *m_material;
    bool m_shown = true;
    bool m_importsDmaBufs = false;
    bool m_recreating = false;
    bool m_awaitingPanels = false; // not shown yet, see initialize()
    KremaSettings *m_settings = nullptr;
    ScreenSettings *m_screenSettings = nullptr;
    DockVisibilityController *m_visibilityController = nullptr;
    std::unique_ptr<PointerFocusTracker> m_pointerFocusTracker;
    TaskIconProvider *m_iconProvider = nullptr;
    int m_iconCacheVersion = 0;
    int m_sideTooltipReserve = 0;
    int m_appliedIconShadow = 0; // iconShadowOverflow() at the last updateSize()
    qreal m_appliedZoomFactor = 0; // maxZoomFactor() at the last updateSize()
    /// Length of the dock's surface: what the compositor granted beside the
    /// panels on the other edges, or until then the length of the screen.
    [[nodiscard]] int surfaceLength() const;
    /// The part of it, around its middle, that is clear of those panels: a dock
    /// that ignores their reservations reaches under them.
    [[nodiscard]] int clearLength() const;
    /// The surface keeps the whole length and reaches under those panels.
    [[nodiscard]] bool ignoresPanels() const;
    /// Watch those panels only for a dock that they could make too long.
    void watchPanelsForFit();
    [[nodiscard]] int fittedIconSize() const;
    void fitIcons();
    /// Restore the depth of the last updateSize() if the compositor left the
    /// surface with another one.
    void checkDepth();
    void endPanelWait();

    // Set once it was needed, see watchPanelsForFit().
    std::shared_ptr<KWinPanelWatcher> m_fitWatcher;
    int m_iconSize = 0;
    int m_grantedLength = 0; // 0: not known yet
    int m_fitLength = 0;
    int m_askedDepth = 0; // of the last updateSize()
    bool m_depthCheckPending = false;
    bool m_depthRestored = false; // see checkDepth(); once for each edge and m_askedDepth
    bool m_fitScheduled = false;
    bool m_fitHeld = false;
    int m_rowSlots = 0;
    int m_rowSpacing = 0;
    QList<int> m_rowDividers;
    int m_rowEndPadding = s_padding;
    DockPlatform::Edge m_edge = DockPlatform::Edge::Bottom;
    std::shared_ptr<KWinPanelWatcher> m_panelWatcher;
    /// Set while Krema draws the material, which needs the place of the surface.
    std::shared_ptr<KWinPanelWatcher> m_placeWatcher;
    QMetaObject::Connection m_screenGeometryConnection;
    PanelInset m_panelInset;
    int m_surfaceFloatingPadding = -1;
    qreal m_displayedEdgeDistance = 0;
    std::unique_ptr<DragLayer> m_dragLayer;
    QRectF m_fillRect;
    qreal m_fillRadius = 0;
    bool m_blurred = false;

    static constexpr int s_padding = 8;
    /// Minimum tooltip reserve; covers the tooltip height above/below a horizontal panel.
    static constexpr int s_tooltipReserve = 36;
};

} // namespace krema
