// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QObject>
#include <QString>

#include <memory>

class QDBusMessage;
class QDBusServiceWatcher;

namespace krema
{

/**
 * Follows KWin's Show Desktop state (Meta+D) without ever waiting for KWin.
 *
 * KWindowSystem::showingDesktop() is not enough: on Wayland it only caches
 * changes, and KWin does not send the state it has when a client connects.
 *
 * One instance serves the whole process; docks share it through acquire().
 */
class KWinShowDesktopWatcher : public QObject
{
    Q_OBJECT

public:
    /// Shared instance, created on first use and destroyed with its last user.
    [[nodiscard]] static std::shared_ptr<KWinShowDesktopWatcher> acquire();

    ~KWinShowDesktopWatcher() override;

    /// False until KWin has answered and while no KWin is running.
    [[nodiscard]] bool isShowingDesktop() const;

Q_SIGNALS:
    void showingDesktopChanged();

private Q_SLOTS:
    void onShowingDesktopChanged(bool showing, const QDBusMessage &message);

private:
    KWinShowDesktopWatcher();

    /// Follow the KWin with the unique bus name @p owner; empty when it is gone.
    void setOwner(const QString &owner);
    void queryState();
    void setShowingDesktop(bool showing);

    std::unique_ptr<QDBusServiceWatcher> m_kwinWatcher;
    QString m_owner; // unique bus name behind org.kde.KWin
    quint64 m_query = 0; // only the reply to the latest query counts
    bool m_showingDesktop = false;
};

} // namespace krema
