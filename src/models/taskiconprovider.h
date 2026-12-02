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
    /// Bounding-box ratio: max(body width, height) / actualProbeDim (0.0–1.0).
    qreal contentRatio = 1.0;
    /// Alpha-weighted visual mass within the square bodyDim × bodyDim box
    /// (square≈1.0, squircle≈0.90, circle≈0.785).
    qreal squareFill = 1.0;
    /// Actual canvas dimension at which the icon was analyzed.
    int probeSize = 0;
    /// Visual body bounding rect within the probe image.
    QRect contentBounds;
};

/**
 * QML image provider for application icons.
 *
 * Resolves icon names via QIcon::fromTheme() and returns pixmaps
 * at the requested size. Optionally normalizes icon sizes by detecting
 * transparent padding and cropping/rescaling to fill the canvas.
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

    /// Load, rescale, and center an icon to a perceptually uniform target size.
    QPixmap normalizePixmap(const QIcon &icon, int targetSize, const IconNormalizationInfo &info, qreal iconScale);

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

    /// Alpha threshold for core icon body bounds (ignores faint baked drop shadows).
    static constexpr int kBodyAlphaThreshold = 96;
    /// Fallback alpha threshold for translucent icons with no opaque body pixels.
    static constexpr int kAlphaThreshold = 25;
    /// Alpha threshold below which pixels are ignored in optical area weighting.
    static constexpr int kMassAlphaThreshold = 64;
    /// Target canvas fill for a solid full square (1.0 squareFill).
    static constexpr qreal kTargetSquareFill = 0.84;
    /// Maximum canvas fill for circular / irregular icons (leaves ≥3% margin per side).
    static constexpr qreal kMaxFill = 0.94;
    /// Optical compensation exponent: targetFill = clamp(kTargetSquareFill / squareFill^p).
    static constexpr qreal kOpticalExponent = 0.35;
    /// Safety cap on upscaling tiny or heavily padded icons.
    static constexpr qreal kMaxEffectiveScale = 1.5;
};

} // namespace krema
