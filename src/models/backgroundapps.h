// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockitemsource.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QList>
#include <QTimer>
#include <QUrl>

namespace krema
{

class AppMedia;

/**
 * Applications that play without a window and are not pinned (closed to the
 * system tray). Each gets a dock item for as long as it plays and a little
 * longer, so that a track change or a short pause does not make it flicker.
 *
 * Name and icon come from the installed desktop entry, never from the player.
 * Rows answer the roles of the Plasma task model that dock items read.
 */
class BackgroundApps : public DockItemSource
{
    Q_OBJECT

public:
    /// True for the rows of this model. Far above the task model's roles.
    static constexpr int IsBackgroundRole = Qt::UserRole + 0x1100;

    static constexpr int maxApps = 4;
    /// How long an item stays after playback stopped, and after the player quit.
    static constexpr int pausedStay = 10'000;
    static constexpr int quitStay = 3'000;
    /// Wait before an application gets an item that has not had a window yet:
    /// it is probably just starting.
    static constexpr int startDelay = 1'500;

    explicit BackgroundApps(AppMedia *media, QObject *parent = nullptr);

    void setEnabled(bool enabled);
    /// Keep the item of @p launcher while @p holder, its popup or menu, is open.
    /// An empty URL or the end of the holder releases it.
    void hold(QObject *holder, const QUrl &launcher);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    [[nodiscard]] QString kind() const override;
    [[nodiscard]] Section section() const override;
    [[nodiscard]] QString key(int row) const override;
    [[nodiscard]] QUrl launcherUrl(int row) const override;
    [[nodiscard]] QString appId(int row) const override;
    [[nodiscard]] QString iconName(int row) const override;

    /// Bring the application up: its player shows the window if it can,
    /// otherwise the application is launched. True when it was launched.
    bool open(int row) override;

    /// Compare with the media and the items of the dock again.
    void update();

private:
    struct App {
        QString id; ///< desktop entry name
        QUrl launcher;
        QString name;
        QString icon;
        QDeadlineTimer leaves{QDeadlineTimer::Forever};
        bool gone = false; ///< its player quit
    };
    struct Candidate {
        QString id;
        QDeadlineTimer due;
    };

    void add(const QString &id);
    void removeAt(int row);
    void startTimer();

    AppMedia *m_media;
    bool m_enabled = false;
    QHash<QObject *, QUrl> m_held; ///< by holder
    QList<App> m_apps;
    QList<Candidate> m_candidates;
    QTimer m_timer; ///< for the next item to come or go; stopped otherwise
};

} // namespace krema
