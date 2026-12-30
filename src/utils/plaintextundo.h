// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "plaintexterrors.h"

#include <KIO/FileUndoManager>
#include <KIO/Job>
#include <KLocalizedString>

#include <QDateTime>
#include <QFileInfo>
#include <QUrl>

namespace krema
{

/// Shows KIO's undo errors with showPlainTextError(). The default opens message
/// boxes, which take file names for markup.
class PlainTextUndo : public KIO::FileUndoManager::UiInterface
{
public:
    /// The undo history is one for the process, and so is this.
    static void install()
    {
        auto *manager = KIO::FileUndoManager::self();
        if (!dynamic_cast<PlainTextUndo *>(manager->uiInterface())) {
            manager->setUiInterface(new PlainTextUndo);
        }
    }

    void jobError(KIO::Job *job) override
    {
        auto *delegate = new PlainTextErrors;
        job->setUiDelegate(delegate); // owns it
        delegate->showErrorMessage();
    }

    /// KIO would ask, and then delete the rest by name, whatever has taken those
    /// names while the question was open. So the undo ends here.
    bool copiedFileWasModified(const QUrl &, const QUrl &dest, const QDateTime &, const QDateTime &) override
    {
        showPlainTextError(notTheSame(dest.toLocalFile()));
        return false;
    }

    [[nodiscard]] static QString notTheSame(const QString &path)
    {
        return i18nc("@info %1 is a file name",
                     "Nothing was undone: “%1” is no longer the file that was dropped, or its old place is taken or gone.",
                     QFileInfo(path).fileName());
    }
};

} // namespace krema
