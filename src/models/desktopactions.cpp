// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "desktopactions.h"

#include "utils/plaintexterrors.h"

#include <KDesktopFile>
#include <KIO/ApplicationLauncherJob>
#include <KIO/CommandLauncherJob>
#include <KLocalizedString>
#include <KNotificationJobUiDelegate>
#include <KService>

#include <QDir>
#include <QStandardPaths>
#include <QUrl>

#include <optional>

namespace krema
{

// Same resolution as Plasma's task manager (Backend::jumpListActions):
// `applications:` URLs by menu id, desktop file URLs by path. A desktop file
// unknown to KSycoca (outside the XDG applications directories) is read
// directly.
KService::Ptr launcherService(const QUrl &launcherUrl)
{
    if (!launcherUrl.isValid()) {
        return {};
    }
    if (launcherUrl.scheme() == QLatin1String("applications")) {
        return KService::serviceByMenuId(launcherUrl.path());
    }
    if (!launcherUrl.isLocalFile()) {
        return {};
    }

    const QString path = launcherUrl.toLocalFile();
    if (!KDesktopFile::isDesktopFile(path)) {
        return {};
    }
    if (KService::Ptr service = KService::serviceByDesktopPath(path)) {
        return service;
    }
    KService::Ptr service(new KService(path));
    return service->isValid() ? service : KService::Ptr();
}

namespace
{

void startLauncherJob(KIO::ApplicationLauncherJob *job)
{
    // KIO requests the Wayland XDG activation token itself and the
    // notification delegate reports launch errors.
    job->setUiDelegate(new KNotificationJobUiDelegate(KJobUiDelegate::AutoErrorHandlingEnabled));
    job->start();
}

} // namespace

QList<KServiceAction> desktopActions(const QUrl &launcherUrl)
{
    const KService::Ptr service = launcherService(launcherUrl);
    if (!service) {
        return {};
    }

    const QList<KServiceAction> actions = service->actions();
    QList<KServiceAction> visible;
    visible.reserve(actions.size());
    std::optional<KServiceAction> pendingSeparator;
    for (const KServiceAction &action : actions) {
        if (action.noDisplay()) {
            continue;
        }
        if (action.isSeparator()) {
            if (!visible.isEmpty()) {
                pendingSeparator = action;
            }
            continue;
        }
        if (pendingSeparator) {
            visible.append(*pendingSeparator);
            pendingSeparator.reset();
        }
        visible.append(action);
    }
    return visible;
}

void launchDesktopAction(const KServiceAction &action)
{
    startLauncherJob(new KIO::ApplicationLauncherJob(action));
}

void launchApplication(const KService::Ptr &service)
{
    startLauncherJob(new KIO::ApplicationLauncherJob(service));
}

void launchApplication(const QUrl &launcherUrl)
{
    if (const KService::Ptr service = launcherService(launcherUrl)) {
        launchApplication(service);
    }
}

void launchCommand(QStringList arguments)
{
    const QString program = arguments.takeFirst();
    // The job reports this one with nothing but the name.
    if (QStandardPaths::findExecutable(program).isEmpty()) {
        showPlainTextError(i18nc("@info:status", "Could not find the program \"%1\".", program));
        return;
    }
    auto *job = new KIO::CommandLauncherJob(program, arguments);
    job->setWorkingDirectory(QDir::homePath());
    job->setUiDelegate(new PlainTextErrors);
    job->start();
}

} // namespace krema
