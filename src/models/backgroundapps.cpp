// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "backgroundapps.h"

#include "appmedia.h"
#include "desktopactions.h"
#include "taskbackend.h"

#include <KService>

#include <QIcon>

#include <algorithm>
#include <chrono>

using namespace Qt::StringLiterals;

namespace krema
{

BackgroundApps::BackgroundApps(AppMedia *media, QObject *parent)
    : DockItemSource(parent)
    , m_media(media)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &BackgroundApps::update);
    connect(m_media, &AppMedia::changed, this, &BackgroundApps::update);
}

void BackgroundApps::setEnabled(bool enabled)
{
    if (m_enabled != enabled) {
        m_enabled = enabled;
        update();
    }
}

void BackgroundApps::hold(QObject *holder, const QUrl &launcher)
{
    if (m_held.value(holder) == launcher) {
        return;
    }
    const bool released = m_held.remove(holder);
    if (!launcher.isEmpty()) {
        if (!released) {
            connect(holder, &QObject::destroyed, this, [this, holder] {
                hold(holder, {});
            });
        }
        m_held.insert(holder, launcher);
    } else {
        disconnect(holder, &QObject::destroyed, this, nullptr);
    }
    if (released) {
        // Not now: a holder lets go while it hears of a removed row, or dies.
        QMetaObject::invokeMethod(this, &BackgroundApps::update, Qt::QueuedConnection);
    }
}

void BackgroundApps::update()
{
    if (!m_enabled) {
        m_candidates.clear();
        while (!m_apps.isEmpty()) {
            removeAt(0);
        }
        m_timer.stop();
        return;
    }
    const auto background = m_media->background();
    if (background.isEmpty() && m_apps.isEmpty() && m_candidates.isEmpty()) {
        return;
    }

    for (int row = static_cast<int>(m_apps.size()) - 1; row >= 0; --row) {
        App &app = m_apps[row];
        const auto state = std::ranges::find(background, app.id, &AppMedia::Background::app);
        const bool present = state != background.cend();
        if (present && state->playing) {
            app.gone = false;
            app.leaves = QDeadlineTimer(QDeadlineTimer::Forever);
            continue;
        }
        // It has a window or a launcher now, which takes over at once.
        if (!present && m_media->hasItem(app.id)) {
            removeAt(row);
            continue;
        }
        if (app.leaves.isForever()) {
            app.leaves = QDeadlineTimer(present ? pausedStay : quitStay);
        } else if (!present && !app.gone) {
            app.leaves = std::min(app.leaves, QDeadlineTimer(quitStay));
        }
        app.gone = !present;
        if (app.leaves.hasExpired() && !std::ranges::contains(m_held, app.launcher)) {
            removeAt(row);
        }
    }

    m_candidates.removeIf([&background](const Candidate &candidate) {
        return std::ranges::none_of(background, [&candidate](const AppMedia::Background &app) {
            return app.playing && app.app == candidate.id;
        });
    });
    for (const AppMedia::Background &app : background) {
        if (!app.playing || std::ranges::contains(m_apps, app.app, &App::id)) {
            continue;
        }
        auto candidate = std::ranges::find(m_candidates, app.app, &Candidate::id);
        if (candidate == m_candidates.end()) {
            m_candidates.append({.id = app.app, .due = QDeadlineTimer(app.hadWindow ? 0 : startDelay)});
            candidate = std::prev(m_candidates.end());
        }
        if (candidate->due.hasExpired() && m_apps.size() < maxApps) {
            m_candidates.erase(candidate);
            add(app.app);
        }
    }
    startTimer();
}

void BackgroundApps::startTimer()
{
    qint64 next = -1;
    const auto consider = [&next](const QDeadlineTimer &deadline) {
        if (!deadline.isForever() && !deadline.hasExpired()) {
            next = next < 0 ? deadline.remainingTime() : std::min(next, deadline.remainingTime());
        }
    };
    for (const App &app : std::as_const(m_apps)) {
        consider(app.leaves);
    }
    for (const Candidate &candidate : std::as_const(m_candidates)) {
        consider(candidate.due);
    }
    if (next < 0) {
        m_timer.stop();
    } else {
        m_timer.start(static_cast<int>(next) + 1);
    }
}

void BackgroundApps::add(const QString &id)
{
    const auto service = KService::serviceByMenuId(id + ".desktop"_L1);
    if (!service || !service->isApplication() || service->noDisplay()) {
        return;
    }
    const int row = static_cast<int>(m_apps.size());
    beginInsertRows({}, row, row);
    m_apps.append({.id = id, .launcher = QUrl(u"applications:"_s + service->menuId()), .name = service->name(), .icon = service->icon()});
    endInsertRows();
}

void BackgroundApps::removeAt(int row)
{
    beginRemoveRows({}, row, row);
    m_apps.removeAt(row);
    endRemoveRows();
}

int BackgroundApps::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_apps.size());
}

QVariant BackgroundApps::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) {
        return {};
    }
    const App &app = m_apps.at(index.row());
    const auto &roles = tasks::roles();
    if (role == Qt::DisplayRole || role == roles.AppName) {
        return app.name;
    }
    if (role == Qt::DecorationRole) {
        return QIcon::fromTheme(app.icon);
    }
    if (role == roles.AppId) {
        return app.id;
    }
    if (role == roles.LauncherUrlWithoutIcon || role == roles.LauncherUrl) {
        return app.launcher;
    }
    if (role == IsBackgroundRole) {
        return true;
    }
    return {};
}

QString BackgroundApps::kind() const
{
    return u"background"_s;
}

DockItemSource::Section BackgroundApps::section() const
{
    return Section::Running;
}

QString BackgroundApps::key(int row) const
{
    return appId(row);
}

QUrl BackgroundApps::launcherUrl(int row) const
{
    return row >= 0 && row < m_apps.size() ? m_apps.at(row).launcher : QUrl();
}

QString BackgroundApps::appId(int row) const
{
    return row >= 0 && row < m_apps.size() ? m_apps.at(row).id : QString();
}

QString BackgroundApps::iconName(int row) const
{
    return row >= 0 && row < m_apps.size() ? m_apps.at(row).icon : QString();
}

bool BackgroundApps::open(int row)
{
    if (row < 0 || row >= m_apps.size()) {
        return false;
    }
    const QString id = m_apps.at(row).id;
    const QUrl launcher = m_apps.at(row).launcher;
    m_media->settle(); // can take the row away
    auto *mpris = m_media->mpris();
    QList<quint64> players = m_media->backgroundPlayers(id);
    players.removeIf([mpris](quint64 id) {
        const auto *player = mpris ? mpris->find(id) : nullptr;
        return !player || !player->canRaise;
    });
    const quint64 player = m_media->preferredPlayer(players);
    if (player == 0) {
        launchApplication(launcher);
        return true;
    }
    disconnect(mpris, &MprisPlayers::raiseFailed, this, nullptr);
    connect(mpris, &MprisPlayers::raiseFailed, this, [player, launcher](quint64 id) {
        if (id == player) {
            launchApplication(launcher);
        }
    });
    mpris->raise(player);
    return false;
}

} // namespace krema
