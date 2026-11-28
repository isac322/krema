// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "taskiconprovider.h"

#include <QImage>
#include <QMutexLocker>
#include <QPainter>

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
    if (icon.isNull()) {
        const QString path = iconName.startsWith(QLatin1String("qrc:/")) ? iconName.mid(3) : iconName;
        icon = QIcon(path);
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
        // Apply uniform icon scale (adds equal padding around all icons)
        if (iconScale < 1.0) {
            const int shrunkSize = std::max(1, static_cast<int>(std::round(targetSize * iconScale)));
            const QImage scaled = result.toImage().scaled(shrunkSize, shrunkSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            result = QPixmap(targetSize, targetSize);
            result.fill(Qt::transparent);
            QPainter painter(&result);
            painter.drawImage((targetSize - scaled.width()) / 2, (targetSize - scaled.height()) / 2, scaled);
            painter.end();
        }
    } else {
        // Analyze icon visual body and optical fill (cached), then rescale in one pass.
        const auto info = analyzeIcon(iconName, icon);
        result = normalizePixmap(icon, targetSize, info, iconScale);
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

    // Determine probe size: 256 for SVGs or large rasters, or the largest native raster size
    // when the icon only ships smaller bitmaps.
    const auto sizes = icon.availableSizes();
    int probeSize = 256;
    if (!sizes.isEmpty()) {
        int largestAvailable = 0;
        for (const auto &s : sizes) {
            largestAvailable = std::max(largestAvailable, std::max(s.width(), s.height()));
        }
        if (largestAvailable > 0) {
            probeSize = std::min(largestAvailable, 256);
        }
    }

    QImage probeImage = icon.pixmap(QSize(probeSize, probeSize), 1.0).toImage();
    if (probeImage.isNull() || probeImage.format() != QImage::Format_ARGB32_Premultiplied) {
        probeImage = probeImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    // Use the actual returned pixmap dimensions so small rasters that QIcon
    // refuses to upscale are never divided by a larger requested probeSize.
    const int actualProbeDim = std::max(probeImage.width(), probeImage.height());

    // Measure core visual body first (ignores faint baked drop shadows),
    // falling back to kAlphaThreshold for translucent artwork.
    QRect bounds = findContentBounds(probeImage, kBodyAlphaThreshold);
    if (bounds.isEmpty()) {
        bounds = findContentBounds(probeImage, kAlphaThreshold);
    }

    IconNormalizationInfo info;
    info.probeSize = actualProbeDim;

    if (bounds.isEmpty() || actualProbeDim <= 0) {
        // Fully transparent icon — treat as no padding
        info.contentRatio = 1.0;
        info.squareFill = 1.0;
        info.contentBounds = QRect(0, 0, actualProbeDim, actualProbeDim);
    } else {
        const int bodyDim = std::max(bounds.width(), bounds.height());
        info.contentRatio = static_cast<qreal>(bodyDim) / actualProbeDim;
        info.contentBounds = bounds;

        // Measure alpha-weighted visual mass within the square bodyDim × bodyDim box.
        // Using bodyDim² (rather than w×h) ensures non-square aspect ratios and
        // rounded corners/circles are weighted consistently by true optical area.
        qreal visualMass = 0.0;
        for (int y = bounds.top(); y <= bounds.bottom(); ++y) {
            const auto *scanline = reinterpret_cast<const QRgb *>(probeImage.constScanLine(y));
            for (int x = bounds.left(); x <= bounds.right(); ++x) {
                const int alpha = qAlpha(scanline[x]);
                if (alpha >= kMassAlphaThreshold) {
                    visualMass += static_cast<qreal>(alpha) / 255.0;
                }
            }
        }
        const qreal squareArea = static_cast<qreal>(bodyDim) * bodyDim;
        info.squareFill = (squareArea > 0.0) ? std::clamp(visualMass / squareArea, 0.25, 1.0) : 1.0;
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

QPixmap TaskIconProvider::normalizePixmap(const QIcon &icon, int targetSize, const IconNormalizationInfo &info, qreal iconScale)
{
    // Continuous perceptual sizing with no threshold cliffs:
    //   square (1.00)   → 0.84
    //   squircle (0.90) → 0.87
    //   circle (0.785)  → 0.915
    //   irregular       → capped at 0.94 (≥3% margin per side)
    const qreal opticalTarget = std::clamp(kTargetSquareFill / std::pow(info.squareFill, kOpticalExponent), kTargetSquareFill, kMaxFill);
    const qreal targetFill = std::min(opticalTarget, info.contentRatio * kMaxEffectiveScale) * iconScale;
    const qreal targetContentPx = targetSize * targetFill;

    // Load at high enough resolution so the visual body is >= targetContentPx.
    const int requiredLoadSize = std::max(targetSize, static_cast<int>(std::ceil(targetContentPx / std::max(info.contentRatio, 0.05))));

    const auto sizes = icon.availableSizes();
    int loadSize = requiredLoadSize;
    if (!sizes.isEmpty()) {
        int bestSize = 0;
        int largestAvailable = 0;
        for (const auto &s : sizes) {
            const int maxDim = std::max(s.width(), s.height());
            if (maxDim >= requiredLoadSize && (bestSize == 0 || maxDim < bestSize)) {
                bestSize = maxDim;
            }
            if (maxDim > largestAvailable) {
                largestAvailable = maxDim;
            }
        }
        loadSize = (bestSize > 0) ? bestSize : largestAvailable;
    }

    QImage loadedImage = icon.pixmap(QSize(loadSize, loadSize), 1.0).toImage();
    if (loadedImage.isNull()) {
        QPixmap fallback(targetSize, targetSize);
        fallback.fill(Qt::transparent);
        return fallback;
    }
    if (loadedImage.format() != QImage::Format_ARGB32_Premultiplied) {
        loadedImage = loadedImage.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    QRect bounds = findContentBounds(loadedImage, kBodyAlphaThreshold);
    if (bounds.isEmpty()) {
        bounds = findContentBounds(loadedImage, kAlphaThreshold);
    }
    if (bounds.isEmpty()) {
        return icon.pixmap(QSize(targetSize, targetSize), 1.0);
    }

    const int bodyDim = std::max(bounds.width(), bounds.height());
    const qreal drawScale = targetContentPx / static_cast<qreal>(bodyDim);
    const int scaledW = std::max(1, static_cast<int>(std::round(loadedImage.width() * drawScale)));
    const int scaledH = std::max(1, static_cast<int>(std::round(loadedImage.height() * drawScale)));

    // Rescale the full icon image (preserving soft shadows/anti-aliasing outside
    // bodyBounds) and align the visual body's center to the canvas center.
    const QImage scaled = loadedImage.scaled(scaledW, scaledH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const qreal sx = static_cast<qreal>(scaled.width()) / loadedImage.width();
    const qreal sy = static_cast<qreal>(scaled.height()) / loadedImage.height();
    const qreal bodyCenterX = bounds.x() + bounds.width() / 2.0;
    const qreal bodyCenterY = bounds.y() + bounds.height() / 2.0;
    const qreal dstX = targetSize / 2.0 - bodyCenterX * sx;
    const qreal dstY = targetSize / 2.0 - bodyCenterY * sy;

    QPixmap result(targetSize, targetSize);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QPointF(dstX, dstY), scaled);
    painter.end();

    return result;
}

} // namespace krema
