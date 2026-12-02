// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QImage>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QUrl>

#include <memory>

class QQuickView;

namespace krema
{

class DockView;

/**
 * The open folder stack (macOS Dock stacks): a Fan, Grid or List view in its
 * own layer-shell overlay surface above the dock.
 *
 * The surface covers the screen beside the dock while open, so a click
 * anywhere outside the stack closes it (as in macOS) while the dock itself
 * stays interactive. It takes the keyboard while open (Escape closes).
 */
class StackPopupController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool visible READ isVisible NOTIFY visibleChanged)
    Q_PROPERTY(QObject *contents READ contents NOTIFY openedChanged)
    Q_PROPERTY(QString title READ title NOTIFY openedChanged)
    Q_PROPERTY(int view READ view NOTIFY openedChanged)
    Q_PROPERTY(int sectionRow READ sectionRow NOTIFY openedChanged)
    Q_PROPERTY(qreal anchorX READ anchorX NOTIFY tileChanged)
    Q_PROPERTY(qreal anchorY READ anchorY NOTIFY tileChanged)
    Q_PROPERTY(qreal tileExtent READ tileExtent NOTIFY tileChanged)
    /// Depth of the dock's bar from the screen edge (floating gap included).
    /// The surface covers it too, so a closing fan can sink into its tile, but
    /// takes no input there: the dock stays clickable.
    Q_PROPERTY(int dockExtent READ dockExtent NOTIFY openedChanged)
    /// Set by the popup while it animates closed (the tile drops its chevron
    /// at once, as in macOS).
    Q_PROPERTY(bool collapsing READ isCollapsing WRITE setCollapsing NOTIFY collapsingChanged)

public:
    explicit StackPopupController(DockView *dockView, QObject *parent = nullptr);
    ~StackPopupController() override;

    [[nodiscard]] bool isVisible() const;
    [[nodiscard]] QObject *contents() const;
    [[nodiscard]] QString title() const;
    /// SectionItemsModel::FolderView as chosen in the menu (Automatic is
    /// resolved by the QML, which knows how many items fit in a fan).
    [[nodiscard]] int view() const;
    [[nodiscard]] int sectionRow() const;
    [[nodiscard]] qreal anchorX() const;
    [[nodiscard]] qreal anchorY() const;
    [[nodiscard]] qreal tileExtent() const;
    [[nodiscard]] int dockExtent() const;
    [[nodiscard]] bool isCollapsing() const;
    void setCollapsing(bool collapsing);

    /// Open the stack of trailing-section row @p sectionRow, whose tile is
    /// centred at global (@p globalX, @p globalY) with size @p extent.
    /// @p contents is its FolderContentsModel; @p view a FolderView. Opening
    /// the stack that is already open closes it (clicking the tile again).
    Q_INVOKABLE void toggle(int sectionRow, QObject *contents, const QString &title, int view, qreal globalX, qreal globalY, qreal extent);
    Q_INVOKABLE void close();
    /// The open stack's tile moved or resized (dock magnification): same
    /// arguments as toggle().
    Q_INVOKABLE void updateTile(qreal globalX, qreal globalY, qreal extent);

    /// Contents of a subfolder, for navigating inside the Grid view. Owned by
    /// the controller and released when the stack closes.
    Q_INVOKABLE QObject *subfolderContents(const QUrl &url, int sortOrder);

    /// Open the item at @p row of @p contents (a FolderContentsModel) and close.
    Q_INVOKABLE void openItem(QObject *contents, int row);
    /// Open @p url (the folder itself) in the file manager and close.
    Q_INVOKABLE void openInFileManager(const QUrl &url);

    /// Apply the dock's background effects (blur/contrast, per its style)
    /// behind @p shapes, rounded rectangles as the dock's own: each a map of
    /// cx, cy (centre, surface coordinates), width, height, radius and
    /// rotation (degrees), or a polygon given as "points" (the panel's
    /// arrow). An empty list removes them.
    Q_INVOKABLE void setBlurShapes(const QVariantList &shapes);

    /// While an item is dragged out of the stack, let the pointer through to
    /// the windows below (the drop targets); the stack stays mapped, as the
    /// drag's source, until the drag ends.
    Q_INVOKABLE void setPassThrough(bool passThrough);

    /// Drag @p url out of the stack (to a folder, the desktop, an app...).
    /// @p image, the grabbed item, follows the pointer as the drag's icon,
    /// held at @p hotSpot (logical pixels from its top-left corner), as the
    /// dock's own icons do. Emits fileDragFinished when the drag ends.
    Q_INVOKABLE void startFileDrag(const QUrl &url, const QImage &image, QPointF hotSpot);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void fileDragFinished();
    void visibleChanged();
    void openedChanged();
    /// Ask the popup to animate closed (it calls close() when done).
    void closeRequested();
    /// Ask a collapsing popup to open again from where it is.
    void reopenRequested();
    void tileChanged();
    void collapsingChanged();

private:
    void ensureView();
    void syncScreen();
    void applyEdgeLayout();
    void setTile(qreal globalX, qreal globalY, qreal extent);

    QPointer<DockView> m_dockView;
    std::unique_ptr<QQuickView> m_view;
    QPointer<QObject> m_contents;
    QList<QObject *> m_subContents;
    QString m_title;
    int m_viewMode = 0;
    int m_sectionRow = -1;
    qreal m_anchorX = 0;
    qreal m_anchorY = 0;
    qreal m_tileExtent = 0;
    int m_dockExtent = 0;
    bool m_visible = false;
    bool m_collapsing = false;
    bool m_fileDragging = false;
};

} // namespace krema
