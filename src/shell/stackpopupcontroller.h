// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockpopup.h"
#include "models/foldercontents.h"

#include <QImage>
#include <QJSValue>
#include <QList>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QUrl>

namespace krema
{

class DockModel;

/**
 * The popup of one dock that shows a folder as a fan, a grid or a list.
 *
 * Its surface spans the screen beside the dock, so that the popup can change its
 * size with the folder without a step; only the popup itself takes input.
 * While it is closed nothing is read, watched or kept.
 */
class StackPopupController : public DockPopup
{
    Q_OBJECT

    /// DockModel::itemId() of the folder, empty while closed.
    Q_PROPERTY(QString itemId READ itemId NOTIFY itemChanged)
    /// FolderStacks::View as the user chose it.
    Q_PROPERTY(int view READ stackView NOTIFY itemChanged)
    Q_PROPERTY(krema::FolderContents *contents READ contents CONSTANT)
    /// Largest popup that fits on the screen.
    Q_PROPERTY(QSize room READ room NOTIFY roomChanged)
    /// Centre of the folder's icon along the dock, in the popup surface.
    Q_PROPERTY(qreal anchor READ anchor NOTIFY itemChanged)

public:
    StackPopupController(DockView *dockView, DockModel *model, DockContextMenu *contextMenu, QObject *parent = nullptr);
    ~StackPopupController() override;

    [[nodiscard]] QString itemId() const;
    [[nodiscard]] int stackView() const;
    [[nodiscard]] FolderContents *contents() const;
    [[nodiscard]] QSize room() const;
    [[nodiscard]] qreal anchor() const;

    /// Show the folder with this DockModel::itemId(), whose icon is centred at
    /// @p center along the dock, in dock surface coordinates.
    Q_INVOKABLE void show(const QString &itemId, qreal center);
    /// Go into the folder or open the file with this FolderContents::token().
    /// Nothing happens if another file is there by now.
    Q_INVOKABLE void activate(const QString &token);
    Q_INVOKABLE void openInFileManager();

    /// Drag the file with this FolderContents::token() out of the popup, unless
    /// another file is there by now. @p picture follows the pointer, held at
    /// @p hotSpot. The popup closes when the drag ends.
    Q_INVOKABLE void dragOut(const QString &token, const QImage &picture, QPointF hotSpot);
    /// What is dragged out of the popup of any dock now. The dock knows its own
    /// files without asking itself for them.
    Q_INVOKABLE QList<QUrl> draggedUrls() const;
    /// They were dropped on this dock: call @p act with them, unless another file
    /// has taken the name since the drag began. Call from the drop handler.
    Q_INVOKABLE void releaseDragged(const QJSValue &act);

Q_SIGNALS:
    /// The file is on its way: get out of the way of what is below.
    void dragStarted();
    void itemChanged();
    void roomChanged();

protected:
    void prepare() override;
    void closing() override;
    void setRoom(const QSize &room) override;
    [[nodiscard]] QRect inputRect() const override;

private:
    /// Open @p path, then close the popup, unless it shows another folder by then.
    void openAndClose(const QString &path, const std::optional<FileId> &chosen = {});

    DockView *m_dockView;
    DockModel *m_model;
    FolderContents *m_contents;
    QString m_itemId;
    int m_showing = 0; ///< counts the times it was shown
    int m_view = 0;
    qreal m_anchor = 0;
    QSize m_room;
};

} // namespace krema
