// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KJob>
#include <KNotificationJobUiDelegate>

namespace krema
{

/// Shows a job's error as a notification, with file names in it as plain text.
/// The body of a notification is markup, and KNotificationJobUiDelegate does
/// not escape: a file called "<a href=...>" would show up as a link.
class PlainTextErrors : public KNotificationJobUiDelegate
{
public:
    PlainTextErrors()
        : KNotificationJobUiDelegate(KJobUiDelegate::AutoErrorHandlingEnabled)
    {
    }

    void showErrorMessage() override
    {
        // The delegate takes the text from its job, so give it one with the escaped text.
        class EscapedJob : public KJob
        {
        public:
            explicit EscapedJob(const KJob &failed)
            {
                setError(failed.error());
                setErrorText(failed.errorString().toHtmlEscaped());
            }
            void start() override
            {
            }
        };
        EscapedJob escaped(*job());
        auto *delegate = new KNotificationJobUiDelegate;
        escaped.setUiDelegate(delegate); // owns it
        delegate->showErrorMessage();
    }
};

} // namespace krema
