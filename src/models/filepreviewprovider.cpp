// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "filepreviewprovider.h"

#include <KFileItem>
#include <KIO/PreviewJob>

#include <QCache>
#include <QCoreApplication>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QPixmap>
#include <QUrl>

namespace krema
{

namespace
{
QMutex &cacheMutex()
{
    static QMutex mutex;
    return mutex;
}

QCache<QString, QImage> &previewCache()
{
    static QCache<QString, QImage> cache(64);
    return cache;
}

class FilePreviewResponse : public QQuickImageResponse
{
public:
    FilePreviewResponse(const QUrl &url, const QSize &size)
    {
        // KIO jobs belong on the main thread; the response lives there too.
        moveToThread(QCoreApplication::instance()->thread());
        QMetaObject::invokeMethod(
            this,
            [this, url, size]() {
                start(url, size);
            },
            Qt::QueuedConnection);
    }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_image);
    }

    QString errorString() const override
    {
        return m_error;
    }

private:
    void start(const QUrl &url, const QSize &size)
    {
        const QSize wanted = size.isValid() && !size.isEmpty() ? size : QSize(256, 256);
        const QString cacheKey = url.toString() + QLatin1Char('|') + QString::number(wanted.width()) + QLatin1Char('x') + QString::number(wanted.height());
        {
            QMutexLocker lock(&cacheMutex());
            if (const QImage *cached = previewCache().object(cacheKey)) {
                m_image = *cached;
                Q_EMIT finished();
                return;
            }
        }
        // A stat'ed item: the job needs its type and size.
        KFileItem item(url);
        item.refresh();
        const QStringList plugins = KIO::PreviewJob::availablePlugins();
        auto *job = KIO::filePreview(KFileItemList{item}, wanted, &plugins);
        job->setScaleType(KIO::PreviewJob::Scaled);
        job->setIgnoreMaximumSize(url.isLocalFile());
        connect(job, &KIO::PreviewJob::gotPreview, this, [this](const KFileItem &, const QPixmap &preview) {
            m_image = preview.toImage();
        });
        connect(job, &KJob::result, this, [this, cacheKey]() {
            if (m_image.isNull()) {
                m_error = QStringLiteral("No preview");
            } else {
                QMutexLocker lock(&cacheMutex());
                previewCache().insert(cacheKey, new QImage(m_image));
            }
            Q_EMIT finished();
        });
    }

    QImage m_image;
    QString m_error;
};
} // namespace

QQuickImageResponse *FilePreviewProvider::requestImageResponse(const QString &id, const QSize &requestedSize)
{
    return new FilePreviewResponse(QUrl(QUrl::fromPercentEncoding(id.toUtf8())), requestedSize);
}

} // namespace krema
