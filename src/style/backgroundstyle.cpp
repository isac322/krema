// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "backgroundstyle.h"

#include "systemcolors.h"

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
    // Liquid Glass has colors of its own.
    if (type == BackgroundStyleType::Transparent || type == BackgroundStyleType::LiquidGlass) {
        return Qt::transparent;
    }

    QColor color;
    if (type == BackgroundStyleType::Tinted && !useSystemColor) {
        color = QColor::fromString(tintColorHex);
    } else if (useAccentColor) {
        color = SystemColors::accent();
    } else if (type == BackgroundStyleType::Acrylic) {
        color = SystemColors::acrylic();
    }
    if (!color.isValid()) {
        color = SystemColors::header();
    }

    color.setAlphaF(static_cast<float>(opacity));
    return color;
}

bool styleReadsBackdrop(BackgroundStyleType type)
{
    return type == BackgroundStyleType::Acrylic || type == BackgroundStyleType::LiquidGlass;
}

qreal acrylicColorRatio(bool useAccentColor)
{
    return useAccentColor ? 1 : SystemColors::isLight() ? 0 : 0.15 / 0.96;
}

bool styleUsesBlur(BackgroundStyleType type, bool materialDrawn)
{
    return type == BackgroundStyleType::PanelInherit || (styleReadsBackdrop(type) && !materialDrawn);
}

bool isStyleAvailable(BackgroundStyleType /* type */)
{
    return true;
}

} // namespace krema
