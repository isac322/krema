// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "taskiconprovider.h"

#include <QImage>
#include <QMutexLocker>
#include <QPainter>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace krema
{

QMutex TaskIconProvider::s_rawIconsMutex;
QCache<QString, QIcon> TaskIconProvider::s_rawIcons{TaskIconProvider::kRawIconCacheCapacity};

TaskIconProvider::TaskIconProvider(bool normalizationEnabled)
    : QQuickImageProvider(QQuickImageProvider::Pixmap)
    , m_normalizationEnabled(normalizationEnabled)
{
}

void TaskIconProvider::registerRawIcon(const QString &key, const QIcon &icon)
{
    if (key.isEmpty() || icon.isNull()) {
        return;
    }
    // QCache owns the copy and deletes the replaced value. This gives raw
    // artwork explicit replacement and bounded lifetime semantics while
    // allowing every DockView provider to resolve the same opaque source.
    const QMutexLocker locker(&s_rawIconsMutex);
    s_rawIcons.insert(key, new QIcon(icon));
}

void TaskIconProvider::clearRawIcons()
{
    const QMutexLocker locker(&s_rawIconsMutex);
    s_rawIcons.clear();
}

QPixmap TaskIconProvider::requestPixmap(const QString &id, QSize *size, const QSize &requestedSize)
{
    // Parse "org.kde.dolphin?v=0" → iconName = "org.kde.dolphin"
    const int queryIdx = id.indexOf(QLatin1Char('?'));
    const QString iconName = (queryIdx >= 0) ? id.left(queryIdx) : id;
    const QUrlQuery query(queryIdx >= 0 ? id.mid(queryIdx + 1) : QString());

    const int width = requestedSize.width() > 0 ? requestedSize.width() : 48;
    const int height = requestedSize.height() > 0 ? requestedSize.height() : 48;
    const int targetSize = std::max(width, height);

    // Nameless task decorations are registered under opaque keys by
    // DockModel. Theme names remain the first-class path for named icons.
    QIcon icon;
    {
        const QMutexLocker locker(&s_rawIconsMutex);
        if (const QIcon *rawIcon = s_rawIcons.object(iconName)) {
            icon = *rawIcon;
        }
    }
    if (icon.isNull()) {
        icon = QIcon::fromTheme(iconName);
    }
    if (icon.isNull() && query.hasQueryItem(QStringLiteral("fallback"))) {
        icon = QIcon::fromTheme(query.queryItemValue(QStringLiteral("fallback")));
    }
    if (icon.isNull()) {
        icon = QIcon(iconName);
    }
    if (icon.isNull()) {
        icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    }

    bool normalizationEnabled;
    qreal iconScale;
    {
        const QMutexLocker locker(&m_mutex);
        normalizationEnabled = m_normalizationEnabled;
        iconScale = m_iconScale;
    }

    QPixmap result;

    // Fast path: normalization disabled
    if (!normalizationEnabled) {
        result = icon.pixmap(QSize(targetSize, targetSize), 1.0);
        if (result.isNull()) {
            result = QPixmap(targetSize, targetSize);
            result.fill(Qt::transparent);
        }
    } else {
        // Analyze icon padding (cached)
        auto info = analyzeIcon(iconName, icon);

        // Shape correction only applies when there's actual padding to reclaim.
        // If the bounding box already fills the canvas (contentRatio > 0.95), scaling up
        // would clip the icon edges — so skip normalization entirely.
        // For icons WITH padding, use effective ratio that penalizes round shapes
        // (a circle's visual mass is ~sqrt(π/4) ≈ 89% of same-bbox square).
        const bool hasSignificantPadding = info.contentRatio < 0.95;
        const qreal effectiveRatio = hasSignificantPadding ? info.contentRatio * std::sqrt(info.fillRatio) : info.contentRatio;

        // If content fills most of the icon (accounting for shape), skip normalization.
        // Shrink so that content fills exactly kEdgeToEdgeFill of the canvas,
        // matching the target fill used by normalizePixmap for square icons.
        if (effectiveRatio >= kMinContentRatio) {
            const qreal shrinkFactor = (info.contentRatio > kEdgeToEdgeFill) ? kEdgeToEdgeFill / info.contentRatio : 1.0;
            result = shrinkPixmap(icon, targetSize, shrinkFactor);
        } else {
            // Normalize: crop padding and rescale
            result = normalizePixmap(icon, targetSize, info);
        }
    }

    // Apply uniform icon scale (adds equal padding around all icons)
    if (iconScale < 1.0) {
        int shrunkSize = static_cast<int>(std::round(targetSize * iconScale));
        QImage scaled = result.toImage().scaled(shrunkSize, shrunkSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        result = QPixmap(targetSize, targetSize);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        painter.drawImage((targetSize - scaled.width()) / 2, (targetSize - scaled.height()) / 2, scaled);
        painter.end();
    }

    if (size) {
        *size = result.size();
    }
    return result;
}

void TaskIconProvider::setNormalizationEnabled(bool enabled)
{
    const QMutexLocker locker(&m_mutex);
    m_normalizationEnabled = enabled;
}

void TaskIconProvider::setIconScale(qreal scale)
{
    const QMutexLocker locker(&m_mutex);
    m_iconScale = std::clamp(scale, 0.5, 1.0);
}

void TaskIconProvider::clearCache()
{
    const QMutexLocker locker(&m_mutex);
    m_cache.clear();
    ++m_cacheGeneration;
}

QRect TaskIconProvider::findContentBounds(const QImage &image, int threshold)
{
    const int w = image.width();
    const int h = image.height();

    if (w == 0 || h == 0) {
        return {};
    }

    int top = h, bottom = -1, left = w, right = -1;

    for (int y = 0; y < h; ++y) {
        const auto *scanline = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(scanline[x]) > threshold) {
                if (y < top)
                    top = y;
                if (y > bottom)
                    bottom = y;
                if (x < left)
                    left = x;
                if (x > right)
                    right = x;
            }
        }
    }

    if (bottom < 0) {
        return {};
    }

    return QRect(left, top, right - left + 1, bottom - top + 1);
}

IconNormalizationInfo TaskIconProvider::analyzeIcon(const QString &iconName, const QIcon &icon)
{
    // QIcon::cacheKey changes when the artwork is replaced. Include it in
    // the normalization key so geometry cannot outlive the pixels it describes.
    const QString cacheKey = iconName + QLatin1Char('\x1f') + QString::number(static_cast<qulonglong>(icon.cacheKey()), 16);
    quint64 cacheGeneration;
    {
        const QMutexLocker locker(&m_mutex);
        const auto it = m_cache.constFind(cacheKey);
        if (it != m_cache.constEnd()) {
            return it.value();
        }
        cacheGeneration = m_cacheGeneration;
    }

    // Probe at 256px (or larger when the icon offers bigger rasters) so SVGs
    // and hybrid themes render sharply, while dividing below by the actual
    // returned image size because QIcon does not upscale smaller rasters.
    const auto sizes = icon.availableSizes();
    int probeSize = 256;
    if (!sizes.isEmpty()) {
        // Find the largest available size
        for (const auto &s : sizes) {
            int maxDim = std::max(s.width(), s.height());
            if (maxDim > probeSize) {
                probeSize = maxDim;
            }
        }
    }
    // For SVG icons, availableSizes() is empty; 256 is a good probe size

    QImage probeImage = icon.pixmap(QSize(probeSize, probeSize), 1.0).toImage();
    if (probeImage.isNull() || probeImage.format() != QImage::Format_ARGB32_Premultiplied) {
        probeImage = probeImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    const int actualProbeSize = std::max(probeImage.width(), probeImage.height());
    QRect bounds = findContentBounds(probeImage, kAlphaThreshold);

    IconNormalizationInfo info;
    info.probeSize = actualProbeSize;

    if (actualProbeSize <= 0 || bounds.isEmpty()) {
        // Fully transparent or empty icon — treat as no padding
        info.contentRatio = 1.0;
        info.fillRatio = 1.0;
        info.contentBounds = QRect(0, 0, actualProbeSize, actualProbeSize);
    } else {
        int contentDim = std::max(bounds.width(), bounds.height());
        info.contentRatio = static_cast<qreal>(contentDim) / actualProbeSize;
        info.contentBounds = bounds;

        // Count non-transparent pixels within content bounds to measure shape fill.
        // Square icon fills ~100% of bbox, circle fills ~π/4 ≈ 78.5%.
        int contentPixels = 0;
        for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
            const auto *scanline = reinterpret_cast<const QRgb *>(probeImage.constScanLine(y));
            for (int x = bounds.left(); x <= bounds.right(); ++x) {
                if (qAlpha(scanline[x]) > kAlphaThreshold) {
                    ++contentPixels;
                }
            }
        }
        const qreal bboxArea = static_cast<qreal>(bounds.width()) * bounds.height();
        info.fillRatio = (bboxArea > 0) ? contentPixels / bboxArea : 1.0;
    }

    {
        const QMutexLocker locker(&m_mutex);
        // Do not repopulate a cache cleared while the probe was rendering.
        if (cacheGeneration == m_cacheGeneration) {
            m_cache.insert(cacheKey, info);
        }
    }
    return info;
}

QPixmap TaskIconProvider::normalizePixmap(const QIcon &icon, int targetSize, const IconNormalizationInfo &info)
{
    // Adaptive margin: circular icons (low fillRatio) have inherent visual spacing
    // in their transparent corners, so they need less explicit margin.
    // Square (fill≈1.0) → full margin (4%), Circle (fill≈0.785) → minimal margin (1%).
    const qreal margin = (info.fillRatio < 0.95) ? 0.01 : kMinMarginRatio;
    const qreal maxFill = 1.0 - margin * 2;

    const qreal effectiveRatio = info.contentRatio * std::sqrt(info.fillRatio);
    qreal targetFill = std::min(effectiveRatio * kMaxEffectiveScale, maxFill);
    int targetContentPx = static_cast<int>(std::round(targetSize * targetFill));

    // How large we need to load the icon so that its content region is >= targetContentPx
    int requiredLoadSize = static_cast<int>(std::ceil(static_cast<qreal>(targetContentPx) / info.contentRatio));

    // Determine actual load size
    const auto sizes = icon.availableSizes();
    int loadSize = requiredLoadSize;

    if (!sizes.isEmpty()) {
        // Raster icon: find smallest available size >= requiredLoadSize
        int bestSize = 0;
        int largestAvailable = 0;
        for (const auto &s : sizes) {
            int maxDim = std::max(s.width(), s.height());
            if (maxDim >= requiredLoadSize && (bestSize == 0 || maxDim < bestSize)) {
                bestSize = maxDim;
            }
            if (maxDim > largestAvailable) {
                largestAvailable = maxDim;
            }
        }
        loadSize = (bestSize > 0) ? bestSize : largestAvailable;
    }
    // SVG: loadSize = requiredLoadSize (exact render)

    // Load icon at the determined size
    QImage loadedImage = icon.pixmap(QSize(loadSize, loadSize), 1.0).toImage();
    if (loadedImage.isNull()) {
        QPixmap fallback(targetSize, targetSize);
        fallback.fill(Qt::transparent);
        return fallback;
    }
    if (loadedImage.format() != QImage::Format_ARGB32_Premultiplied) {
        loadedImage = loadedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    // Find actual content bounds in the loaded image
    QRect bounds = findContentBounds(loadedImage, kAlphaThreshold);
    if (bounds.isEmpty()) {
        return icon.pixmap(QSize(targetSize, targetSize), 1.0);
    }

    // Expand to square, centered on the content center
    int contentDim = std::max(bounds.width(), bounds.height());
    int cx = bounds.center().x();
    int cy = bounds.center().y();
    int half = contentDim / 2;

    QRect squareBounds(cx - half, cy - half, contentDim, contentDim);

    // Clamp to image bounds
    squareBounds = squareBounds.intersected(loadedImage.rect());

    // Crop the content
    QImage cropped = loadedImage.copy(squareBounds);

    // Scale the cropped content to targetContentPx
    QImage scaled = cropped.scaled(targetContentPx, targetContentPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    // Place centered on the target canvas
    QPixmap result(targetSize, targetSize);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    int offsetX = (targetSize - scaled.width()) / 2;
    int offsetY = (targetSize - scaled.height()) / 2;
    painter.drawImage(offsetX, offsetY, scaled);
    painter.end();

    return result;
}

QPixmap TaskIconProvider::shrinkPixmap(const QIcon &icon, int targetSize, qreal shrinkFactor)
{
    QPixmap original = icon.pixmap(QSize(targetSize, targetSize), 1.0);
    if (original.isNull()) {
        original = QPixmap(targetSize, targetSize);
        original.fill(Qt::transparent);
        return original;
    }

    int shrunkSize = static_cast<int>(std::round(targetSize * shrinkFactor));
    QImage scaled = original.toImage().scaled(shrunkSize, shrunkSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    QPixmap result(targetSize, targetSize);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    int offsetX = (targetSize - scaled.width()) / 2;
    int offsetY = (targetSize - scaled.height()) / 2;
    painter.drawImage(offsetX, offsetY, scaled);
    painter.end();

    return result;
}

} // namespace krema
