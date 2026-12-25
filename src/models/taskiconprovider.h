// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QCache>
#include <QHash>
#include <QIcon>
#include <QMutex>
#include <QPixmap>
#include <QQuickImageProvider>
#include <QRect>

namespace krema
{

/// Cached normalization analysis for an icon.
struct IconNormalizationInfo {
    /// Bounding-box ratio: max(content width, height) / probeSize (0.0–1.0).
    qreal contentRatio = 1.0;
    /// Fill ratio within content bounding box (square=~1.0, circle=~π/4≈0.785).
    qreal fillRatio = 1.0;
    /// Size at which the icon was analyzed.
    int probeSize = 0;
    /// Content bounding rect within the probe image.
    QRect contentBounds;
};

/**
 * QML image provider for application icons.
 *
 * Resolves icon names via QIcon::fromTheme() and returns pixmaps
 * at the requested size. Optionally normalizes icon sizes by detecting
 * transparent padding and cropping/rescaling to fill the canvas.
 *
 * The query item `fallback` names an icon to show if there is none of that name.
 *
 * Used in QML as:
 *   Image { source: "image://icon/" + iconName + "?v=" + cacheVersion }
 */
class TaskIconProvider : public QQuickImageProvider
{
public:
    explicit TaskIconProvider(bool normalizationEnabled = true);

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;

    void setNormalizationEnabled(bool enabled);
    void setIconScale(qreal scale);
    void clearCache();

    /// Register a nameless QIcon under an opaque source key. Registrations
    /// replace an existing key and are retained in a bounded process cache so
    /// multiple DockView image providers can consume the same QML source.
    /// Runs on the GUI thread only.
    static void registerRawIcon(const QString &key, const QIcon &icon);

    /// Release retained QIcons while QApplication is still alive.
    static void clearRawIcons();

private:
    /// Find the bounding rect of non-transparent content in an image.
    static QRect findContentBounds(const QImage &image, int threshold = 25);

    /// Analyze an icon to determine its content ratio. The cache key includes
    /// the icon's content revision so replacement artwork cannot reuse stale
    /// normalization geometry.
    IconNormalizationInfo analyzeIcon(const QString &iconName, const QIcon &icon);

    /// Load, crop, and scale an icon to fill the target size.
    QPixmap normalizePixmap(const QIcon &icon, int targetSize, const IconNormalizationInfo &info);

    /// Shrink an icon to add breathing room. Factor 1.0 = no shrink, 0.88 = 12% smaller.
    static QPixmap shrinkPixmap(const QIcon &icon, int targetSize, qreal shrinkFactor);

    QMutex m_mutex;
    QHash<QString, IconNormalizationInfo> m_cache;
    quint64 m_cacheGeneration = 0;
    bool m_normalizationEnabled = true;
    qreal m_iconScale = 1.0;

    // QML image providers are created per DockView, while DockModel is shared.
    // Keep only a bounded number of opaque raw sources for all providers and
    // replace entries atomically when a source is re-registered.
    static QMutex s_rawIconsMutex;
    static QCache<QString, QIcon> s_rawIcons;
    static constexpr int kRawIconCacheCapacity = 256;

    static constexpr int kAlphaThreshold = 25;
    static constexpr qreal kMinContentRatio = 0.92;
    static constexpr qreal kMaxEffectiveScale = 1.5;
    static constexpr qreal kMinMarginRatio = 0.06;
    static constexpr qreal kEdgeToEdgeFill = 0.88;
};

} // namespace krema
