// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

// Test doubles for the C++-backed QML modules Krema's QML imports.
//
// Only types that cannot be expressed in plain QML live here:
//  - org.kde.taskmanager AbstractTasksModel (QML needs its role *enum*),
//  - a QAbstractItemModel standing in for DockModel.tasksModel
//    (Repeater model + index()/data()/makeModelIndex()),
//  - org.kde.pipewire PipeWireSourceItem (a QQuickItem),
//  - ZoomLayoutEngine: DockView.zoomLayout() on the production
//    krema::computeDockZoom, so the DockView mock lays out zoom exactly as
//    the app does.
// The com.bhyoo.krema singletons are plain QML files under mocks/.

#include "models/foldercontents.h"
#include "models/folderstacks.h"

#include <QAnimationDriver>
#include <QList>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardItemModel>
#include <QTemporaryDir>
#include <QVariantMap>

class KremaSettings;

namespace KremaQmlTest
{

// Mirrors the role names of the Plasma task model that Krema's QML reads,
// plus a few mock-only roles (IconName, IsOnCurrentDesktop) that back the
// per-index DockModel lookups. Values are internal to the test double.
class MockAbstractTasksModel : public QObject
{
    Q_OBJECT
public:
    enum AdditionalRoles {
        AppId = Qt::UserRole + 1,
        IsWindow,
        IsGroupParent,
        IsStartup,
        IsLauncher,
        IsActive,
        IsMinimized,
        IsDemandingAttention,
        ChildCount,
        WinIdList,
        LauncherUrl,
        LauncherUrlWithoutIcon,
        IconName,
        IsOnCurrentDesktop,
        VirtualDesktops,
        IsOnAllVirtualDesktops,
        ChatUnreadState,
        ChatMentionCount,
        Geometry,
    };
    Q_ENUM(AdditionalRoles)
};

// Stand-in for the runtime TasksModel as exposed via DockModel.tasksModel.
// Rows are populated from QML with role-name keyed maps, e.g.
//   tasksModel.addTask({ display: "Dolphin", IsWindow: true, ChildCount: 2 })
class MockTasksModel : public QStandardItemModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int activateRequests READ activateRequests NOTIFY requestsChanged)
    Q_PROPERTY(int closeRequests READ closeRequests NOTIFY requestsChanged)
    Q_PROPERTY(int lastRequestRow READ lastRequestRow NOTIFY requestsChanged)
    Q_PROPERTY(int lastRequestChild READ lastRequestChild NOTIFY requestsChanged)

public:
    explicit MockTasksModel(QObject *parent = nullptr);

    QHash<int, QByteArray> roleNames() const override;
    /// Like TaskManager::TasksModel, answers for some task when the index is invalid.
    QVariant data(const QModelIndex &index, int role) const override;

    int count() const;
    int activateRequests() const;
    int closeRequests() const;
    int lastRequestRow() const;
    int lastRequestChild() const;

    Q_INVOKABLE int addTask(const QVariantMap &roles);
    Q_INVOKABLE int addChildTask(int parentRow, const QVariantMap &roles);
    Q_INVOKABLE void removeChildTask(int parentRow, int childRow);
    Q_INVOKABLE void setTaskData(int row, const QString &roleName, const QVariant &value);
    Q_INVOKABLE void removeTask(int row);
    Q_INVOKABLE void reset();
    // Role lookup by name, used by the QML DockModel mock.
    Q_INVOKABLE QVariant get(int row, const QString &roleName, int childRow = -1) const;

    // TasksModel API used by Krema's QML.
    Q_INVOKABLE QModelIndex makeModelIndex(int row, int childRow = -1) const;
    Q_INVOKABLE void requestActivate(const QModelIndex &index);
    Q_INVOKABLE void requestClose(const QModelIndex &index);

Q_SIGNALS:
    void countChanged();
    void requestsChanged();

private:
    int roleForName(const QString &name) const;
    void applyRoles(QStandardItem *item, const QVariantMap &roles) const;
    void recordRequest(const QModelIndex &index);

    QHash<int, QByteArray> m_roleNames;
    int m_activateRequests = 0;
    int m_closeRequests = 0;
    int m_lastRequestRow = -1;
    int m_lastRequestChild = -1;
};

class MockScreencastingRequest : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString uuid READ uuid WRITE setUuid NOTIFY uuidChanged)
    Q_PROPERTY(quint32 nodeId READ nodeId NOTIFY nodeIdChanged)
public:
    using QObject::QObject;
    QString uuid() const
    {
        return m_uuid;
    }
    void setUuid(const QString &uuid);
    quint32 nodeId() const
    {
        return 0;
    }
Q_SIGNALS:
    void uuidChanged();
    void nodeIdChanged();

private:
    QString m_uuid;
};

class MockPipeWireSourceItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(quint32 nodeId MEMBER m_nodeId NOTIFY nodeIdChanged)
    Q_PROPERTY(bool allowDmaBuf MEMBER m_allowDmaBuf NOTIFY allowDmaBufChanged)
    Q_PROPERTY(QSize streamSize MEMBER m_streamSize CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)
    Q_PROPERTY(int state READ state NOTIFY stateChanged)
public:
    using QQuickItem::QQuickItem;
    bool ready() const
    {
        return m_ready;
    }
    Q_INVOKABLE void setReady(bool ready)
    {
        if (ready != m_ready) {
            m_ready = ready;
            Q_EMIT readyChanged();
        }
    }
    int state() const
    {
        return 0;
    }
Q_SIGNALS:
    void nodeIdChanged();
    void allowDmaBufChanged();
    void readyChanged();
    void stateChanged();

private:
    quint32 m_nodeId = 0;
    bool m_allowDmaBuf = false;
    QSize m_streamSize;
    bool m_ready = false;
};

// Production DockView::zoomLayout() without the window: same arguments, same
// result map (scales, offsets, leadingGrowth, trailingGrowth).
class ZoomLayoutEngine : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE int surfaceHeight(int iconSize, int padding, qreal maxZoomFactor, int tooltipReserve, int floatingPadding) const;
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
};

// The settings behind the real MenuLayout.
class MenuStore : public QObject
{
    Q_OBJECT
public:
    explicit MenuStore(KremaSettings *settings);
    Q_INVOKABLE void reset();

private:
    KremaSettings *m_settings;
};

// Plasma's animation speed: writes the durations of Kirigami.Units, which are
// read-only in QML.
class AnimationSpeed : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    Q_INVOKABLE void set(int shortDuration, int longDuration);
};

// Moves the animations on by 16 ms with each frame, however long it took. On the
// clock, two animations that begin in one frame are apart on a busy machine: the
// first already runs while the frame is still being laid out.
class FrameClock : public QAnimationDriver
{
    Q_OBJECT

public:
    using QAnimationDriver::QAnimationDriver;

    /// Until stopFollowing(), with the frames of the window that shows @p item.
    Q_INVOKABLE void follow(QQuickItem *item);
    Q_INVOKABLE void stopFollowing();

    void advance() override;
    [[nodiscard]] qint64 elapsed() const override;

Q_SIGNALS:
    void ticked();

protected:
    void start() override;

private:
    QPointer<QQuickWindow> m_window;
    qint64 m_elapsed = 0;
};

// The production model of a folder popup on a temporary folder.
class TestFolder : public krema::FolderContents
{
    Q_OBJECT

public:
    using FolderContents::FolderContents;

    // Fill a new folder with empty files, or folders where a name ends with a
    // slash, and open it.
    Q_INVOKABLE void fill(const QStringList &names);
    // As another application does while the folder is open.
    Q_INVOKABLE void addFile(const QString &name);
    Q_INVOKABLE void openMissing();

private:
    std::unique_ptr<QTemporaryDir> m_dir;
};

// The production entries, but what is dropped is only written down.
class TestStacks : public krema::FolderStacks
{
    Q_OBJECT
    Q_PROPERTY(QVariantList calls READ calls WRITE setCalls NOTIFY callsChanged)

public:
    using FolderStacks::FolderStacks;

    Q_INVOKABLE void fill(const QStringList &entries);
    Q_INVOKABLE QStringList list() const;
    Q_INVOKABLE void add(const QList<QUrl> &urls, int row);
    Q_INVOKABLE void drop(const QString &key, const QList<QUrl> &urls, bool copy);
    [[nodiscard]] QVariantList calls() const;
    void setCalls(const QVariantList &calls);

Q_SIGNALS:
    void callsChanged();

private:
    QVariantList m_calls;
};

void registerMockTypes();

} // namespace KremaQmlTest
