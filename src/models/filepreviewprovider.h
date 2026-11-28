// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QQuickAsyncImageProvider>

namespace krema
{

/**
 * "image://filepreview/<percent-encoded url>": a file's KIO thumbnail
 * (images, documents, videos...), for the items of an open folder stack.
 * Fails when there is no preview, so the caller shows the type's icon.
 */
class FilePreviewProvider : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;
};

} // namespace krema
