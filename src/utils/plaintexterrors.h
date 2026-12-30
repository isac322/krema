// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KJob>
#include <KJobUiDelegate>
#include <KNotificationJobUiDelegate>

namespace krema
{

/// Shows an error as a notification, with file names in it as plain text.
/// The body of a notification is markup, and KNotificationJobUiDelegate does
/// not escape: a file called "<a href=...>" would show up as a link.
inline void showPlainTextError(const QString &text, int code = KJob::UserDefinedError)
{
    // The delegate takes the text from its job, so give it one with the escaped text.
    class EscapedJob : public KJob
    {
    public:
        EscapedJob(const QString &text, int code)
        {
            setError(code);
            setErrorText(text.toHtmlEscaped());
        }
        void start() override
        {
        }
    };
    EscapedJob escaped(text, code);
    auto *delegate = new KNotificationJobUiDelegate;
    escaped.setUiDelegate(delegate); // owns it
    delegate->showErrorMessage();
}

/// Shows a job's error with showPlainTextError().
class PlainTextErrors : public KNotificationJobUiDelegate
{
public:
    PlainTextErrors()
        : KNotificationJobUiDelegate(KJobUiDelegate::AutoErrorHandlingEnabled)
    {
    }

    void showErrorMessage() override
    {
        showPlainTextError(job()->errorString(), job()->error());
    }
};

/// Shows the warnings and the final error of @p job with showPlainTextError(). For a job that keeps
/// the delegate it has for its questions, whose own message box takes file names
/// for markup.
inline void showErrorInPlainText(KJob *job)
{
    if (KJobUiDelegate *delegate = job->uiDelegate()) {
        delegate->setAutoErrorHandlingEnabled(false);
        delegate->setAutoWarningHandlingEnabled(false);
    }
    QObject::connect(job, &KJob::warning, job, [](KJob *, const QString &message) {
        showPlainTextError(message);
    });
    QObject::connect(job, &KJob::result, job, [job]() {
        if (job->error() && job->error() != KJob::KilledJobError) { // not when the user canceled it
            showPlainTextError(job->errorString(), job->error());
        }
    });
}

} // namespace krema
