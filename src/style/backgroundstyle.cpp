// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "backgroundstyle.h"

#include "systemcolors.h"

#include <KColorScheme>
#include <KWindowEffects>

#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <utility>

namespace krema
{

void applyBackgroundToWindow(QWindow *window, BackgroundStyleType type, const QRegion &region)
{
    if (!window) {
        return;
    }

    // Always remove previous effects first
    removeBackgroundFromWindow(window);

    // Do not ask isEffectAvailable() here: KWin tells that blur is available only
    // after Krema started to create its windows. KWindowEffects remembers the
    // region and applies it as soon as the effect is there.
    switch (type) {
    case BackgroundStyleType::PanelInherit:
        // QML provides the header color with opacity.
        KWindowEffects::enableBlurBehind(window, true, region);
        KWindowEffects::enableBackgroundContrast(window, true, 1.0, 1.0, 1.0, region);
        break;
    case BackgroundStyleType::Acrylic:
    case BackgroundStyleType::LiquidGlass:
        KWindowEffects::enableBlurBehind(window, true, region);
        break;
    case BackgroundStyleType::Tinted:
    case BackgroundStyleType::Transparent:
        // No compositor effects — QML handles the background directly.
        break;
    }
}

void removeBackgroundFromWindow(QWindow *window)
{
    if (!window) {
        return;
    }

    KWindowEffects::enableBlurBehind(window, false);
    KWindowEffects::enableBackgroundContrast(window, false);
}

QRegion computePanelRegion(const QRect &panel, int cornerRadius)
{
    if (panel.isEmpty()) {
        return {};
    }
    if (cornerRadius <= 0) {
        return panel;
    }
    QPainterPath path;
    path.addRoundedRect(QRectF(panel), cornerRadius, cornerRadius);
    return QRegion(path.toFillPolygon().toPolygon());
}

QRegion computeInnerRegion(const QRectF &fill, qreal cornerRadius)
{
    // Absorbs float error of edges that are whole logical pixels.
    constexpr qreal tolerance = 0.01;
    const auto roundUp = [](qreal value) {
        return static_cast<int>(std::ceil(value - tolerance));
    };
    const auto roundDown = [](qreal value) {
        return static_cast<int>(std::floor(value + tolerance));
    };
    const int top = roundUp(fill.top());
    const int bottom = roundDown(fill.bottom());

    // Horizontal extent of a row at the narrowest point of the curve within it.
    // Equal neighbours form one rectangle.
    const auto spanOf = [&](int row) {
        const qreal depth = std::clamp(cornerRadius - std::min(row - fill.top(), fill.bottom() - row - 1), 0.0, cornerRadius);
        const qreal cut = cornerRadius - std::sqrt(cornerRadius * cornerRadius - depth * depth);
        return std::pair(roundUp(fill.left() + cut), roundDown(fill.right() - cut));
    };
    QRegion region;
    for (int row = top; row < bottom;) {
        const auto span = spanOf(row);
        int end = row + 1;
        while (end < bottom && spanOf(end) == span) {
            ++end;
        }
        if (span.first < span.second) {
            region += QRect(span.first, row, span.second - span.first, end - row);
        }
        row = end;
    }
    return region;
}

QColor computeBorderColor(BorderColorSource source, const QString &customColorHex)
{
    if (source == BorderColorSource::Custom) {
        const QColor color = QColor::fromString(customColorHex);
        if (color.isValid()) {
            return color;
        }
    }

    return source == BorderColorSource::Accent ? SystemColors::accent() : SystemColors::header();
}

QColor computeBackgroundColor(BackgroundStyleType type, const QString &tintColorHex, qreal opacity, bool useAccentColor, bool useSystemColor)
{
    // The glass has colors of its own.
    if (type == BackgroundStyleType::Transparent || type == BackgroundStyleType::LiquidGlass) {
        return Qt::transparent;
    }

    QColor color;

    switch (type) {
    case BackgroundStyleType::PanelInherit:
    case BackgroundStyleType::Acrylic: {
        if (useAccentColor) {
            KColorScheme scheme(QPalette::Normal, KColorScheme::Selection);
            color = scheme.background(KColorScheme::NormalBackground).color();
        }
        if (!useAccentColor || !color.isValid()) {
            KColorScheme scheme(QPalette::Normal, KColorScheme::Header);
            color = scheme.background(KColorScheme::NormalBackground).color();
        }
        break;
    }

    case BackgroundStyleType::Tinted: {
        if (useSystemColor) {
            // System color mode: same as PanelInherit/Acrylic (Header or Selection)
            if (useAccentColor) {
                KColorScheme scheme(QPalette::Normal, KColorScheme::Selection);
                color = scheme.background(KColorScheme::NormalBackground).color();
            }
            if (!useAccentColor || !color.isValid()) {
                KColorScheme scheme(QPalette::Normal, KColorScheme::Header);
                color = scheme.background(KColorScheme::NormalBackground).color();
            }
        } else {
            color = QColor::fromString(tintColorHex);
            if (!color.isValid()) {
                KColorScheme scheme(QPalette::Normal, KColorScheme::Header);
                color = scheme.background(KColorScheme::NormalBackground).color();
            }
        }
        break;
    }

    default:
        break;
    }

    color.setAlphaF(static_cast<float>(opacity));
    return color;
}

bool styleUsesBlur(BackgroundStyleType type, bool glassDrawn)
{
    return type == BackgroundStyleType::PanelInherit || type == BackgroundStyleType::Acrylic || (type == BackgroundStyleType::LiquidGlass && !glassDrawn);
}

bool isStyleAvailable(BackgroundStyleType /* type */)
{
    return true;
}

} // namespace krema
