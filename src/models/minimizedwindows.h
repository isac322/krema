// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockitemsmodel.h"
#include "dockitemsource.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPointer>
#include <QQuickImageProvider>
#include <QRectF>
#include <QStringList>
#include <QTimer>

namespace krema
{

/**
 * Minimized windows, one item each, in the order they were minimized.
 *
 * An item shows a still picture of its window. The docks take the pictures,
 * one window at a time (see captureWindow); they are kept here, for all docks,
 * for as long as the item shows its window. There is none of a window that is
 * hidden from screencasts or belongs to another activity.
 *
 * The item of a window that is minimized no more stays as an empty place: the
 * compositor's animation flies out of it, and nothing moves under a pointer
 * that is on the dock.
 */
class MinimizedWindows : public DockItemSource
{
    Q_OBJECT
    Q_PROPERTY(bool enabled READ isEnabled NOTIFY enabledChanged)
    /// Window (UUID) whose picture is wanted now, or empty.
    Q_PROPERTY(QString captureWindow READ captureWindow NOTIFY captureChanged)
    /// Number of the wish for captureWindow; the answer carries it.
    Q_PROPERTY(int captureSerial READ captureSerial NOTIFY captureChanged)
    /// The dock, as passed to setDock(), that is to take it.
    Q_PROPERTY(QObject *captureDock READ captureDock NOTIFY captureChanged)
    /// Longest side of the pictures in pixels.
    Q_PROPERTY(int pictureSize READ pictureSize NOTIFY pictureSizeChanged)

public:
    static constexpr int PictureRole = DockItemsModel::IsTrashRole + 0x30; ///< image URL, empty without a picture
    static constexpr int AppIconRole = PictureRole + 1; ///< icon name of the window's application
    static constexpr int AspectRole = PictureRole + 2; ///< width / height of the window
    static constexpr int LeavingRole = PictureRole + 3; ///< the item is only an empty place

    explicit MinimizedWindows(QObject *parent = nullptr);

    /// The windows, one row each with the roles of the Plasma task model, or
    /// null to show none. Not owned.
    void setWindows(QAbstractItemModel *windows);
    [[nodiscard]] QAbstractItemModel *windows() const;
    [[nodiscard]] bool isEnabled() const;

    void setCurrentActivity(const QString &activity);

    /// Items in the dock besides these.
    void setOtherItems(int count);

    /// A dock on the screen. It has room for @p capacity items altogether, draws
    /// pictures of @p pixels at most, and wants the places of leaving items
    /// kept for @p flight ms, or longer while the pointer @p holds them.
    Q_INVOKABLE void setDock(QObject *dock, int capacity, int pixels, int flight, bool holds);
    Q_INVOKABLE void removeDock(QObject *dock);

    /// Whether another window would get an item. Without room windows keep to
    /// the icon of their application.
    [[nodiscard]] bool hasRoom() const;
    /// Whether @p window has a place here, also an empty one.
    [[nodiscard]] bool hasPlace(const QString &window) const;
    /// Whether @p window is shown here, minimized.
    [[nodiscard]] bool isShown(const QString &window) const;

    [[nodiscard]] QString captureWindow() const;
    [[nodiscard]] int captureSerial() const;
    [[nodiscard]] QObject *captureDock() const;
    [[nodiscard]] int pictureSize() const;
    /// Answers to the wish with the number @p capture, ignored when that is
    /// over: the picture of captureWindow, or that there is none to get.
    Q_INVOKABLE void setPicture(int capture, const QImage &picture);
    Q_INVOKABLE void skipPicture(int capture);
    /// Picture with the number @p serial, see PictureRole.
    [[nodiscard]] QImage picture(int serial) const;

    /// Where the picture of a window with @p aspect stands in the icon square.
    Q_INVOKABLE static QRectF frame(const QRectF &icon, qreal aspect);
    /// Corner radius of a picture whose longest side is @p length.
    Q_INVOKABLE static qreal cornerRadius(qreal length);

    /// Width / height of the window at @p window, a row of a task model.
    [[nodiscard]] static qreal aspectOf(const QModelIndex &window);
    /// Remember for which proportions the minimize target of a window was published.
    void setPublished(const QString &window, qreal aspect);
    [[nodiscard]] static QString windowId(const QModelIndex &window);
    /// Row of @p window in windows(); invalid when it is gone.
    [[nodiscard]] QModelIndex windowIndex(const QString &window) const;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    [[nodiscard]] QString kind() const override;
    [[nodiscard]] Section section() const override;
    [[nodiscard]] QString key(int row) const override;
    /// None: the face shows it.
    [[nodiscard]] QString iconName(int row) const override;
    [[nodiscard]] QUrl face() const override;
    bool open(int row) override;
    void addActions(QMenu *menu, int row) override;

Q_SIGNALS:
    void enabledChanged();
    void captureChanged();
    void pictureSizeChanged();
    void hasRoomChanged();
    /// A window changed its proportions since its target was published.
    void targetsOutdated();

private:
    /// What data() tells of a window. Not looked up there: QML also reads it
    /// while the dock's task model reports a change that windows() has yet to
    /// hear of, and a TasksModel must not be read then.
    struct Facts {
        QString title;
        QString icon;
        QVariant desktops;
        QVariant onAllDesktops;

        bool operator==(const Facts &) const = default;
    };
    struct Tile {
        QString window;
        Facts facts;
        qreal aspect = 0;
        QImage picture;
        int serial = 0;
        bool pictured = false; ///< mayPicture() at the last look
        bool leaving = false;
        QDeadlineTimer leaves;
    };
    struct Dock {
        QObject *dock = nullptr;
        int capacity = 0;
        int pixels = 0;
        int flight = 0;
        bool holds = false;

        bool operator==(const Dock &) const = default;
    };

    void onDataChanged(const QModelIndex &first, const QModelIndex &last, const QList<int> &roles);
    /// Compare with the windows once their models have settled: they and the
    /// dock's task model hear of a change one after the other.
    void scheduleSync();
    void sync();
    [[nodiscard]] int room() const;
    [[nodiscard]] int rowOf(const QString &window) const;
    [[nodiscard]] static Facts factsOf(const QModelIndex &window);
    /// Whether the content of @p window, a row of windows(), may be seen in the dock now.
    [[nodiscard]] bool mayPicture(const QModelIndex &window) const;
    /// Drop or take the picture of the item @p row after mayPicture() may have changed.
    void updatePicture(int row);
    void dropPicture(int row);
    void wantPicture(const QString &window);
    void updateCapture();
    /// Nothing for a window that is open again.
    void activate(const QString &window) const;
    void close(const QString &window) const;

    QPointer<QAbstractItemModel> m_windows;
    QList<Tile> m_tiles;
    QStringList m_minimized; ///< all minimized windows, the oldest first
    QList<Dock> m_docks;
    QHash<QString, qreal> m_published;
    QStringList m_wanted; ///< windows without a current picture
    QString m_currentActivity;
    QString m_captureWindow;
    QObject *m_captureDock = nullptr;
    int m_captureSerial = 0;
    int m_pictureSize = 0;
    int m_serial = 0;
    int m_others = 0;
    bool m_hasRoom = false;
    bool m_syncPending = false;
    QTimer m_timer; ///< for the next leaving item; stopped otherwise
};

/// Serves "image://window/<serial>", see MinimizedWindows::PictureRole, and
/// "image://window/plate/<aspect>", the shape of such a picture in its square.
class WindowPictureProvider : public QQuickImageProvider
{
public:
    explicit WindowPictureProvider(const MinimizedWindows *windows);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    QPointer<const MinimizedWindows> m_windows;
};

} // namespace krema
