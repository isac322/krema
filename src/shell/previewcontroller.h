// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <memory>

#include <QModelIndex>
#include <QObject>
#include <QRectF>
#include <QRegion>
#include <QTimer>
#include <QUrl>
#include <QVariant>

#include "models/mediasession.h"

class KremaSettings;
class QQuickView;

namespace krema
{

class DockModel;
class DockView;

/**
 * Manages the preview popup window lifecycle.
 *
 * Creates a separate layer-shell overlay surface (full-width, transparent)
 * for showing PipeWire window thumbnails when hovering dock items.
 * Handles position calculation, hover transition logic, and input region.
 *
 * Preview keyboard navigation is driven from the dock surface — the dock
 * holds keyboard interactivity and forwards key events via Q_INVOKABLE methods.
 * This avoids unreliable focus transfer between layer-shell surfaces.
 */
class PreviewController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool visible READ isVisible NOTIFY visibleChanged)
    Q_PROPERTY(int parentIndex READ parentIndex NOTIFY parentIndexChanged)
    Q_PROPERTY(QModelIndex rootModelIndex READ rootModelIndex NOTIFY parentIndexChanged)
    Q_PROPERTY(bool isGrouped READ isGrouped NOTIFY parentIndexChanged)
    Q_PROPERTY(QVariantList windowIds READ windowIds NOTIFY parentIndexChanged)
    Q_PROPERTY(QString appName READ appName NOTIFY parentIndexChanged)
    Q_PROPERTY(qreal contentX READ contentX NOTIFY positionChanged)
    Q_PROPERTY(qreal contentY READ contentY NOTIFY positionChanged)
    Q_PROPERTY(qreal contentWidth READ contentWidth NOTIFY contentSizeChanged)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY contentSizeChanged)

    /// The largest popup, along and away from the dock, that fits on screen.
    Q_PROPERTY(qreal maxContentLength READ maxContentLength NOTIFY availableSizeChanged)
    Q_PROPERTY(qreal maxContentDepth READ maxContentDepth NOTIFY availableSizeChanged)
    /// Distance of the popup's near side from the dock's screen edge.
    Q_PROPERTY(qreal popupDistance READ popupDistance NOTIFY popupDistanceChanged)

    // Preview keyboard navigation state (driven from dock)
    Q_PROPERTY(bool previewKeyboardActive READ isPreviewKeyboardActive NOTIFY previewKeyboardActiveChanged)
    /// Media controls of the previewed application.
    Q_PROPERTY(krema::MediaSession *media READ media CONSTANT)
    /// Whether KWin blurs what is behind the popup (Acrylic and Liquid Glass).
    Q_PROPERTY(bool frosted READ isFrosted NOTIFY frostedChanged)
    /// Room for the popup's shadow between it and the surface's edge at the dock.
    Q_PROPERTY(int shadowRoom READ shadowRoom CONSTANT)
    /// Centre of the previewed icon along the dock (surface-local).
    Q_PROPERTY(qreal itemCenter READ itemCenter NOTIFY positionChanged)
    /// How far the popup is from its place at the dock, to stay under the pointer.
    Q_PROPERTY(qreal lift READ lift NOTIFY positionChanged)
    /// The windows are a list, one below the other. Set by the popup.
    Q_PROPERTY(bool listed MEMBER m_listed NOTIFY listedChanged)
    Q_PROPERTY(int focusedThumbnailIndex READ focusedThumbnailIndex NOTIFY focusedThumbnailIndexChanged)

public:
    explicit PreviewController(DockModel *model, DockView *dockView, KremaSettings *settings, QObject *parent = nullptr);
    ~PreviewController() override;

    /// Create the preview QQuickView and configure layer-shell.
    void initialize();

    [[nodiscard]] bool isVisible() const;
    [[nodiscard]] int parentIndex() const;
    [[nodiscard]] QModelIndex rootModelIndex() const;
    [[nodiscard]] bool isGrouped() const;
    [[nodiscard]] QVariantList windowIds() const;
    [[nodiscard]] QString appName() const;
    [[nodiscard]] qreal contentX() const;
    [[nodiscard]] qreal contentY() const;
    [[nodiscard]] qreal contentWidth() const;
    [[nodiscard]] qreal contentHeight() const;
    [[nodiscard]] qreal maxContentLength() const;
    [[nodiscard]] qreal maxContentDepth() const;
    [[nodiscard]] qreal popupDistance() const;

    [[nodiscard]] bool isPreviewKeyboardActive() const;
    [[nodiscard]] int focusedThumbnailIndex() const;
    [[nodiscard]] MediaSession *media() const;
    [[nodiscard]] bool isFrosted() const;
    [[nodiscard]] int shadowRoom() const;
    [[nodiscard]] qreal itemCenter() const;
    [[nodiscard]] qreal lift() const;

    /// Show preview for the task at @p index, positioned near the icon.
    /// @p itemGlobalPos is the icon's global X (horizontal) or Y (vertical),
    /// as returned by QML mapToGlobal(); it is converted to dock-surface-local
    /// coordinates by subtracting the dock window's position.
    /// @p itemExtent is the icon's width (horizontal) or height (vertical).
    Q_INVOKABLE void showPreview(int index, qreal itemGlobalPos, qreal itemExtent);

    /// Reconfigure preview surface anchors/margins after edge change.
    void updateEdge();

    /// The dock laid out its items anew: follow the previewed one (arguments as
    /// for showPreview()). Returns false and stays under a pointer on the popup.
    Q_INVOKABLE bool movePreview(qreal itemGlobalPos, qreal itemExtent);

    /// Keep parentIndex on the previewed item when dock items shift; close the
    /// popup when the item is gone.
    Q_INVOKABLE void followItem();

    /// Hide the preview immediately.
    Q_INVOKABLE void hidePreview();
    /// Hide the preview after a delay (for dock→preview mouse transition).
    Q_INVOKABLE void hidePreviewDelayed();

    /// Cancel a pending delayed hide (mouse entered preview).
    Q_INVOKABLE void cancelHide();

    /// Update whether the mouse is hovering the preview surface.
    Q_INVOKABLE void setPreviewHovered(bool hovered);

    /// Hold the preview hidden while the dock context menu is open: hides it
    /// now and ignores showPreview() until released. Releasing only clears
    /// the hold; QML re-shows the preview through its normal hover pipeline.
    void setHeld(bool held);

    /// Update the content size from QML (after layout). While the pointer is on
    /// the popup, @p along (contentX or contentY) and @p lift are where it goes
    /// so that the window under the pointer stays there, and the popup keeps
    /// the room it gave up until the pointer leaves.
    Q_INVOKABLE void setContentSize(qreal width, qreal height, qreal along, qreal lift);

    /// Where the popup's panel is drawn at the moment, for the blurred region;
    /// empty for none.
    Q_INVOKABLE void setPanelRect(const QRectF &rect);

    /// Corner radius of the popup, for the blurred region.
    Q_INVOKABLE void setCornerRadius(qreal radius);

    // --- Preview keyboard navigation (called from dock key handler) ---

    /// Start keyboard navigation in the preview (focus first thumbnail).
    Q_INVOKABLE void startPreviewKeyboardNav();

    /// End keyboard navigation in the preview.
    Q_INVOKABLE void endPreviewKeyboardNav();

    /// Navigate preview thumbnails by delta (-1 = left, +1 = right).
    Q_INVOKABLE void navigatePreviewThumbnail(int delta);

    /// Activate the currently focused preview thumbnail window.
    Q_INVOKABLE void activatePreviewThumbnail();

    /// Close the currently focused preview thumbnail window.
    Q_INVOKABLE void closePreviewThumbnail();

    /// Get the number of preview thumbnails.
    Q_INVOKABLE int previewThumbnailCount() const;

    /// Get the title of the currently focused thumbnail (for screen reader).
    Q_INVOKABLE QString focusedThumbnailTitle() const;

    /// Get whether the focused thumbnail is active/minimized (for screen reader).
    Q_INVOKABLE bool focusedThumbnailIsActive() const;
    Q_INVOKABLE bool focusedThumbnailIsMinimized() const;

    /// Set the hide delay timer interval (from settings).
    void setHideDelay(int ms);

Q_SIGNALS:
    void visibleChanged(bool visible);
    /// The focused thumbnail's window was chosen; the popup is about to close.
    void thumbnailChosen(int thumbnail);
    void parentIndexChanged();
    void positionChanged();
    void availableSizeChanged();
    void popupDistanceChanged();
    void contentSizeChanged();
    void previewKeyboardActiveChanged();
    void focusedThumbnailIndexChanged();
    void frostedChanged();
    void listedChanged();

private:
    void setItemGeometry(qreal globalPos, qreal extent);
    void updateInputRegion();
    /// Blur behind the popup's panel if the dock style has a blurred one.
    void updateFrost();
    void applyEdgeLayout();
    void refreshPopupGeometry();

    void recalcContentPosition();
    [[nodiscard]] bool isVertical() const;
    void doShow();
    void doHide();

    /// Get the model index for the currently focused thumbnail.
    void focusThumbnail(int index);
    /// The windows in the popup, in its order.
    [[nodiscard]] QList<QModelIndex> shownWindows() const;
    [[nodiscard]] QModelIndex focusedThumbnailModelIndex() const;

    DockModel *m_model;
    DockView *m_dockView;
    KremaSettings *m_settings;
    std::unique_ptr<QQuickView> m_previewView;
    QRegion m_inputRegion;
    QRegion m_blurRegion;
    QRectF m_panelRect;
    qreal m_cornerRadius = 0;
    bool m_listed = false;
    bool m_frosted = false;
    MediaSession *m_media;

    bool m_visible = false;
    bool m_previewHovered = false;
    bool m_held = false;
    int m_parentIndex = -1; ///< current row of the previewed item
    QVariantList m_windowIds; ///< its windows, which identify it
    QUrl m_launcher; ///< identifies it while it has no window

    qreal m_contentX = 0;
    qreal m_contentY = 0;
    qreal m_contentWidth = 280;
    qreal m_contentHeight = 200;
    /// How far the popup is from its place at the dock.
    qreal m_lift = 0;
    /// What the popup covered since the pointer came onto it and it changed
    /// its size: x and width along the dock, height away from it. Else null.
    QRectF m_occupied;
    qreal m_maxContentLength = 0;
    qreal m_maxContentDepth = 0;
    qreal m_popupDistance = 0;
    qreal m_itemPos = 0; // icon position in dock-surface-local coordinates
    qreal m_itemExtent = 0;

    // Preview keyboard navigation state
    bool m_previewKeyboardActive = false;
    int m_focusedThumbnailIndex = -1;
    QString m_focusedWindow;

    QTimer m_hideTimer;
};

} // namespace krema
