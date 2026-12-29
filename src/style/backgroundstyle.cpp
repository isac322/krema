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

namespace
{

/// panelShape() of corner.glsl with smooth corners: distance to the edge of the
/// point that is @p x and @p y away from the sides of a corner.
qreal smoothCornerDistance(qreal x, qreal y, const QSizeF &halfSize, qreal radius, qreal span)
{
    const auto circular = [&](qreal half) {
        return std::clamp((span - half / radius) / (span - 1), 0.0, 1.0);
    };
    const qreal reach = span * radius;
    const qreal ax = std::max(reach - x, 0.0) / reach;
    const qreal ay = std::max(reach - y, 0.0) / reach;
    const qreal length = std::hypot(ax, ay);
    const qreal major = std::max(ax, ay);
    const qreal t = major > 0 ? std::min(ax, ay) / major : 0;
    const qreal rho = 1 + t * t * (0.290091 + t * (1.009841 + t * (-2.371583 + t * (1.325566 + t * (-0.373452 + t * (0.618094 - 0.355447 * t))))));
    const qreal smooth = reach * (length - 1 - (rho - 1) * std::min(length, 1.0));
    const qreal circle = std::hypot(std::max(radius - x, 0.0), std::max(radius - y, 0.0)) - radius;
    return std::lerp(smooth, circle, std::lerp(circular(halfSize.width()), circular(halfSize.height()), std::clamp(ay > ax ? t - 0.5 : 1.5 - t, 0.0, 1.0)));
}

/// How far the edge of a corner is from the side, @p y below the top.
qreal cornerCut(qreal y, const QSizeF &halfSize, qreal radius, CornerShape shape)
{
    radius = std::min({radius, halfSize.width(), halfSize.height()});
    if (radius <= 0) {
        return 0;
    }
    if (shape == CornerShape::Round) {
        const qreal depth = std::clamp(radius - y, 0.0, radius);
        return radius - std::sqrt(radius * radius - depth * depth);
    }
    constexpr qreal span = 1.528665;
    if (y >= span * radius) {
        return 0;
    }
    qreal outside = 0;
    qreal inside = span * radius;
    while (inside - outside > 0.01) {
        const qreal x = (outside + inside) / 2;
        (smoothCornerDistance(x, y, halfSize, radius, span) > 0 ? outside : inside) = x;
    }
    return inside;
}

} // namespace

QRegion computeInnerRegion(const QRectF &fill, qreal cornerRadius, CornerShape shape)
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
        const qreal cut = cornerCut(std::min(row - fill.top(), fill.bottom() - row - 1), fill.size() / 2, cornerRadius, shape);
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
