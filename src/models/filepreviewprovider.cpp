// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "filepreviewprovider.h"

#include <KConfigGroup>
#include <KFileItem>
#include <KIO/PreviewJob>
#include <KSharedConfig>

#include <QCache>
#include <QCoreApplication>
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QUrl>

#include <algorithm>
#include <sys/stat.h>

namespace krema
{

namespace
{

/// Only used in the GUI thread.
QCache<QString, QImage> &previewCache()
{
    static QCache<QString, QImage> cache(FilePreviewProvider::CacheKiB);
    return cache;
}

class FilePreviewResponse : public QQuickImageResponse
{
public:
    FilePreviewResponse(const QString &id, const QSize &size)
    {
        // Made in a thread of Qt Quick, but KIO jobs belong to the GUI thread.
        moveToThread(QCoreApplication::instance()->thread());
        QMetaObject::invokeMethod(
            this,
            [this, id, size]() {
                start(id, size);
            },
            Qt::QueuedConnection);
    }

    [[nodiscard]] QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    /// Scrolled away: do not make it.
    void cancel() override
    {
        QMetaObject::invokeMethod(
            this,
            [this]() {
                m_canceled = true;
                if (m_job) {
                    m_job->kill();
                    finish();
                }
            },
            Qt::QueuedConnection);
    }

private:
    void start(const QString &id, const QSize &size)
    {
        const QString cacheKey = QStringLiteral("%1x%2/").arg(size.width()).arg(size.height()) + id;
        if (const QImage *cached = previewCache().object(cacheKey)) {
            m_image = *cached;
        }
        if (m_canceled || !m_image.isNull() || size.isEmpty()) {
            finish();
            return;
        }

        const QString path = QString::fromUtf8(QByteArray::fromBase64(id.section(QLatin1Char('/'), 0, 0).toLatin1(), QByteArray::Base64UrlEncoding));
        // All that is known already, so that KFileItem does not look again.
        const KFileItem item(QUrl::fromLocalFile(path), id.section(QLatin1Char('/'), 2), S_IFREG);
        const KConfigGroup config(KSharedConfig::openConfig(), QStringLiteral("PreviewSettings"));
        const QStringList plugins = config.readEntry("Plugins", KIO::PreviewJob::defaultPlugins());
        m_job = KIO::filePreview({item}, size, &plugins);
        connect(m_job, &KIO::PreviewJob::gotPreview, this, [this](const KFileItem &, const QPixmap &preview) {
            m_image = preview.toImage();
        });
        connect(m_job, &KJob::result, this, [this, cacheKey]() {
            if (!m_image.isNull()) {
                previewCache().insert(cacheKey, new QImage(m_image), std::max<qsizetype>(1, m_image.sizeInBytes() / 1024));
            }
            finish();
        });
    }

    void finish()
    {
        m_job = nullptr;
        if (m_image.isNull()) {
            // Not an error, which Qt Quick would write to the log every time.
            m_image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
            m_image.fill(Qt::transparent);
        }
        Q_EMIT finished();
    }

    QPointer<KIO::PreviewJob> m_job;
    QImage m_image;
    bool m_canceled = false;
};

} // namespace

QQuickImageResponse *FilePreviewProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    return new FilePreviewResponse(id, requestedSize);
}

void FilePreviewProvider::clearCache()
{
    previewCache().clear();
}

} // namespace krema
