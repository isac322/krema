// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QQuickAsyncImageProvider>

namespace krema
{

/**
 * "image://filepreview/" + FolderContents::PreviewRole: the thumbnail of a file,
 * made by the plugins and within the limits that are set in Dolphin.
 *
 * One transparent pixel without a preview: then the caller shows the icon of the
 * file type.
 */
class FilePreviewProvider : public QQuickAsyncImageProvider
{
public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

    /// Previews are kept for scrolling back and forth, up to this size.
    static constexpr int CacheKiB = 16 * 1024;
    static void clearCache();
};

} // namespace krema
