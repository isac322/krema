// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "iconshadowitem.h"

#include "utils/surfacegeometry.h"

#include <QQmlEngine>
#include <QQuickWindow>
#include <QRunnable>
#include <QSGTexture>
#include <QSGTextureProvider>
#include <QVarLengthArray>

#include <algorithm>
#include <cmath>
#include <utility>

namespace krema
{

/// Lives in the render thread.
class IconMask::Provider : public QSGTextureProvider
{
public:
    void setSource(QSGTextureProvider *source)
    {
        if (m_source == source) {
            return;
        }
        if (m_source) {
            disconnect(m_source, nullptr, this, nullptr);
        }
        m_source = source;
        if (m_source) {
            connect(m_source, &QSGTextureProvider::textureChanged, this, &QSGTextureProvider::textureChanged, Qt::DirectConnection);
        }
        Q_EMIT textureChanged();
    }

    QSGTexture *texture() const override
    {
        QSGTexture *texture = m_source ? m_source->texture() : nullptr;
        if (!texture || !texture->isAtlasTexture() || texture->mipmapFiltering() == QSGTexture::None) {
            return texture;
        }
        QSGTexture *own = texture->removedFromAtlas();
        if (!own) {
            return texture;
        }
        own->setFiltering(texture->filtering());
        own->setMipmapFiltering(texture->mipmapFiltering());
        return own;
    }

private:
    QPointer<QSGTextureProvider> m_source;
};

IconMask::IconMask(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

IconMask::~IconMask()
{
    IconMask::releaseResources();
}

void IconMask::setSource(QQuickItem *source)
{
    m_source = source;
    update();
}

void IconMask::refresh()
{
    update();
}

bool IconMask::isTextureProvider() const
{
    return true;
}

QSGTextureProvider *IconMask::textureProvider() const
{
    if (!m_provider) {
        m_provider = new Provider;
        m_provider->setSource(m_source && m_source->isTextureProvider() ? m_source->textureProvider() : nullptr);
    }
    return m_provider;
}

QSGNode *IconMask::updatePaintNode(QSGNode *, UpdatePaintNodeData *)
{
    if (m_provider) {
        m_provider->setSource(m_source && m_source->isTextureProvider() ? m_source->textureProvider() : nullptr);
    }
    return nullptr;
}

void IconMask::releaseResources()
{
    if (m_provider) {
        // Deleted where it is used.
        window()->scheduleRenderJob(QRunnable::create([provider = std::exchange(m_provider, nullptr)] {
                                        delete provider;
                                    }),
                                    QQuickWindow::AfterSynchronizingStage);
    }
}

void IconMask::invalidateSceneGraph()
{
    delete std::exchange(m_provider, nullptr);
}

IconShadowItem::IconShadowItem(QQuickItem *parent)
    : QQuickItem(parent)
    , m_mask(new IconMask(this))
{
}

IconShadowItem::~IconShadowItem()
{
    if (m_layer) {
        m_layer->remove(this);
    }
}

QQuickItem *IconShadowItem::icon() const
{
    return m_icon;
}

void IconShadowItem::setIcon(QQuickItem *icon)
{
    if (m_icon != icon) {
        m_icon = icon;
        m_mask->setSource(icon);
        Q_EMIT iconChanged();
    }
}

QQuickItem *IconShadowItem::mask() const
{
    return m_mask;
}

void IconShadowItem::refreshMask()
{
    m_mask->refresh();
}

IconShadowLayer *IconShadowItem::shadowLayer() const
{
    return m_layer;
}

void IconShadowItem::setShadowLayer(IconShadowLayer *layer)
{
    if (m_layer == layer) {
        return;
    }
    if (m_layer) {
        m_layer->remove(this);
    }
    m_layer = layer;
    if (m_layer) {
        m_layer->add(this);
    }
    Q_EMIT shadowLayerChanged();
}

QQuickItem *IconShadowItem::firstMask() const
{
    return m_neighbors[0].mask;
}

QRectF IconShadowItem::firstRect() const
{
    return m_neighbors[0].rect;
}

QQuickItem *IconShadowItem::secondMask() const
{
    return m_neighbors[1].mask;
}

QRectF IconShadowItem::secondRect() const
{
    return m_neighbors[1].rect;
}

void IconShadowItem::setNeighbors(const std::array<Neighbor, 2> &neighbors)
{
    // Icons that only move along with their neighbors stay where they are to
    // each other, up to rounding: nothing to draw anew.
    const auto moved = [](const QRectF &from, const QRectF &to) {
        constexpr qreal tolerance = 1e-4;
        return std::abs(from.x() - to.x()) > tolerance || std::abs(from.y() - to.y()) > tolerance || std::abs(from.width() - to.width()) > tolerance
            || std::abs(from.height() - to.height()) > tolerance;
    };
    using Signal = void (IconShadowItem::*)();
    constexpr std::array<Signal, 2> maskChanges{&IconShadowItem::firstMaskChanged, &IconShadowItem::secondMaskChanged};
    constexpr std::array<Signal, 2> rectChanges{&IconShadowItem::firstRectChanged, &IconShadowItem::secondRectChanged};
    for (std::size_t slot = 0; slot < neighbors.size(); ++slot) {
        Neighbor &current = m_neighbors[slot];
        const Neighbor &next = neighbors[slot];
        if (current.mask != next.mask) {
            current.mask = next.mask;
            Q_EMIT(this->*maskChanges[slot])();
        }
        if (moved(current.rect, next.rect)) {
            current.rect = next.rect;
            Q_EMIT(this->*rectChanges[slot])();
        }
    }
}

IconShadowLayer::IconShadowLayer(QQuickItem *parent)
    : QQuickItem(parent)
{
}

void IconShadowLayer::registerTypes()
{
    [[maybe_unused]] static const int layerId = qmlRegisterType<IconShadowLayer>("com.bhyoo.krema", 1, 0, "IconShadowLayer");
    [[maybe_unused]] static const int itemId = qmlRegisterType<IconShadowItem>("com.bhyoo.krema", 1, 0, "IconShadowItem");
}

void IconShadowLayer::add(IconShadowItem *shadow)
{
    m_shadows.append(shadow);
    m_drawn.clear();
}

void IconShadowLayer::remove(IconShadowItem *shadow)
{
    m_shadows.removeOne(shadow);
    m_drawn.clear();
}

void IconShadowLayer::itemChange(ItemChange change, const ItemChangeData &value)
{
    if (change == ItemSceneChange) {
        disconnect(m_frameConnection);
        if (value.window) {
            // On the GUI thread, right before the frame takes over the items.
            m_frameConnection = connect(value.window, &QQuickWindow::afterAnimating, this, &IconShadowLayer::updateNeighbors);
        }
    }
    QQuickItem::itemChange(change, value);
}

IconShadowLayer::Drawn IconShadowLayer::drawn(const IconShadowItem *shadow) const
{
    Drawn result;
    result.size = shadow->size();
    result.visible = shadow->isVisible() && !result.size.isEmpty();
    // An icon that was picked up leaves its slot behind, fully transparent.
    for (const QQuickItem *item = shadow; result.visible && item && item != this; item = item->parentItem()) {
        result.visible = item->opacity() > 0;
    }
    if (result.visible) {
        result.toLayer = shadow->itemTransform(const_cast<IconShadowLayer *>(this), nullptr);
    }
    return result;
}

void IconShadowLayer::updateNeighbors()
{
    QList<Drawn> now;
    now.reserve(m_shadows.size());
    for (const IconShadowItem *shadow : std::as_const(m_shadows)) {
        now.append(drawn(shadow));
    }
    if (now == m_drawn) {
        return;
    }
    m_drawn = now;

    QVarLengthArray<QRectF, 64> rects;
    for (const Drawn &icon : std::as_const(m_drawn)) {
        rects.append(icon.visible ? icon.toLayer.mapRect(QRectF(QPointF(), icon.size)) : QRectF());
    }
    for (qsizetype i = 0; i < m_shadows.size(); ++i) {
        std::array<IconShadowItem::Neighbor, 2> neighbors;
        if (m_drawn[i].visible) {
            const qreal reach = rects[i].width() * iconShadowMargin;
            const QRectF shadow = rects[i].adjusted(-reach, -reach, reach, reach);
            std::array<qsizetype, 2> nearest{-1, -1};
            std::array<qreal, 2> covered{0, 0};
            for (qsizetype j = 0; j < m_shadows.size(); ++j) {
                const QRectF common = j == i ? QRectF() : shadow.intersected(rects[j]);
                const qreal area = common.width() * common.height();
                if (area > covered[0]) {
                    nearest = {j, nearest[0]};
                    covered = {area, covered[0]};
                } else if (area > covered[1]) {
                    nearest[1] = j;
                    covered[1] = area;
                }
            }
            // By their order in the dock: a moving pointer must not swap them.
            std::ranges::sort(nearest);
            const QTransform fromLayer = m_drawn[i].toLayer.inverted();
            const qreal unit = 1 / m_drawn[i].size.width();
            for (std::size_t slot = 0; slot < neighbors.size(); ++slot) {
                if (const qsizetype j = nearest[slot]; j >= 0) {
                    const QRectF rect = fromLayer.mapRect(rects[j]);
                    neighbors[slot] = {m_shadows[j]->mask(), QRectF(rect.topLeft() * unit, rect.size() * unit)};
                }
            }
        }
        m_shadows[i]->setNeighbors(neighbors);
    }
}

} // namespace krema
