// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "openpath.h"

#include "utils/offthread.h"
#include "utils/plaintexterrors.h"

#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>

#include <QFileInfo>
#include <QMimeDatabase>
#include <QUrl>

namespace krema
{

void openPath(QObject *context, const QString &path, const std::function<void()> &done, const std::optional<FileId> &chosen)
{
    const QUrl url = QUrl::fromLocalFile(path);
    const auto look = [path, chosen]() {
        const QFileInfo info(path);
        return info.exists() && (!chosen || FileId::at(path) == chosen) ? QMimeDatabase().mimeTypeForFile(info).name() : QString();
    };
    offThread(context, std::chrono::seconds(3), look, [context, path, url, done](const std::optional<QString> &mimeType) {
        if (!mimeType || mimeType->isEmpty()) {
            const QString name = QFileInfo(path).fileName();
            showPlainTextError(mimeType ? i18nc("@info %1 is a file name", "“%1” does not exist at the moment.", name)
                                        : i18nc("@info %1 is a file name", "“%1” does not respond.", name));
            return;
        }
        // With the type given, KIO does not have to look at the file.
        auto *job = new KIO::OpenUrlJob(url, *mimeType);
        // Scripts and .desktop files: ask, never just run them.
        job->setShowOpenOrExecuteDialog(true);
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, nullptr));
        if (done) {
            QObject::connect(job, &KJob::result, context, done);
        }
        job->start();
    });
}

} // namespace krema
