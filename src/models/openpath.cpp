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

namespace
{
constexpr std::chrono::seconds Patience{3};

void showNotThere(const QString &path, bool answered)
{
    const QString name = QFileInfo(path).fileName();
    showPlainTextError(answered ? i18nc("@info %1 is a file name", "“%1” does not exist at the moment.", name)
                                : i18nc("@info %1 is a file name", "“%1” does not respond.", name));
}
} // namespace

void openPath(QObject *context, const QString &path, const std::function<void()> &done, const std::optional<FileId> &chosen)
{
    const QUrl url = QUrl::fromLocalFile(path);
    const auto look = [path, chosen]() {
        const QFileInfo info(path);
        return info.exists() && (!chosen || FileId::at(path) == chosen) ? QMimeDatabase().mimeTypeForFile(info).name() : QString();
    };
    // A click while the last one still waits changes nothing.
    offThreadOnce(context, QStringLiteral("open:") + path, Patience, look, [context, path, url, done](const std::optional<QString> &mimeType) {
        if (!mimeType || mimeType->isEmpty()) {
            showNotThere(path, mimeType.has_value());
            return;
        }
        // With the type given, KIO does not have to look at the file.
        auto *job = new KIO::OpenUrlJob(url, *mimeType);
        // Scripts and .desktop files: ask, never just run them.
        job->setShowOpenOrExecuteDialog(true);
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, nullptr));
        showErrorInPlainText(job);
        if (done) {
            QObject::connect(job, &KJob::result, context, done);
        }
        job->start();
    });
}

void withUnchanged(QObject *context, const QString &path, const FileId &chosen, const std::function<void()> &act)
{
    const auto look = [path, chosen]() {
        return FileId::at(path) == chosen;
    };
    const auto done = [path, act](const std::optional<bool> &same) {
        if (same.value_or(false)) {
            act();
        } else {
            showNotThere(path, same.has_value());
        }
    };
    if (!offThreadOnce(context, QStringLiteral("release:") + path, Patience, look, done)) {
        showNotThere(path, false);
    }
}

} // namespace krema
