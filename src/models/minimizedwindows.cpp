// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "minimizedwindows.h"

#include "dockmodel.h"
#include "taskbackend.h"

#include <KLocalizedString>

#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QRect>

#include <algorithm>
#include <limits>
#include <utility>

using namespace Qt::StringLiterals;

namespace krema
{

namespace
{

// Of a window that does not tell its size.
constexpr qreal kDefaultAspect = 1.6;
// Longer windows are cropped: they would be a mere line.
constexpr qreal kMaxAspect = 2.5;

} // namespace

MinimizedWindows::MinimizedWindows(QObject *parent)
    : DockItemSource(parent)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &MinimizedWindows::sync);
}

void MinimizedWindows::setWindows(QAbstractItemModel *windows)
{
    if (m_windows == windows) {
        return;
    }
    if (m_windows) {
        disconnect(m_windows, nullptr, this, nullptr);
    }
    m_windows = windows;
    m_published.clear();
    if (windows) {
        connect(windows, &QAbstractItemModel::rowsInserted, this, &MinimizedWindows::scheduleSync);
        connect(windows, &QAbstractItemModel::rowsRemoved, this, &MinimizedWindows::scheduleSync);
        connect(windows, &QAbstractItemModel::modelReset, this, &MinimizedWindows::scheduleSync);
        connect(windows, &QAbstractItemModel::dataChanged, this, &MinimizedWindows::onDataChanged);
    } else if (!m_tiles.isEmpty()) {
        beginRemoveRows({}, 0, static_cast<int>(m_tiles.size()) - 1);
        m_tiles.clear();
        endRemoveRows();
    }
    sync();
    Q_EMIT enabledChanged();
}

QAbstractItemModel *MinimizedWindows::windows() const
{
    return m_windows;
}

bool MinimizedWindows::isEnabled() const
{
    return m_windows;
}

void MinimizedWindows::setCurrentActivity(const QString &activity)
{
    m_currentActivity = activity;
    for (int row = 0; row < m_tiles.size(); ++row) {
        updatePicture(row);
    }
    updateCapture();
}

void MinimizedWindows::setOtherItems(int count)
{
    if (m_others != count) {
        m_others = count;
        scheduleSync();
    }
}

void MinimizedWindows::setDock(QObject *dock, int capacity, int pixels, int flight, bool holds)
{
    const Dock state{.dock = dock, .capacity = capacity, .pixels = pixels, .flight = flight, .holds = holds};
    const auto known = std::ranges::find(m_docks, dock, &Dock::dock);
    if (known == m_docks.end()) {
        connect(dock, &QObject::destroyed, this, &MinimizedWindows::removeDock);
        m_docks.append(state);
    } else if (*known == state) {
        return;
    } else {
        *known = state;
    }
    scheduleSync();
}

void MinimizedWindows::removeDock(QObject *dock)
{
    if (m_docks.removeIf([dock](const Dock &known) {
            return known.dock == dock;
        })
        > 0) {
        disconnect(dock, nullptr, this, nullptr);
        // At once: QML must not keep a dock that is being destroyed.
        updateCapture();
        scheduleSync();
    }
}

void MinimizedWindows::onDataChanged(const QModelIndex &first, const QModelIndex &last, const QList<int> &roles)
{
    const auto &taskRoles = tasks::roles();
    const auto changed = [&roles](int role) {
        return roles.isEmpty() || roles.contains(role);
    };
    if (changed(taskRoles.IsMinimized) || changed(taskRoles.WinIdList)) {
        // Noted now: sync() sees several windows at once, in the order of the model.
        for (int row = first.row(); row <= last.row(); ++row) {
            const QModelIndex window = first.siblingAtRow(row);
            const QString id = windowId(window);
            if (!window.data(taskRoles.IsMinimized).toBool()) {
                m_minimized.removeAll(id);
            } else if (!id.isEmpty() && !m_minimized.contains(id)) {
                m_minimized.append(id);
            }
        }
        scheduleSync();
    }
    // At once, as someone may be recording the screen.
    if (changed(taskRoles.IsExcludedFromCapture) || changed(taskRoles.Activities)) {
        for (int row = first.row(); row <= last.row(); ++row) {
            if (const int tile = rowOf(windowId(first.siblingAtRow(row))); tile >= 0) {
                updatePicture(tile);
            }
        }
        updateCapture();
    }
    const bool geometry = changed(taskRoles.Geometry);
    QList<int> forwarded;
    if (changed(Qt::DisplayRole)) {
        forwarded.append(Qt::DisplayRole);
    }
    if (changed(Qt::DecorationRole)) {
        forwarded.append(AppIconRole);
    }
    for (const int role : {taskRoles.VirtualDesktops, taskRoles.IsOnAllVirtualDesktops}) {
        if (changed(role)) {
            forwarded.append(role);
        }
    }
    if (!geometry && forwarded.isEmpty()) {
        return;
    }
    for (int row = first.row(); row <= last.row(); ++row) {
        const QModelIndex window = first.siblingAtRow(row);
        const QString id = windowId(window);
        if (const int tile = forwarded.isEmpty() ? -1 : rowOf(id); tile >= 0) {
            m_tiles[tile].facts = factsOf(window);
            Q_EMIT dataChanged(index(tile), index(tile), forwarded);
        }
        if (!geometry) {
            continue;
        }
        if (const auto published = m_published.constFind(id);
            published != m_published.constEnd() && std::abs(*published - aspectOf(window)) > *published * 0.02) {
            Q_EMIT targetsOutdated();
        }
    }
}

void MinimizedWindows::scheduleSync()
{
    if (!m_syncPending) {
        m_syncPending = true;
        QMetaObject::invokeMethod(this, &MinimizedWindows::sync, Qt::QueuedConnection);
    }
}

int MinimizedWindows::room() const
{
    int room = std::numeric_limits<int>::max();
    for (const Dock &dock : m_docks) {
        room = std::min(room, std::max(0, dock.capacity - m_others));
    }
    return room;
}

void MinimizedWindows::sync()
{
    m_syncPending = false;

    QStringList minimized;
    QStringList known;
    for (int row = 0, count = m_windows ? m_windows->rowCount() : 0; row < count; ++row) {
        const QModelIndex window = m_windows->index(row, 0);
        const QString id = windowId(window);
        if (id.isEmpty()) {
            continue;
        }
        known.append(id);
        if (window.data(tasks::roles().IsMinimized).toBool()) {
            minimized.append(id);
        }
    }
    m_published.removeIf([&known](const auto &entry) {
        return !known.contains(entry.key());
    });
    m_minimized.removeIf([&minimized](const QString &id) {
        return !minimized.contains(id);
    });
    for (const QString &id : std::as_const(minimized)) {
        if (!m_minimized.contains(id)) {
            m_minimized.append(id);
        }
    }
    // The dock is full: the latest windows wait, so that the others stay put.
    // One that comes back to its place takes it again, however late it is.
    const int room = this->room();
    QStringList shown;
    for (const QString &id : std::as_const(m_minimized)) {
        if (shown.size() < room && rowOf(id) >= 0) {
            shown.append(id);
        }
    }

    int pixels = 0;
    int flight = 0;
    bool held = false;
    for (const Dock &dock : std::as_const(m_docks)) {
        pixels = std::max(pixels, dock.pixels);
        flight = std::max(flight, dock.flight);
        held = held || dock.holds;
    }
    const bool larger = pixels > m_pictureSize;
    if (pixels > 0 && pixels != m_pictureSize) {
        m_pictureSize = pixels;
        Q_EMIT pictureSizeChanged();
    }

    if (larger) {
        for (const Tile &tile : std::as_const(m_tiles)) {
            wantPicture(tile.window);
        }
    }

    qint64 next = -1;
    for (int row = static_cast<int>(m_tiles.size()) - 1; row >= 0; --row) {
        Tile &tile = m_tiles[row];
        const bool leaving = !shown.contains(tile.window);
        bool changed = leaving != tile.leaving;
        if (!leaving) {
            // What it shows and may show can change while its window is away.
            updatePicture(row);
            const Facts facts = factsOf(windowIndex(tile.window));
            changed |= std::exchange(tile.facts, facts) != facts;
        }
        if (leaving != tile.leaving) {
            tile.leaving = leaving;
            tile.leaves = QDeadlineTimer(flight);
            if (!leaving) {
                dropPicture(row); // shows the window as it was before
                wantPicture(tile.window);
            }
        }
        if (changed) {
            Q_EMIT dataChanged(index(row), index(row));
        }
        if (!tile.leaving) {
            continue;
        }
        if (!tile.leaves.hasExpired()) {
            next = std::max<qint64>(next, tile.leaves.remainingTime());
        } else if (!held) {
            beginRemoveRows({}, row, row);
            m_tiles.removeAt(row);
            endRemoveRows();
        } else {
            dropPicture(row); // it has faded out by now
        }
    }
    if (next >= 0) {
        m_timer.start(static_cast<int>(next) + 1);
    } else {
        m_timer.stop();
    }

    // Empty places take room as well.
    for (const QString &id : std::as_const(m_minimized)) {
        if (m_tiles.size() < room && rowOf(id) < 0) {
            const int row = static_cast<int>(m_tiles.size());
            beginInsertRows({}, row, row);
            const QModelIndex window = windowIndex(id);
            m_tiles.append({.window = id, .facts = factsOf(window), .aspect = aspectOf(window), .pictured = mayPicture(window)});
            endInsertRows();
            wantPicture(id);
        }
    }

    const bool hasRoom = m_windows && m_tiles.size() < room;
    if (m_hasRoom != hasRoom) {
        m_hasRoom = hasRoom;
        Q_EMIT hasRoomChanged();
    }
    updateCapture();
}

bool MinimizedWindows::hasRoom() const
{
    return m_hasRoom;
}

bool MinimizedWindows::hasPlace(const QString &window) const
{
    return rowOf(window) >= 0;
}

bool MinimizedWindows::isShown(const QString &window) const
{
    const int row = rowOf(window);
    return row >= 0 && !m_tiles.at(row).leaving;
}

int MinimizedWindows::rowOf(const QString &window) const
{
    const auto tile = std::ranges::find(m_tiles, window, &Tile::window);
    return tile == m_tiles.cend() ? -1 : static_cast<int>(tile - m_tiles.cbegin());
}

MinimizedWindows::Facts MinimizedWindows::factsOf(const QModelIndex &window)
{
    const auto &roles = tasks::roles();
    return {
        .title = window.data().toString(),
        .icon = taskIconName(window),
        .desktops = window.data(roles.VirtualDesktops),
        .onAllDesktops = window.data(roles.IsOnAllVirtualDesktops),
    };
}

bool MinimizedWindows::mayPicture(const QModelIndex &window) const
{
    // KWin streams a window that is hidden from screencasts all the same.
    if (window.data(tasks::roles().IsExcludedFromCapture).toBool()) {
        return false;
    }
    const QStringList activities = window.data(tasks::roles().Activities).toStringList();
    return activities.isEmpty() || activities.contains(m_currentActivity);
}

void MinimizedWindows::updatePicture(int row)
{
    Tile &tile = m_tiles[row];
    const QModelIndex window = windowIndex(tile.window);
    const bool may = window.isValid() && mayPicture(window);
    if (tile.pictured == may) {
        return;
    }
    tile.pictured = may;
    if (may) {
        wantPicture(tile.window);
    } else {
        dropPicture(row);
    }
}

void MinimizedWindows::dropPicture(int row)
{
    if (!m_tiles.at(row).picture.isNull()) {
        m_tiles[row].picture = {};
        Q_EMIT dataChanged(index(row), index(row), {PictureRole});
    }
}

void MinimizedWindows::wantPicture(const QString &window)
{
    if (!m_wanted.contains(window)) {
        m_wanted.append(window);
    }
}

void MinimizedWindows::updateCapture()
{
    m_wanted.removeIf([this](const QString &window) {
        return !isShown(window) || !m_tiles.at(rowOf(window)).pictured;
    });
    QObject *dock = m_docks.isEmpty() ? nullptr : m_docks.constFirst().dock;
    const QString window = m_wanted.value(0);
    if (m_captureWindow != window || m_captureDock != dock) {
        m_captureWindow = window;
        m_captureDock = dock;
        ++m_captureSerial;
        Q_EMIT captureChanged();
    }
}

QString MinimizedWindows::captureWindow() const
{
    return m_captureWindow;
}

int MinimizedWindows::captureSerial() const
{
    return m_captureSerial;
}

QObject *MinimizedWindows::captureDock() const
{
    return m_captureDock;
}

int MinimizedWindows::pictureSize() const
{
    return m_pictureSize;
}

void MinimizedWindows::setPicture(int capture, const QImage &picture)
{
    if (picture.isNull()) {
        skipPicture(capture);
        return;
    }
    if (capture != m_captureSerial) {
        return;
    }
    m_wanted.removeAll(m_captureWindow);
    if (const int row = rowOf(m_captureWindow); row >= 0) {
        Tile &tile = m_tiles[row];
        // Round the corners once instead of clipping every frame.
        tile.picture = QImage(picture.size(), QImage::Format_ARGB32_Premultiplied);
        tile.picture.fill(Qt::transparent);
        QPainter painter(&tile.picture);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        QImage pixels = picture;
        pixels.setDevicePixelRatio(1);
        painter.setBrush(QBrush(pixels));
        const qreal radius = cornerRadius(std::max(picture.width(), picture.height()));
        painter.drawRoundedRect(QRectF(QPointF(), picture.size()), radius, radius);
        painter.end();
        tile.serial = ++m_serial;
        Q_EMIT dataChanged(index(row), index(row), {PictureRole});
    }
    updateCapture();
}

void MinimizedWindows::skipPicture(int capture)
{
    if (capture != m_captureSerial) {
        return;
    }
    m_wanted.removeAll(m_captureWindow);
    // The picture of an earlier time would pass for the current one.
    if (const int row = rowOf(m_captureWindow); row >= 0) {
        dropPicture(row);
    }
    updateCapture();
}

QImage MinimizedWindows::picture(int serial) const
{
    const auto tile = std::ranges::find(m_tiles, serial, &Tile::serial);
    return tile == m_tiles.cend() ? QImage() : tile->picture;
}

QRectF MinimizedWindows::frame(const QRectF &icon, qreal aspect)
{
    const qreal bounded = std::clamp(aspect > 0 ? aspect : kDefaultAspect, 1 / kMaxAspect, kMaxAspect);
    const qreal side = std::min(icon.width(), icon.height()) * 0.96;
    const QSizeF size(side * std::min(1.0, bounded), side / std::max(1.0, bounded));
    QRectF frame(QPointF(), size);
    frame.moveCenter(icon.center());
    return frame;
}

qreal MinimizedWindows::cornerRadius(qreal length)
{
    return length * 0.05;
}

qreal MinimizedWindows::aspectOf(const QModelIndex &window)
{
    const QSize size = window.data(tasks::roles().Geometry).toRect().size();
    return size.isEmpty() ? kDefaultAspect : qreal(size.width()) / size.height();
}

void MinimizedWindows::setPublished(const QString &window, qreal aspect)
{
    m_published.insert(window, aspect);
}

QString MinimizedWindows::windowId(const QModelIndex &window)
{
    return window.data(tasks::roles().WinIdList).toList().value(0).toString();
}

QModelIndex MinimizedWindows::windowIndex(const QString &window) const
{
    for (int row = 0, count = m_windows ? m_windows->rowCount() : 0; row < count; ++row) {
        if (const QModelIndex index = m_windows->index(row, 0); windowId(index) == window) {
            return index;
        }
    }
    return {};
}

int MinimizedWindows::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_tiles.size());
}

QVariant MinimizedWindows::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const Tile &tile = m_tiles.at(index.row());
    const auto &roles = tasks::roles();
    switch (role) {
    case PictureRole:
        return tile.picture.isNull() ? QString() : u"image://window/"_s + QString::number(tile.serial);
    case AspectRole:
        return tile.aspect;
    case LeavingRole:
        return tile.leaving;
    case AppIconRole:
        return tile.facts.icon;
    case Qt::DisplayRole:
        return tile.leaving ? QString() : tile.facts.title;
    default:
        break;
    }
    if (role >= 0 && role == roles.VirtualDesktops) {
        return tile.facts.desktops;
    }
    if (role >= 0 && role == roles.IsOnAllVirtualDesktops) {
        return tile.facts.onAllDesktops;
    }
    return {};
}

QString MinimizedWindows::kind() const
{
    return u"window"_s;
}

DockItemSource::Section MinimizedWindows::section() const
{
    return Section::Rest;
}

QString MinimizedWindows::key(int row) const
{
    return m_tiles.value(row).window;
}

QString MinimizedWindows::iconName(int) const
{
    return {};
}

QUrl MinimizedWindows::face() const
{
    return QUrl(u"qrc:/qml/WindowTile.qml"_s);
}

void MinimizedWindows::activate(const QString &window) const
{
    if (const QModelIndex index = windowIndex(window); index.isValid() && isShown(window)) {
        tasks::TasksModel(m_windows).requestActivate(index);
    }
}

void MinimizedWindows::close(const QString &window) const
{
    if (const QModelIndex index = windowIndex(window); index.isValid() && isShown(window)) {
        tasks::TasksModel(m_windows).requestClose(index);
    }
}

bool MinimizedWindows::open(int row)
{
    activate(key(row));
    return false;
}

void MinimizedWindows::addActions(QMenu *menu, int row)
{
    const QString window = key(row);
    menu->addAction(QIcon::fromTheme(u"window-restore"_s), i18nc("@action:inmenu", "Restore"), this, [this, window] {
        activate(window);
    });
    QAction *closeAction = menu->addAction(QIcon::fromTheme(u"window-close"_s), i18nc("@action:inmenu", "Close"), this, [this, window] {
        close(window);
    });
    const QVariant closable = windowIndex(window).data(tasks::roles().IsClosable);
    closeAction->setEnabled(!closable.isValid() || closable.toBool());
}

WindowPictureProvider::WindowPictureProvider(const MinimizedWindows *windows)
    : QQuickImageProvider(QQuickImageProvider::Image)
    , m_windows(windows)
{
}

QImage WindowPictureProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    QImage picture;
    if (id.startsWith("plate/"_L1)) {
        const int side = requestedSize.width() > 0 ? requestedSize.width() : 128;
        picture = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
        picture.fill(Qt::transparent);
        const QRectF frame = MinimizedWindows::frame(picture.rect(), id.section(u'/', 1).section(u'?', 0, 0).toDouble());
        const qreal radius = MinimizedWindows::cornerRadius(std::max(frame.width(), frame.height()));
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRoundedRect(frame, radius, radius);
    } else if (m_windows) {
        picture = m_windows->picture(id.toInt());
    }
    if (size) {
        *size = picture.size();
    }
    return picture;
}

} // namespace krema
