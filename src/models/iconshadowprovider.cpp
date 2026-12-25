// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "iconshadowprovider.h"

#include "taskiconprovider.h"
#include "utils/surfacegeometry.h"

#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QQuickWindow>

#include <algorithm>
#include <array>

namespace krema
{

namespace
{

/// Keeps the picture out of the texture atlas: a shader needs a texture of its
/// own, and a dock of large icons would allocate the atlas for this alone.
class ShadowTexture : public QQuickTextureFactory
{
public:
    explicit ShadowTexture(const QImage &image)
        : m_image(image)
    {
    }

    QSGTexture *createTexture(QQuickWindow *window) const override
    {
        return window->createTextureFromImage(m_image);
    }

    QSize textureSize() const override
    {
        return m_image.size();
    }

    int textureByteCount() const override
    {
        return static_cast<int>(m_image.sizeInBytes());
    }

    QImage image() const override
    {
        return m_image;
    }

private:
    QImage m_image;
};

QImage softShadow(const QPixmap &icon)
{
    // Blurred beyond what a larger size could show, so it serves every zoom and
    // display scale.
    constexpr int iconSize = 48;
    constexpr qreal opacity = 0.9;
    constexpr int margin = iconSize * iconShadowMargin;
    constexpr int drop = iconSize * iconShadowDrop;
    // Three passes of a box blur come close to a Gaussian one and end after
    // exactly the spread.
    constexpr int passes = 3;
    constexpr int radius = iconSize * iconShadowSpread / passes;
    constexpr int extent = iconSize + 2 * margin;
    static_assert(margin == iconSize * iconShadowMargin && radius * passes == iconSize * iconShadowSpread);

    QImage image(extent, extent, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(QRect(margin, margin + drop, iconSize, iconSize), icon);
    painter.end();

    std::array<float, extent * extent> alpha;
    for (int y = 0; y < extent; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        std::transform(line, line + extent, alpha.begin() + y * extent, [](QRgb pixel) {
            return static_cast<float>(qAlpha(pixel));
        });
    }

    const auto blurLine = [&alpha](int start, int step) {
        std::array<float, extent> line;
        for (int i = 0; i < extent; ++i) {
            line[i] = alpha[start + i * step];
        }
        float sum = 0;
        for (int i = 0; i < radius; ++i) {
            sum += line[i];
        }
        for (int i = 0; i < extent; ++i) {
            sum += i + radius < extent ? line[i + radius] : 0;
            alpha[start + i * step] = sum / (2 * radius + 1);
            sum -= i >= radius ? line[i - radius] : 0;
        }
    };
    for (int pass = 0; pass < passes; ++pass) {
        for (int i = 0; i < extent; ++i) {
            blurLine(i * extent, 1);
            blurLine(i, extent);
        }
    }

    for (int y = 0; y < extent; ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        std::transform(alpha.begin() + y * extent, alpha.begin() + (y + 1) * extent, line, [](float value) {
            return qRgba(0, 0, 0, qRound(value * opacity));
        });
    }
    return image;
}

} // namespace

IconShadowProvider::IconShadowProvider(TaskIconProvider *icons)
    : QQuickImageProvider(QQuickImageProvider::Texture)
    , m_icons(icons)
{
}

QQuickTextureFactory *IconShadowProvider::requestTexture(const QString &id, QSize *size, const QSize &)
{
    // Its default size is the one the shadow is made for.
    const QImage shadow = softShadow(m_icons->requestPixmap(id, nullptr, QSize()));
    if (size) {
        *size = shadow.size();
    }
    return new ShadowTexture(shadow);
}

} // namespace krema
