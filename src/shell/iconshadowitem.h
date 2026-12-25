// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QTransform>

#include <array>

namespace krema
{

class IconShadowLayer;

/**
 * The texture of an icon, for shaders. Shaders can hold on to it while the icon
 * switches to a layer and back. For an icon drawn with mipmaps it is the one
 * that the icon itself uses: asking for the plain one would allocate and fill a
 * texture atlas that nothing else needs.
 */
class IconMask : public QQuickItem
{
    Q_OBJECT

public:
    explicit IconMask(QQuickItem *parent = nullptr);
    ~IconMask() override;

    void setSource(QQuickItem *source);
    /// The source has another texture provider than before.
    void refresh();

    [[nodiscard]] bool isTextureProvider() const override;
    [[nodiscard]] QSGTextureProvider *textureProvider() const override;

protected:
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *data) override;
    void releaseResources() override;

private Q_SLOTS:
    void invalidateSceneGraph(); // called by Qt Quick, by name

private:
    class Provider;

    QPointer<QQuickItem> m_source;
    mutable Provider *m_provider = nullptr;
};

/**
 * Base of IconShadow.qml: has the size of its icon and knows the two icons that
 * its shadow reaches furthest over. A translucent icon would show the shadow,
 * so it is cut out under them.
 */
class IconShadowItem : public QQuickItem
{
    Q_OBJECT
    /// The icon as drawn (a texture provider), filling this item.
    Q_PROPERTY(QQuickItem *icon READ icon WRITE setIcon NOTIFY iconChanged REQUIRED)
    Q_PROPERTY(QQuickItem *mask READ mask CONSTANT)
    /// Where the icons beside it have their shadows, or null for a lone icon.
    Q_PROPERTY(krema::IconShadowLayer *shadowLayer READ shadowLayer WRITE setShadowLayer NOTIFY shadowLayerChanged)
    /// Those icons, and where they are, in sizes of this one. Empty for none.
    Q_PROPERTY(QQuickItem *firstMask READ firstMask NOTIFY firstMaskChanged)
    Q_PROPERTY(QRectF firstRect READ firstRect NOTIFY firstRectChanged)
    Q_PROPERTY(QQuickItem *secondMask READ secondMask NOTIFY secondMaskChanged)
    Q_PROPERTY(QRectF secondRect READ secondRect NOTIFY secondRectChanged)

public:
    struct Neighbor {
        QPointer<QQuickItem> mask;
        QRectF rect;
    };

    explicit IconShadowItem(QQuickItem *parent = nullptr);
    ~IconShadowItem() override;

    [[nodiscard]] QQuickItem *icon() const;
    void setIcon(QQuickItem *icon);
    [[nodiscard]] QQuickItem *mask() const;
    /// To call when a layer of the icon came or went.
    Q_INVOKABLE void refreshMask();
    [[nodiscard]] IconShadowLayer *shadowLayer() const;
    void setShadowLayer(IconShadowLayer *layer);
    [[nodiscard]] QQuickItem *firstMask() const;
    [[nodiscard]] QRectF firstRect() const;
    [[nodiscard]] QQuickItem *secondMask() const;
    [[nodiscard]] QRectF secondRect() const;

    void setNeighbors(const std::array<Neighbor, 2> &neighbors);

Q_SIGNALS:
    void iconChanged();
    void shadowLayerChanged();
    void firstMaskChanged();
    void firstRectChanged();
    void secondMaskChanged();
    void secondRectChanged();

private:
    QPointer<QQuickItem> m_icon;
    IconMask *m_mask;
    QPointer<IconShadowLayer> m_layer;
    std::array<Neighbor, 2> m_neighbors;
};

/**
 * Lies under all icons of a dock and holds their shadows, so that none falls on
 * a neighbor. Tells each shadow about its neighbors, once per frame and in C++:
 * bindings for that would more than double the CPU time of the hover zoom.
 */
class IconShadowLayer : public QQuickItem
{
    Q_OBJECT

public:
    explicit IconShadowLayer(QQuickItem *parent = nullptr);

    /// Makes both types known to QML. Call it before an engine loads QML.
    static void registerTypes();

    void add(IconShadowItem *shadow);
    void remove(IconShadowItem *shadow);

protected:
    void itemChange(ItemChange change, const ItemChangeData &value) override;

private:
    struct Drawn {
        QTransform toLayer;
        QSizeF size;
        bool visible = false;
        bool operator==(const Drawn &) const = default;
    };

    [[nodiscard]] Drawn drawn(const IconShadowItem *shadow) const;
    void updateNeighbors();

    QList<IconShadowItem *> m_shadows;
    /// As of the last frame, in the order of m_shadows.
    QList<Drawn> m_drawn;
    QMetaObject::Connection m_frameConnection;
};

} // namespace krema
