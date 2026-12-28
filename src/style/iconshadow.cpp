// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "iconshadow.h"

#include "utils/surfacegeometry.h"

#include <QImage>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGMaterialShader>
#include <QSGTextureProvider>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <numbers>

namespace krema
{

namespace
{

/// The uniform block of icon_shadow.frag after the matrix and the opacity.
struct Uniforms {
    float placeholderRadius = -1;
    float cutout = 0;
    float outlineSize = 1;
    QVector4D icon;
    QVector4D panel;
    QVector4D lamp;
    QVector4D spread;
    QVector4D ground;
    QVector4D ink;
};
static_assert(sizeof(QVector4D) == 16 && offsetof(Uniforms, icon) == 12 && sizeof(Uniforms) == 108);

constexpr int opacityOffset = 64;
constexpr int uniformsOffset = 68;

class ShadowMaterial : public QSGMaterial
{
public:
    ShadowMaterial()
    {
        setFlag(Blending);
    }

    QSGMaterialType *type() const override
    {
        static QSGMaterialType type;
        return &type;
    }

    int compare(const QSGMaterial *other) const override
    {
        return this == other ? 0 : (this < other ? -1 : 1);
    }

    QSGMaterialShader *createShader(QSGRendererInterface::RenderMode) const override;

    Uniforms uniforms;
    QSGTexture *texture = nullptr;
};

class ShadowShader : public QSGMaterialShader
{
public:
    ShadowShader()
    {
        setShaderFileName(VertexStage, QStringLiteral(":/qml/shaders/icon_shadow.vert.qsb"));
        setShaderFileName(FragmentStage, QStringLiteral(":/qml/shaders/icon_shadow.frag.qsb"));
    }

    bool updateUniformData(RenderState &state, QSGMaterial *newMaterial, QSGMaterial *) override
    {
        char *data = state.uniformData()->data();
        if (state.isMatrixDirty()) {
            const QMatrix4x4 matrix = state.combinedMatrix();
            std::memcpy(data, matrix.constData(), opacityOffset);
        }
        if (state.isOpacityDirty()) {
            const float opacity = state.opacity();
            std::memcpy(data + opacityOffset, &opacity, sizeof(opacity));
        }
        std::memcpy(data + uniformsOffset, &static_cast<ShadowMaterial *>(newMaterial)->uniforms, sizeof(Uniforms));
        return true;
    }

    void updateSampledImage(RenderState &state, int, QSGTexture **texture, QSGMaterial *newMaterial, QSGMaterial *) override
    {
        QSGTexture *outline = static_cast<ShadowMaterial *>(newMaterial)->texture;
        if (outline->isAtlasTexture()) {
            outline = outline->removedFromAtlas(state.resourceUpdateBatch());
        }
        outline->setFiltering(QSGTexture::Linear);
        outline->setMipmapFiltering(QSGTexture::Linear);
        outline->commitTextureOperations(state.rhi(), state.resourceUpdateBatch());
        *texture = outline;
    }
};

QSGMaterialShader *ShadowMaterial::createShader(QSGRendererInterface::RenderMode) const
{
    return new ShadowShader;
}

/// Lives on the render thread. Follows the texture of its provider, which can
/// be replaced or drawn anew without the item being told.
class ShadowNode : public QObject, public QSGGeometryNode
{
public:
    explicit ShadowNode(QQuickWindow *window)
        : m_geometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
        , m_window(window)
    {
        setGeometry(&m_geometry);
        setMaterial(&material);
        setFlag(UsePreprocess);
    }

    void setProvider(QSGTextureProvider *provider)
    {
        if (m_provider == provider) {
            return;
        }
        if (m_provider) {
            disconnect(m_provider, nullptr, this, nullptr);
        }
        m_provider = provider;
        if (m_provider) {
            connect(
                m_provider,
                &QSGTextureProvider::textureChanged,
                this,
                [this]() {
                    markDirty(DirtyMaterial);
                },
                Qt::DirectConnection);
        }
    }

    void preprocess() override
    {
        QSGTexture *texture = m_provider ? m_provider->texture() : nullptr;
        if (auto *dynamic = qobject_cast<QSGDynamicTexture *>(texture)) {
            dynamic->updateTexture();
        }
        material.uniforms.placeholderRadius = texture ? -1.0F : placeholderRadius;
        material.uniforms.outlineSize = texture ? static_cast<float>(std::max(1, texture->textureSize().width())) : 1.0F;
        // The sampler needs a texture even where the shader does not read it.
        if (!texture) {
            if (!m_blank) {
                QImage pixel(1, 1, QImage::Format_ARGB32_Premultiplied);
                pixel.fill(Qt::transparent);
                m_blank.reset(m_window->createTextureFromImage(pixel));
            }
            texture = m_blank.get();
        }
        material.texture = texture;
    }

    void setArea(const QRectF &area)
    {
        if (area != m_area) {
            m_area = area;
            // Texture coordinates are positions: the batch renderer may
            // transform the vertices themselves.
            QSGGeometry::updateTexturedRectGeometry(&m_geometry, area, area);
            markDirty(DirtyGeometry);
        }
    }

    ShadowMaterial material;
    float placeholderRadius = 0;

private:
    QSGGeometry m_geometry;
    QRectF m_area;
    QPointer<QSGTextureProvider> m_provider;
    std::unique_ptr<QSGTexture> m_blank;
    QQuickWindow *m_window;
};

QRectF squareAround(QPointF centre, qreal reach)
{
    return {centre.x() - reach, centre.y() - reach, 2 * reach, 2 * reach};
}

} // namespace

void IconShadowLayer::registerTypes()
{
    // Every dock and the settings window call this; the types are process-wide.
    [[maybe_unused]] static const int layerId = qmlRegisterType<IconShadowLayer>("com.bhyoo.krema", 1, 0, "IconShadowLayer");
    [[maybe_unused]] static const int itemId = qmlRegisterType<IconShadowItem>("com.bhyoo.krema", 1, 0, "IconShadowItem");
}

IconShadowItem::IconShadowItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &IconShadowItem::changed, this, &QQuickItem::update);
}

IconShadowLayer *IconShadowItem::lighting() const
{
    return m_lighting;
}

void IconShadowItem::setLighting(IconShadowLayer *lighting)
{
    if (m_lighting == lighting) {
        return;
    }
    if (m_lighting) {
        disconnect(m_lighting, &IconShadowLayer::changed, this, &QQuickItem::update);
    }
    m_lighting = lighting;
    if (m_lighting) {
        connect(m_lighting, &IconShadowLayer::changed, this, &QQuickItem::update);
    }
    update();
    Q_EMIT lightingChanged();
}

QQuickItem *IconShadowItem::outline() const
{
    return m_outline;
}

void IconShadowItem::setOutline(QQuickItem *outline)
{
    if (m_outline == outline) {
        return;
    }
    m_outline = outline;
    update();
    Q_EMIT outlineChanged();
}

QSGNode *IconShadowItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    auto *node = static_cast<ShadowNode *>(oldNode);
    if (!m_lighting || window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new ShadowNode(window());
    }
    const IconShadowLayer &light = *m_lighting;

    const QPointF shift = m_vertical ? QPointF(0, m_shift) : QPointF(m_shift, 0);
    const QPointF centre = m_origin + (QPointF(m_icon.x(), m_icon.y()) - m_origin) * m_zoom + shift;
    const qreal size = m_icon.z() * m_zoom;
    const qreal softness = std::max(light.lightRadius, 0.5);

    const qreal onDesktop = shadowEnlargement(light.lightZ, light.panelElevation + light.iconElevation);
    const qreal onPanel = light.panelCatches ? shadowEnlargement(light.lightZ - light.panelElevation, light.iconElevation) : onDesktop;
    const QPointF lamp = light.panel.center() + QPointF(light.lightX, light.lightY);

    // Half the icon, or half its diagonal if it is turned, and the blur.
    const qreal reach = size / 2 * (m_icon.w() == 0 ? 1.0 : std::numbers::sqrt2) + 2.6 * softness;
    QRectF area = squareAround(lamp + (centre - lamp) * onPanel, reach * onPanel);
    if (light.desktopCatches) {
        area |= squareAround(lamp + (centre - lamp) * onDesktop, reach * onDesktop);
    }
    node->setArea(area);

    Uniforms &u = node->material.uniforms;
    u.cutout = m_cutout;
    u.icon = QVector4D(centre.x(), centre.y(), size, m_icon.w());
    u.panel = QVector4D(light.panel.center().x(), light.panel.center().y(), light.panel.width() / 2, light.panel.height() / 2);
    u.lamp = QVector4D(lamp.x(), lamp.y(), softness, light.footprintShown ? 1 : 0);
    u.spread = QVector4D(onPanel, onDesktop, shadowEnlargement(light.lightZ, light.panelElevation), light.panelCasts && light.panelElevation > 0 ? 1 : 0);
    u.ground = QVector4D(std::min({light.cornerRadius, light.panel.width() / 2, light.panel.height() / 2}),
                         light.desktopCatches ? 1 : 0,
                         light.shadedUnderPanel ? 1 : 0,
                         light.iconsCover ? 1 : 0);
    u.ink = QVector4D(light.shadowColor.redF(), light.shadowColor.greenF(), light.shadowColor.blueF(), light.intensity);
    node->placeholderRadius = m_placeholderRadius * m_zoom;
    node->setProvider(m_outline && m_outline->isTextureProvider() ? m_outline->textureProvider() : nullptr);
    node->markDirty(QSGNode::DirtyMaterial);
    return node;
}

} // namespace krema
