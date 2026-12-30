// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "materialeffect.h"

#include <core/rendertarget.h>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <opengl/eglcontext.h>
#include <opengl/glframebuffer.h>
#include <opengl/glshader.h>
#include <opengl/glshadermanager.h>
#include <opengl/gltexture.h>
#include <opengl/glvertexbuffer.h>
#include <scene/windowitem.h>
#include <window.h>

#include <QFile>
#include <QLoggingCategory>

#include <algorithm>
#include <cmath>

using namespace KWin;

Q_LOGGING_CATEGORY(KREMA_MATERIAL, "krema.kwin.material", QtWarningMsg)

namespace krema
{

namespace
{

// Vertices of the quad that fills an offscreen texture.
constexpr int s_fullQuad = 6;

// Texture sizes are multiples of this, which every pyramid level divides.
constexpr int s_sizeStep = 128;
constexpr int s_maxLevels = 7;

/// How far around the panel Liquid Glass reads, in logical pixels. Frost would reach
/// further, but a Mac repeats the edge of this area too.
constexpr double s_backdropMargin = 14.0;

// Texels of the last pyramid level that acrylicBlurred() reads beyond the panel. The
// mirror image fills them.
constexpr int s_mirroredBefore = 2;
constexpr int s_mirroredAfter = 3;

/// Pyramid levels that the material reads: for glassColor() glassLevel() of the
/// widest blur it asks for, rounded up.
int pyramidLevels(const Material &material)
{
    if (material.acrylic) {
        // Up to the wider of the two that acrylicBlurred() mixes.
        return std::max(int(std::floor(0.5 * std::log2((material.blur * material.blur + 1.2) / 1.619))) + 2, 1);
    }
    const double diffusion = material.diffusion;
    const double radius = 1.6 * (diffusion > 0.5 ? 8.0 : 3.0 * diffusion);
    const double level = std::log2(radius < 2.0 ? 0.5 * radius + 1.0 : radius);
    return std::clamp(int(std::ceil(level)) + 1, 1, s_maxLevels);
}

/// Texture size for a needed one. Has slack in both directions, so that a
/// panel that changes its size in every frame soon stops reallocating.
QSize textureSize(const MaterialTexture *current, const QSize &needed)
{
    const auto length = [](int now, int wanted) {
        if (now >= wanted && now <= wanted + 4 * s_sizeStep) {
            return now;
        }
        return (wanted + s_sizeStep - 1) / s_sizeStep * s_sizeStep;
    };
    const QSize size = current ? current->size() : QSize(0, 0);
    return QSize(length(size.width(), needed.width()), length(size.height(), needed.height()));
}

/// Source of a shader with those of ours that it includes. KWin adds its own, and
/// would look for ours among them.
QByteArray shaderSource(const QString &name)
{
    QFile file(QStringLiteral(KREMA_SHADERS "/") + name);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QByteArray source = file.readAll();
    static constexpr QByteArrayView include = "#include \"";
    for (auto at = source.indexOf(include); at >= 0; at = source.indexOf(include, at)) {
        const auto start = at + include.size();
        const auto end = source.indexOf('"', start);
        const QByteArray included = shaderSource(QString::fromLatin1(source.sliced(start, end - start)));
        if (included.isEmpty()) {
            at = end;
        } else {
            source.replace(at, end + 1 - at, included);
        }
    }
    return source;
}

QPointF roundedPoint(const QPointF &point)
{
    return QPointF(std::round(point.x()), std::round(point.y()));
}

/// Two triangles; @p texture is the texture coordinate of the top left corner,
/// which grows with the position.
GLVertex2D *appendQuad(GLVertex2D *out, const RectF &rect, const QPointF &texture)
{
    const auto vertex = [&](double x, double y) {
        return GLVertex2D{
            .position = QVector2D(x, y),
            .texcoord = QVector2D(x - rect.left() + texture.x(), y - rect.top() + texture.y()),
        };
    };
    *out++ = vertex(rect.left(), rect.top());
    *out++ = vertex(rect.right(), rect.bottom());
    *out++ = vertex(rect.left(), rect.bottom());
    *out++ = vertex(rect.left(), rect.top());
    *out++ = vertex(rect.right(), rect.top());
    *out++ = vertex(rect.right(), rect.bottom());
    return out;
}

} // namespace

MaterialTexture::MaterialTexture(GLenum format, const QSize &size, int levels)
    : m_format(format)
    , m_size(size)
    , m_levels(levels)
{
    glGenTextures(1, &m_id);
    bind();
    glTexStorage2D(GL_TEXTURE_2D, levels, format, size.width(), size.height());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    m_attachment = GLTexture::createNonOwningWrapper(m_id, format, size);
    m_framebuffer = makeRoomy<GLFramebuffer>(m_attachment.get());
}

MaterialTexture::~MaterialTexture()
{
    glDeleteTextures(1, &m_id);
}

void MaterialTexture::bind() const
{
    glBindTexture(GL_TEXTURE_2D, m_id);
}

MaterialEffect::MaterialEffect()
{
    if (!loadShaders()) {
        // Without the global, clients keep drawing their own background.
        qCWarning(KREMA_MATERIAL) << "Failed to load the shaders";
        return;
    }

    m_manager = new MaterialManager;
    connect(m_manager, &MaterialManager::changed, this, [this](SurfaceInterface *surface) {
        if (EffectWindow *w = effects->findWindow(surface)) {
            updateWindow(w);
        }
    });
    // A surface can get its material before KWin makes a window of it.
    connect(effects, &EffectsHandler::windowAdded, this, &MaterialEffect::updateWindow);
    connect(effects, &EffectsHandler::windowDeleted, this, &MaterialEffect::removeWindow);
    connect(effects, &EffectsHandler::viewRemoved, this, &MaterialEffect::removeView);
}

MaterialEffect::~MaterialEffect()
{
    if (m_manager) {
        m_manager->disconnect(this);
        m_manager->retire();
    }
    effects->makeOpenGLContextCurrent();
    m_windows.clear();
}

bool MaterialEffect::supported()
{
    if (!effects->isOpenGLCompositing()) {
        return false;
    }
    // Mip levels as render targets and textureLod(): OpenGL 3.1 or ES 3.0.
    const EglContext *context = effects->openglContext();
    return context && context->hasVersion(Version(3, 0)) && context->glslVersion() >= Version(1, 40) && context->supportsTextureStorage();
}

bool MaterialEffect::loadShaders()
{
    const QByteArray vertex = shaderSource(QStringLiteral("material.vert"));
    const auto load = [&vertex](const QString &fragment) -> std::unique_ptr<GLShader> {
        auto shader = ShaderManager::instance()->generateCustomShader(ShaderTrait::MapTexture, vertex, shaderSource(fragment));
        // KWin 6.6 returns a broken shader instead of null.
        if (shader && shader->uniformLocation("modelViewProjectionMatrix") < 0) {
            shader.reset();
        }
        return shader;
    };

    m_backdropPass.shader = load(QStringLiteral("backdrop.frag"));
    m_pyramidPass.shader = load(QStringLiteral("pyramid.frag"));
    m_materialPass.shader = load(QStringLiteral("material.frag"));
    if (!m_backdropPass.shader || !m_pyramidPass.shader || !m_materialPass.shader) {
        return false;
    }

    m_backdropPass.captured = m_backdropPass.shader->uniformLocation("captured");
    m_backdropPass.mirrorEdge = m_backdropPass.shader->uniformLocation("mirrorEdge");
    m_backdropPass.backdropSize = m_backdropPass.shader->uniformLocation("backdropSize");
    m_backdropPass.pyramidSize = m_backdropPass.shader->uniformLocation("pyramidSize");
    m_backdropPass.pyramidOrigin = m_backdropPass.shader->uniformLocation("pyramidOrigin");
    m_backdropPass.deviceScale = m_backdropPass.shader->uniformLocation("deviceScale");
    m_backdropPass.whiteLevel = m_backdropPass.shader->uniformLocation("whiteLevel");
    m_pyramidPass.texel = m_pyramidPass.shader->uniformLocation("texel");
    m_pyramidPass.content = m_pyramidPass.shader->uniformLocation("content");
    m_pyramidPass.mirrorEdge = m_pyramidPass.shader->uniformLocation("mirrorEdge");

    GLShader *material = m_materialPass.shader.get();
    m_materialPass.backdropTransform = material->uniformLocation("backdropTransform");
    m_materialPass.whiteLevel = material->uniformLocation("whiteLevel");
    m_materialPass.backdropSize = material->uniformLocation("backdropSize");
    m_materialPass.pyramidSize = material->uniformLocation("pyramidSize");
    m_materialPass.pyramidOrigin = material->uniformLocation("pyramidOrigin");
    m_materialPass.panelBox = material->uniformLocation("panelBox");
    m_materialPass.panelRadius = material->uniformLocation("panelRadius");
    m_materialPass.smoothCorners = material->uniformLocation("smoothCorners");
    m_materialPass.deviceScale = material->uniformLocation("deviceScale");
    m_materialPass.diffusion = material->uniformLocation("diffusion");
    m_materialPass.light = material->uniformLocation("light");
    m_materialPass.opacity = material->uniformLocation("opacity");
    m_materialPass.isAcrylic = material->uniformLocation("isAcrylic");
    m_materialPass.acrylicTint = material->uniformLocation("acrylicTint");
    m_materialPass.acrylicBlend = material->uniformLocation("acrylicBlend");
    m_materialPass.acrylicBlur = material->uniformLocation("acrylicBlur");

    const ShaderBinder binder(material);
    material->setUniform("backdrop", 0);
    material->setUniform("pyramid", 1);
    return true;
}

void MaterialEffect::updateWindow(EffectWindow *w)
{
    const MaterialState *state = m_manager && w->surface() ? m_manager->state(w->surface()) : nullptr;
    if (!state || state->shape.rect.isEmpty() || state->material.opacity <= 0.0) {
        removeWindow(w);
        return;
    }

    Window &window = m_windows[w];
    window.state = *state;
    if (!window.item) {
        window.item = makeRoomy<BackgroundEffectItem>(w->windowItem());
        // The scene repaints the whole item when something changes below it.
        // Being above zero, this also makes it paint a changed area that an
        // opaque window hides: the material next to that window shows it.
        window.item->setPixelsToExpandRepaintsBelowOpaqueRegions(1);
    }

    const QPointF surfacePos = w->window()->bufferGeometry().topLeft() - w->pos();
    // Acrylic needs only the pixels that its smooth edge partly covers.
    const double margin = state->material.acrylic ? 1.0 : s_backdropMargin;
    window.item->setEffectBoundingRect(state->shape.rect.translated(surfacePos).grownBy(QMarginsF(margin, margin, margin, margin)));
    window.item->scheduleRepaint(window.item->rect());
}

void MaterialEffect::removeWindow(EffectWindow *w)
{
    if (const auto it = m_windows.find(w); it != m_windows.end()) {
        effects->makeOpenGLContextCurrent();
        m_windows.erase(it);
    }
}

void MaterialEffect::removeView(RenderView *view)
{
    effects->makeOpenGLContextCurrent();
    for (auto &[w, window] : m_windows) {
        window.views.erase(view);
    }
    if (m_currentView == view) {
        m_currentView = nullptr;
    }
}

#if KREMA_KWIN_VERSION < 60680
void MaterialEffect::prePaintScreen(ScreenPrePaintData &data, std::chrono::milliseconds presentTime)
{
    m_currentView = data.view;
    m_newBackdrop = RectF();
    effects->prePaintScreen(data, presentTime);
}

void MaterialEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data, std::chrono::milliseconds presentTime)
{
    uncoverNewBackdrop(w, data);
    effects->prePaintWindow(view, w, data, presentTime);
}
#else
void MaterialEffect::prePaintScreen(ScreenPrePaintData &data)
{
    m_currentView = data.view;
    m_newBackdrop = RectF();
    effects->prePaintScreen(data);
}

void MaterialEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data)
{
    uncoverNewBackdrop(w, data);
    effects->prePaintWindow(view, w, data);
}
#endif

void MaterialEffect::uncoverNewBackdrop(EffectWindow *w, WindowPrePaintData &data)
{
    // KWin does not paint what an opaque window hides, but the material next to
    // that window reads it. On the first frame of a view, which every screenshot
    // is, there is no earlier copy to fall back on. Windows come bottom to top.
    if (!m_newBackdrop.isEmpty() && m_newBackdrop.intersects(w->frameGeometry())) {
        data.setTranslucent();
    }
    if (const auto it = m_windows.find(w); it != m_windows.end() && !it->second.views.contains(m_currentView)) {
        const Item *item = it->second.item.get();
        m_newBackdrop |= RectF(w->pos() + item->position(), item->size());
    }
}

DrawResult MaterialEffect::drawWindow(const RenderTarget &renderTarget,
                                      const RenderViewport &viewport,
                                      EffectWindow *w,
                                      int mask,
                                      const Region &deviceRegion,
                                      WindowPaintData &data)
{
    drawMaterial(renderTarget, viewport, w, mask, deviceRegion, data);
    return effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

bool MaterialEffect::isActive() const
{
    return !m_windows.empty() && !effects->isScreenLocked();
}

bool MaterialEffect::blocksDirectScanout() const
{
    return false;
}

int MaterialEffect::requestedEffectChainPosition() const
{
    // Next to blur, which has 20.
    return 21;
}

bool MaterialEffect::allocate(View &view, GLenum format, const QSize &backdrop, const QSize &pyramid, int levels)
{
    const QSize backdropSize = textureSize(view.backdrop.get(), backdrop);
    if (!view.backdrop || view.backdrop->size() != backdropSize || view.backdrop->format() != format) {
        view.backdrop = std::make_unique<MaterialTexture>(format, backdropSize, 1);
    }
    const QSize pyramidSize = textureSize(view.pyramid.get(), pyramid);
    if (!view.pyramid || view.pyramid->size() != pyramidSize || view.pyramid->levels() != levels) {
        // Material colours are opaque and at most 1, so ten bits are enough.
        view.pyramid = std::make_unique<MaterialTexture>(GL_RGB10_A2, pyramidSize, levels);
    }
    return view.backdrop->framebuffer()->valid() && view.pyramid->framebuffer()->valid();
}

void MaterialEffect::updateColors(View &view, const std::shared_ptr<ColorDescription> &target)
{
    if (view.renderColor == target) {
        return;
    }
    // The primaries of the display, in which a Mac computes too, with the SDR
    // white of the target at 1 and its black at 0, so that greys keep their
    // value and HDR highlights clip to white.
    const TransferFunction transfer = target->transferFunction();
    const double black = transfer.minLuminance;
    const double white = target->referenceLuminance();
    TransferFunction::Type curve = TransferFunction::gamma22;
    view.renderColor = target;
    view.targetColor = target;
    view.whiteLevel = 1.0f;
    if (transfer.type == TransferFunction::gamma22) {
        // KWin decodes SDR content with gamma 2.2, but a Mac has the sRGB curve
        // on both sides of the matrix, which shows in saturated colours. The
        // SDR white of dimmed and HDR outputs is below the encoded 1; scaling it
        // to 1 first makes the values those of the content again, so that greys
        // survive the other curve.
        curve = TransferFunction::sRGB;
        view.whiteLevel = transfer.nitsToEncoded(QVector3D(white, white, white)).x();
        view.targetColor = makeRoomy<ColorDescription>(target->containerColorimetry(), TransferFunction(curve, black, white), white, black, white, white);
    }
    view.materialColor = makeRoomy<ColorDescription>(target->masteringColorimetry(), TransferFunction(curve, black, white), white, black, white, white);
    view.targetToMaterial = view.targetColor->toOther(*view.materialColor, RenderingIntent::RelativeColorimetric);
    const TransferFunction srgbCurve(TransferFunction::sRGB, black, white);
    view.tintColor = makeRoomy<ColorDescription>(ColorDescription::sRGB->containerColorimetry(), srgbCurve, white, black, white, white);
}

void MaterialEffect::drawMaterial(const RenderTarget &renderTarget,
                                  const RenderViewport &viewport,
                                  EffectWindow *w,
                                  int mask,
                                  const Region &deviceRegion,
                                  const WindowPaintData &data)
{
    const auto it = m_windows.find(w);
    if (it == m_windows.end()) {
        return;
    }
    Window &window = it->second;
    const auto &[shape, material, smoothCorners] = window.state;

    const double opacity = w->opacity() * data.opacity() * material.opacity;
    if (opacity <= 0.0) {
        return;
    }

    // Same conditions as KWin's blur.
    const bool scaled = !qFuzzyCompare(data.xScale(), 1.0) && !qFuzzyCompare(data.yScale(), 1.0);
    const bool translated = data.xTranslation() || data.yTranslation();
    const bool transformed = scaled || translated || (mask & PAINT_WINDOW_TRANSFORMED);
    if ((transformed || effects->activeFullScreenEffect()) && !w->data(WindowForceBlurRole).toBool()) {
        return;
    }

    // Device coordinates have their origin at the top left of the output, like
    // deviceRegion. KWin snaps windows to whole device pixels; the panel follows
    // its window but keeps its own fractions.
    const double scale = viewport.scale();
    const QPointF projectionOrigin = QPointF(viewport.scaledRenderRect().topLeft() - viewport.renderOffset());
    const QPointF windowPos = w->pos() + QPointF(data.xTranslation(), data.yTranslation());
    const auto mapped = [&](const RectF &rect) {
        return rect.scaled(data.xScale() * scale, data.yScale() * scale);
    };
    const RectF bufferGeometry = w->window()->bufferGeometry();
    const RectF surface = mapped(RectF(bufferGeometry.topLeft() - w->pos(), bufferGeometry.size()));
    const QPointF surfacePos = roundedPoint(windowPos * scale) + roundedPoint(surface.topLeft()) - projectionOrigin;
    const RectF panel = mapped(shape.rect).translated(surfacePos);

    // Exactly what the scene repaints for the item, so nothing in it gets stale.
    const RectF item(window.item->position(), window.item->size());
    const RectF itemInScene(windowPos + QPointF(item.x() * data.xScale(), item.y() * data.yScale()),
                            QSizeF(item.width() * data.xScale(), item.height() * data.yScale()));
    const Rect area = viewport.mapToDeviceCoordinates(itemInScene).rounded();
    const Rect captured = area & viewport.deviceRect();
    if (captured.isEmpty()) {
        return;
    }

    // The outermost pixel is the dark line beside the panel.
    const Rect visible = panel.grownBy(QMarginsF(1, 1, 1, 1)).roundedOut() & RectF(surfacePos, surface.size()).rounded() & captured;
    const Region drawn = deviceRegion & visible;
    const Region dirty = deviceRegion & captured;

    // What the blur reads.
    const Rect source = material.acrylic ? (panel & RectF(surfacePos, surface.size())).rounded() : area;
    const Rect sampled = source & captured;

    // Pyramid texels keep their place on the screen while the panel moves or
    // grows, or the blur would shimmer.
    const int levels = pyramidLevels(material);
    const double grid = 1 << (levels - 1);
    const int before = material.acrylic ? s_mirroredBefore : 0;
    const double after = material.acrylic ? s_mirroredAfter * grid : 0;
    const QPointF firstTexel((std::floor(source.x() / scale / grid) - before) * grid, (std::floor(source.y() / scale / grid) - before) * grid);
    const RectF content(QPointF(source.x() / scale, source.y() / scale) - firstTexel, QSizeF(source.width() / scale, source.height() / scale));
    const QPointF pyramidPos = firstTexel * scale;
    const QPoint origin = captured.topLeft();
    const QVector2D pyramidOrigin(pyramidPos - origin);

    View &view = window.views[m_currentView];
    const GLenum format = renderTarget.texture() ? renderTarget.texture()->internalFormat() : GL_RGBA8;
    if (!allocate(view, format, captured.size(), QSize(int(std::ceil(content.right() + after)), int(std::ceil(content.bottom() + after))), levels)) {
        qCWarning(KREMA_MATERIAL) << "Failed to allocate the backdrop textures";
        window.views.erase(m_currentView);
        return;
    }
    const QVector2D backdropSize(view.backdrop->size().width(), view.backdrop->size().height());
    const QSize pyramid = view.pyramid->size();
    const QVector2D pyramidSize(pyramid.width(), pyramid.height());

    // At scale 1 "logical" coordinates are device pixels, so the copy is exact
    // for fractional output scales too.
    const auto deviceViewport = makeRoomy<RenderViewport>(RectF(viewport.scaledRenderRect()), 1.0, renderTarget, viewport.renderOffset());
    for (const Rect &rect : dirty.rects()) {
        view.backdrop->framebuffer()->blitFromRenderTarget(renderTarget,
                                                           *deviceViewport,
                                                           rect.translated(projectionOrigin.toPoint()),
                                                           rect.translated(-origin));
    }
    if (drawn.isEmpty() || sampled.isEmpty()) {
        return;
    }

    GLVertexBuffer *vbo = GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setAttribLayout(std::span(GLVertexBuffer::GLVertex2DLayout), sizeof(GLVertex2D));
    const int vertexCount = drawn.rects().size() * 6;
    const auto vertices = vbo->map<GLVertex2D>(s_fullQuad + vertexCount);
    if (!vertices) {
        qCWarning(KREMA_MATERIAL) << "Failed to map the vertex buffer";
        return;
    }
    GLVertex2D *out = appendQuad(vertices->data(), RectF(-1, -1, 2, 2), QPointF());
    for (const Rect &rect : drawn.rects()) {
        out = appendQuad(out, RectF(rect), QPointF(rect.topLeft() - origin));
    }
    vbo->unmap();
    vbo->bindArrays();

    updateColors(view, renderTarget.colorDescription());

    GLFramebuffer::pushFramebuffer(view.pyramid->framebuffer());
    {
        GLShader *shader = m_backdropPass.shader.get();
        const ShaderBinder binder(shader);
        shader->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, QMatrix4x4());
        shader->setColorspaceUniforms(view.targetColor, view.materialColor, RenderingIntent::RelativeColorimetric);
        shader->setUniform(m_backdropPass.whiteLevel, view.whiteLevel);
        const Rect used = sampled.translated(-origin);
        shader->setUniform(m_backdropPass.captured, QVector4D(used.left(), used.top(), used.right() - 1, used.bottom() - 1));
        shader->setUniform(m_backdropPass.mirrorEdge, material.acrylic ? 1 : 0);
        shader->setUniform(m_backdropPass.backdropSize, backdropSize);
        shader->setUniform(m_backdropPass.pyramidSize, pyramidSize);
        shader->setUniform(m_backdropPass.pyramidOrigin, pyramidOrigin);
        shader->setUniform(m_backdropPass.deviceScale, float(scale));
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, view.pyramid->id(), 0);
        view.backdrop->bind();
        vbo->draw(GL_TRIANGLES, 0, s_fullQuad);
    }
    view.pyramid->bind();
    if (levels > 1) {
        GLShader *shader = m_pyramidPass.shader.get();
        const ShaderBinder binder(shader);
        shader->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, QMatrix4x4());
        shader->setUniform(m_pyramidPass.mirrorEdge, material.acrylic ? 1 : 0);
        for (int level = 1; level < levels; ++level) {
            // Reading a level while drawing into another one of the same texture
            // is defined only if the sampler cannot reach the latter.
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, level - 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, level - 1);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, view.pyramid->id(), level);
            glViewport(0, 0, pyramid.width() >> level, pyramid.height() >> level);
            shader->setUniform(m_pyramidPass.texel, QVector2D(1.0f, 1.0f) * float(1 << (level - 1)) / pyramidSize);
            // Centres of the outermost texels, or the edges for a mirror image.
            // Rows count from the bottom.
            const float size = 1 << level;
            const QVector2D inset = material.acrylic ? QVector2D() : QVector2D(0.5f, 0.5f);
            const QVector2D first = QVector2D(content.left(), pyramid.height() - content.bottom()) / size + inset;
            const QVector2D last = QVector2D(content.right(), pyramid.height() - content.top()) / size - inset;
            shader->setUniform(m_pyramidPass.content, QVector4D(first.x(), first.y(), std::max(first.x(), last.x()), std::max(first.y(), last.y())));
            vbo->draw(GL_TRIANGLES, 0, s_fullQuad);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
    }
    GLFramebuffer::popFramebuffer();

    {
        GLShader *shader = m_materialPass.shader.get();
        const ShaderBinder binder(shader);
        QMatrix4x4 projection = viewport.projectionMatrix();
        projection.translate(projectionOrigin.x(), projectionOrigin.y());
        const QPointF center = (panel.center() - pyramidPos) / scale;
        shader->setUniform(GLShader::Mat4Uniform::ModelViewProjectionMatrix, projection);
        shader->setColorspaceUniforms(view.materialColor, view.targetColor, RenderingIntent::RelativeColorimetric);
        shader->setUniform(m_materialPass.backdropTransform, view.targetToMaterial);
        shader->setUniform(m_materialPass.whiteLevel, view.whiteLevel);
        shader->setUniform(m_materialPass.backdropSize, backdropSize);
        shader->setUniform(m_materialPass.pyramidSize, pyramidSize);
        shader->setUniform(m_materialPass.pyramidOrigin, pyramidOrigin);
        shader->setUniform(m_materialPass.panelBox, QVector4D(center.x(), center.y(), panel.width() / scale / 2, panel.height() / scale / 2));
        shader->setUniform(m_materialPass.panelRadius, float(shape.radius * std::min(data.xScale(), data.yScale())));
        shader->setUniform(m_materialPass.smoothCorners, smoothCorners ? 1 : 0);
        shader->setUniform(m_materialPass.deviceScale, float(scale));
        shader->setUniform(m_materialPass.diffusion, float(material.diffusion));
        shader->setUniform(m_materialPass.light, material.light ? 1.0f : 0.0f);
        shader->setUniform(m_materialPass.opacity, float(opacity));
        shader->setUniform(m_materialPass.isAcrylic, material.acrylic ? 1 : 0);
        if (material.acrylic) {
            const QVector3D tint = QVector3D(material.tint >> 16 & 0xff, material.tint >> 8 & 0xff, material.tint & 0xff) / 255.0f;
            shader->setUniform(m_materialPass.acrylicTint, view.tintColor->mapTo(tint, *view.materialColor, RenderingIntent::RelativeColorimetric));
            shader->setUniform(m_materialPass.acrylicBlend, QVector2D(material.luminosity, material.color));
            shader->setUniform(m_materialPass.acrylicBlur, float(material.blur));
        }

        glActiveTexture(GL_TEXTURE1);
        view.pyramid->bind();
        glActiveTexture(GL_TEXTURE0);
        view.backdrop->bind();

        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        vbo->draw(GL_TRIANGLES, s_fullQuad, vertexCount);
        glDisable(GL_BLEND);

        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    vbo->unbindArrays();
}

} // namespace krema
