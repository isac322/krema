// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KService>

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

namespace krema
{

/// A file, folder or address an application has used.
struct RecentFile {
    QUrl url;
    QString name;
    QString icon;
    QString mimeType;

    bool operator==(const RecentFile &) const = default;
};

/// Most files a menu lists, as in Plasma's task manager.
inline constexpr int MaxRecentFiles = 5;

/// Whether this build can read the activity history.
[[nodiscard]] bool hasRecentFiles();

/**
 * What the application @p agent (desktop entry name) used last in @p activity,
 * from KDE's activity history. Empty when the user turned the history off.
 *
 * Reads the database and the files on other threads. @p done runs once in the
 * GUI thread, within about 150 ms even when a mount does not answer: files that
 * are gone are left out, those not looked at in time are kept. It does not run
 * after @p context is gone.
 */
void findRecentFiles(QObject *context, const QString &agent, const QString &activity, std::function<void(const QList<RecentFile> &)> done);

/// What the title of a list says about it, as in Plasma's task manager.
enum class RecentKind {
    Files, ///< anything
    Downloads,
    Connections, ///< other machines
    Places, ///< folders
};
/// The narrowest kind that all of @p files are.
[[nodiscard]] RecentKind kindOf(const QList<RecentFile> &files);

/// Everything of @p kind that @p agent used in @p activity, not only the last
/// few. Reads the database in the calling thread.
[[nodiscard]] QStringList resourcesOfKind(const QString &agent, const QString &activity, RecentKind kind);

/// Drop what @p agent used in @p activity, only entries of @p kind.
void forgetRecentFiles(const QString &agent, const QString &activity, RecentKind kind);

/// Open @p file with @p service, or with the default application if @p service
/// only creates such files. Errors become notifications.
void openRecentFile(QObject *context, const RecentFile &file, const KService::Ptr &service);

} // namespace krema
