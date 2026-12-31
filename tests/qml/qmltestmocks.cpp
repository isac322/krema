// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "qmltestmocks.h"

#include "config/decorations.h"
#include "config/menulayout.h"
#include "krema.h"

#include "style/iconshadow.h"
#include "utils/pointerglide.h"
#include "utils/surfacegeometry.h"
#include "utils/zoomlayoutvariant.h"

#include <Kirigami/Platform/Units>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QMetaEnum>
#include <QQmlEngine>

namespace KremaQmlTest
{

namespace
{
constexpr int IsBackgroundRole = Qt::UserRole + 0x1100;
// As in krema::DockItemsModel.
constexpr int ExtraKindRole = Qt::UserRole + 0x1001;
constexpr int FaceRole = Qt::UserRole + 0x1002;
constexpr int CanReorderRole = Qt::UserRole + 0x1003;
constexpr int PictureRole = Qt::UserRole + 0x1030;
}

MockTasksModel::MockTasksModel(QObject *parent)
    : QStandardItemModel(parent)
{
    m_roleNames.insert(Qt::DisplayRole, QByteArrayLiteral("display"));
    m_roleNames.insert(IsBackgroundRole, QByteArrayLiteral("IsBackground"));
    m_roleNames.insert(ExtraKindRole, QByteArrayLiteral("ExtraKind"));
    m_roleNames.insert(FaceRole, QByteArrayLiteral("Face"));
    m_roleNames.insert(CanReorderRole, QByteArrayLiteral("CanReorder"));
    m_roleNames.insert(krema::FolderStacks::IsFolderRole, QByteArrayLiteral("IsFolder"));
    m_roleNames.insert(PictureRole, QByteArrayLiteral("Picture"));
    m_roleNames.insert(PictureRole + 1, QByteArrayLiteral("AppIcon"));
    m_roleNames.insert(PictureRole + 2, QByteArrayLiteral("Aspect"));
    m_roleNames.insert(PictureRole + 3, QByteArrayLiteral("Leaving"));
    const QMetaEnum roles = QMetaEnum::fromType<MockAbstractTasksModel::AdditionalRoles>();
    for (int i = 0; i < roles.keyCount(); ++i) {
        m_roleNames.insert(roles.value(i), QByteArray(roles.key(i)));
    }
    connect(this, &QAbstractItemModel::rowsInserted, this, &MockTasksModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &MockTasksModel::countChanged);
}

QHash<int, QByteArray> MockTasksModel::roleNames() const
{
    return m_roleNames;
}

QVariant MockTasksModel::data(const QModelIndex &index, int role) const
{
    const QModelIndex row = index.isValid() ? index : this->index(0, 0);
    const QVariant value = QStandardItemModel::data(row, role);
    if (role == ExtraKindRole && !value.isValid()) {
        return QStandardItemModel::data(row, IsBackgroundRole).toBool() ? QStringLiteral("background") : QString();
    }
    return value;
}

int MockTasksModel::count() const
{
    return rowCount();
}

int MockTasksModel::activateRequests() const
{
    return m_activateRequests;
}

int MockTasksModel::closeRequests() const
{
    return m_closeRequests;
}

int MockTasksModel::lastRequestRow() const
{
    return m_lastRequestRow;
}

int MockTasksModel::lastRequestChild() const
{
    return m_lastRequestChild;
}

int MockTasksModel::roleForName(const QString &name) const
{
    const QByteArray key = name.toUtf8();
    for (auto it = m_roleNames.cbegin(); it != m_roleNames.cend(); ++it) {
        if (it.value() == key) {
            return it.key();
        }
    }
    qWarning("MockTasksModel: unknown role name '%s'", key.constData());
    return -1;
}

void MockTasksModel::applyRoles(QStandardItem *item, const QVariantMap &roles) const
{
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        const int role = roleForName(it.key());
        if (role >= 0) {
            item->setData(it.value(), role);
        }
    }
}

int MockTasksModel::addTask(const QVariantMap &roles)
{
    auto *item = new QStandardItem;
    applyRoles(item, roles);
    appendRow(item);
    return item->row();
}

int MockTasksModel::addChildTask(int parentRow, const QVariantMap &roles)
{
    QStandardItem *parentItem = item(parentRow);
    if (!parentItem) {
        qWarning("MockTasksModel: addChildTask on missing row %d", parentRow);
        return -1;
    }
    auto *child = new QStandardItem;
    applyRoles(child, roles);
    parentItem->appendRow(child);
    return child->row();
}

void MockTasksModel::removeChildTask(int parentRow, int childRow)
{
    QStandardItem *parentItem = item(parentRow);
    if (!parentItem) {
        qWarning("MockTasksModel: removeChildTask on missing row %d", parentRow);
        return;
    }
    parentItem->removeRow(childRow);
}

void MockTasksModel::setTaskData(int row, const QString &roleName, const QVariant &value)
{
    const int role = roleForName(roleName);
    if (role >= 0) {
        setData(index(row, 0), value, role);
    }
}

void MockTasksModel::removeTask(int row)
{
    removeRow(row);
}

void MockTasksModel::reset()
{
    removeRows(0, rowCount());
    m_activateRequests = 0;
    m_closeRequests = 0;
    m_lastRequestRow = -1;
    m_lastRequestChild = -1;
    Q_EMIT requestsChanged();
}

QVariant MockTasksModel::get(int row, const QString &roleName, int childRow) const
{
    const int role = roleForName(roleName);
    const QModelIndex index = makeModelIndex(row, childRow);
    return role >= 0 && index.isValid() ? data(index, role) : QVariant();
}

QModelIndex MockTasksModel::makeModelIndex(int row, int childRow) const
{
    const QModelIndex parentIndex = index(row, 0);
    return childRow < 0 ? parentIndex : index(childRow, 0, parentIndex);
}

void MockTasksModel::recordRequest(const QModelIndex &index)
{
    if (index.parent().isValid()) {
        m_lastRequestRow = index.parent().row();
        m_lastRequestChild = index.row();
    } else {
        m_lastRequestRow = index.row();
        m_lastRequestChild = -1;
    }
}

void MockTasksModel::requestActivate(const QModelIndex &index)
{
    ++m_activateRequests;
    recordRequest(index);
    Q_EMIT requestsChanged();
}

void MockTasksModel::requestClose(const QModelIndex &index)
{
    ++m_closeRequests;
    recordRequest(index);
    Q_EMIT requestsChanged();
}

void MockScreencastingRequest::setUuid(const QString &uuid)
{
    if (m_uuid != uuid) {
        m_uuid = uuid;
        Q_EMIT uuidChanged();
    }
}

QVariantMap ZoomLayoutEngine::zoomLayout(int count,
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
                                         int endBoundary,
                                         qreal endGap) const
{
    // The production conversion, as DockView::zoomLayout uses it.
    return krema::zoomLayoutVariant(count,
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
                                    shape,
                                    points,
                                    active,
                                    cursor,
                                    minEdge,
                                    maxEdge,
                                    endBoundary,
                                    endGap);
}

int ZoomLayoutEngine::surfaceHeight(int iconSize, int padding, qreal maxZoomFactor, int tooltipReserve, int floatingPadding) const
{
    return krema::surfaceHeight(iconSize, padding, maxZoomFactor, tooltipReserve, floatingPadding);
}

void AnimationSpeed::set(int shortDuration, int longDuration)
{
    auto *units = qmlEngine(this)->singletonInstance<Kirigami::Platform::Units *>("org.kde.kirigami.platform", "Units");
    Q_ASSERT(units);
    units->setShortDuration(shortDuration);
    units->setLongDuration(longDuration);
}

void FrameClock::follow(QQuickItem *item)
{
    m_window = item->window();
    connect(m_window, &QQuickWindow::frameSwapped, this, &FrameClock::advance);
    connect(this, &QAnimationDriver::started, m_window, &QQuickWindow::update);
    install();
}

void FrameClock::stopFollowing()
{
    if (m_window) {
        disconnect(m_window, nullptr, this, nullptr);
        disconnect(this, nullptr, m_window, nullptr);
        m_window.clear();
        uninstall();
    }
}

void FrameClock::start()
{
    m_elapsed = 0; // as Qt expects when the first animation begins
    QAnimationDriver::start();
}

void FrameClock::advance()
{
    // Qt starts an animation with a queued call. All that began in this frame
    // have to start before it moves on.
    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    m_elapsed += 16;
    if (isRunning()) {
        advanceAnimation();
        m_window->update();
    }
    Q_EMIT ticked();
}

qint64 FrameClock::elapsed() const
{
    return m_elapsed;
}

MenuStore::MenuStore(KremaSettings *settings)
    : m_settings(settings)
{
}

void MenuStore::reset()
{
    m_settings->setMenuGroups({});
    m_settings->setMenuHidden({});
    m_settings->setMenuOrder({});
    m_settings->setMenuInline({});
    m_settings->setMenuOwn({});
    m_settings->setMenuRecentCount(m_settings->defaultMenuRecentCountValue());
}

void TestFolder::fill(const QStringList &names)
{
    m_dir = std::make_unique<QTemporaryDir>();
    const QDir dir(m_dir->path());
    for (const QString &name : names) {
        if (name.endsWith(QLatin1Char('/'))) {
            dir.mkpath(name);
        } else {
            QFile file(dir.filePath(name));
            [[maybe_unused]] const bool written = file.open(QIODevice::WriteOnly);
        }
    }
    open(m_dir->path(), krema::FolderSort::Name);
}

void TestFolder::addFile(const QString &name)
{
    QFile file(m_dir->filePath(name));
    [[maybe_unused]] const bool written = file.open(QIODevice::WriteOnly);
}

void TestFolder::openMissing()
{
    open(QStringLiteral("/nonexistent/folder"), krema::FolderSort::Name);
}

void TestStacks::fill(const QStringList &entries)
{
    setEntries(entries);
}

QStringList TestStacks::list() const
{
    return entries();
}

void TestStacks::add(const QList<QUrl> &urls, int row)
{
    setCalls(QVariantList(m_calls) << QVariantMap{{QStringLiteral("name"), QStringLiteral("add")},
                                                  {QStringLiteral("urls"), QUrl::toStringList(urls)},
                                                  {QStringLiteral("row"), row}});
}

void TestStacks::drop(const QString &key, const QList<QUrl> &urls, bool copy)
{
    setCalls(QVariantList(m_calls) << QVariantMap{{QStringLiteral("name"), QStringLiteral("drop")},
                                                  {QStringLiteral("urls"), QUrl::toStringList(urls)},
                                                  {QStringLiteral("key"), key},
                                                  {QStringLiteral("copy"), copy}});
}

QVariantList TestStacks::calls() const
{
    return m_calls;
}

void TestStacks::setCalls(const QVariantList &calls)
{
    m_calls = calls;
    Q_EMIT callsChanged();
}

void registerMockTypes()
{
    // The mocks/ import path carries a type-less qmldir for these URIs, which
    // shadows the real (installed) plugins so only these registrations are used.
    qmlRegisterUncreatableType<MockAbstractTasksModel>("org.kde.taskmanager", 0, 1, "AbstractTasksModel", QStringLiteral("Role enum holder"));
    qmlRegisterType<MockScreencastingRequest>("org.kde.taskmanager", 0, 1, "ScreencastingRequest");
    qmlRegisterType<MockPipeWireSourceItem>("org.kde.pipewire", 0, 1, "PipeWireSourceItem");
    krema::PointerGlide::registerType();
    krema::IconShadowLayer::registerTypes();
    qmlRegisterUncreatableType<krema::Decoration>("com.bhyoo.krema", 1, 0, "Decoration", QStringLiteral("Part of a DecorationSet"));
    qmlRegisterType<krema::DecorationSet>("com.bhyoo.krema", 1, 0, "DecorationSet");
    static KremaSettings menuSettings;
    krema::registerMenuLayout(&menuSettings);
    qmlRegisterSingletonType<MenuStore>("krema.test", 1, 0, "MenuStore", [](QQmlEngine *, QJSEngine *) -> QObject * {
        return new MenuStore(&menuSettings);
    });
    qmlRegisterType<MockTasksModel>("krema.test", 1, 0, "MockTasksModel");
    qmlRegisterType<TestFolder>("krema.test", 1, 0, "TestFolder");
    qmlRegisterType<TestStacks>("krema.test", 1, 0, "TestStacks");
    qmlRegisterSingletonType<AnimationSpeed>("krema.test", 1, 0, "AnimationSpeed", [](QQmlEngine *, QJSEngine *) -> QObject * {
        return new AnimationSpeed;
    });
    qmlRegisterSingletonType<FrameClock>("krema.test", 1, 0, "FrameClock", [](QQmlEngine *, QJSEngine *) -> QObject * {
        return new FrameClock;
    });
    qmlRegisterSingletonType<ZoomLayoutEngine>("krema.test", 1, 0, "ZoomLayoutEngine", [](QQmlEngine *, QJSEngine *) -> QObject * {
        return new ZoomLayoutEngine;
    });
}

} // namespace KremaQmlTest
