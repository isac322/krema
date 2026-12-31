// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "materialprotocol.h"
#include "roomy.h"

#include <core/colorspace.h>
#include <core/region.h>
#include <effect/effect.h>
#include <opengl/glutils.h>
#include <scene/backgroundeffectitem.h>

#include <QMatrix4x4>
#include <QPointer>

#include <memory>
#include <unordered_map>

namespace krema
{

// What differs between the supported KWin versions, 6.6.4 to 6.8.
#if KREMA_KWIN_VERSION < 60780
using DrawResult = void;
#else
using DrawResult = bool;
#endif

/// Texture to render into. KWin's GLTexture::allocate() ignores the format and the
/// mip levels on OpenGL ES, which is all that KWin uses from 6.8 on.
class MaterialTexture
{
public:
    MaterialTexture(GLenum format, const QSize &size, int levels);
    ~MaterialTexture();
    Q_DISABLE_COPY_MOVE(MaterialTexture)

    void bind() const;

    [[nodiscard]] GLuint id() const
    {
        return m_id;
    }
    [[nodiscard]] GLenum format() const
    {
        return m_format;
    }
    [[nodiscard]] QSize size() const
    {
        return m_size;
    }
    [[nodiscard]] int levels() const
    {
        return m_levels;
    }
    /// Draws into level 0 unless another one is attached.
    [[nodiscard]] KWin::GLFramebuffer *framebuffer() const
    {
        return m_framebuffer.get();
    }

private:
    const GLenum m_format;
    const QSize m_size;
    const int m_levels;
    GLuint m_id = 0;
    std::unique_ptr<KWin::GLTexture> m_attachment;
    RoomyPtr<KWin::GLFramebuffer> m_framebuffer;
};

/// Draws the panels that clients describe through krema_material_v1
/// below their windows. The optics are in liquid_glass.glsl and acrylic.glsl.
class MaterialEffect final : public KWin::Effect
{
    Q_OBJECT

public:
    MaterialEffect();
    ~MaterialEffect() override;

    static bool supported();

#if KREMA_KWIN_VERSION < 60680
    void prePaintScreen(KWin::ScreenPrePaintData &data, std::chrono::milliseconds presentTime) override;
    void prePaintWindow(KWin::RenderView *view, KWin::EffectWindow *w, KWin::WindowPrePaintData &data, std::chrono::milliseconds presentTime) override;
#else
    void prePaintScreen(KWin::ScreenPrePaintData &data) override;
    void prePaintWindow(KWin::RenderView *view, KWin::EffectWindow *w, KWin::WindowPrePaintData &data) override;
#endif
    DrawResult drawWindow(const KWin::RenderTarget &renderTarget,
                          const KWin::RenderViewport &viewport,
                          KWin::EffectWindow *w,
                          int mask,
                          const KWin::Region &deviceRegion,
                          KWin::WindowPaintData &data) override;
    bool isActive() const override;
    bool blocksDirectScanout() const override;
    int requestedEffectChainPosition() const override;

private:
    /// Render data of one window on one view; views differ in scale and colours.
    struct View {
        // Copy of what is behind the panel, updated where the screen changes.
        std::unique_ptr<MaterialTexture> backdrop;
        // The same with a texel per logical pixel, in the encoded colours of the
        // display, ever more blurred from level to level.
        std::unique_ptr<MaterialTexture> pyramid;

        std::shared_ptr<KWin::ColorDescription> renderColor; // what the rest was made for
        std::shared_ptr<KWin::ColorDescription> targetColor;
        std::shared_ptr<KWin::ColorDescription> materialColor;
        std::shared_ptr<KWin::ColorDescription> tintColor; // sRGB
        // Encoded values of the target are divided by this to get targetColor.
        float whiteLevel = 1.0f;
        QMatrix4x4 targetToMaterial;
    };

    struct Window {
        MaterialState state;
        RoomyPtr<KWin::BackgroundEffectItem> item;
        std::unordered_map<KWin::RenderView *, View> views;
    };

    bool loadShaders();
    void updateWindow(KWin::EffectWindow *w);
    void removeWindow(KWin::EffectWindow *w);
    void removeView(KWin::RenderView *view);

    void uncoverNewBackdrop(KWin::EffectWindow *w, KWin::WindowPrePaintData &data);
    static bool allocate(View &view, GLenum format, const QSize &backdrop, const QSize &pyramid, int levels);
    static void updateColors(View &view, const std::shared_ptr<KWin::ColorDescription> &target);
    void drawMaterial(const KWin::RenderTarget &renderTarget,
                      const KWin::RenderViewport &viewport,
                      KWin::EffectWindow *w,
                      int mask,
                      const KWin::Region &deviceRegion,
                      const KWin::WindowPaintData &data);

    struct {
        std::unique_ptr<KWin::GLShader> shader;
        int captured;
        int mirrorEdge;
        int backdropSize;
        int pyramidSize;
        int pyramidOrigin;
        int deviceScale;
        int whiteLevel;
    } m_backdropPass;

    struct {
        std::unique_ptr<KWin::GLShader> shader;
        int texel;
        int content;
        int mirrorEdge;
    } m_pyramidPass;

    struct {
        std::unique_ptr<KWin::GLShader> shader;
        int backdropTransform;
        int whiteLevel;
        int backdropSize;
        int pyramidSize;
        int pyramidOrigin;
        int panelBox;
        int panelRadius;
        int smoothCorners;
        int deviceScale;
        int diffusion;
        int light;
        int opacity;
        int isAcrylic;
        int acrylicTint;
        int acrylicTintOpacity;
        int acrylicBlur;
    } m_materialPass;

    std::unordered_map<KWin::EffectWindow *, Window> m_windows;
    KWin::RenderView *m_currentView = nullptr;
    // Backdrops that the current view has no copy of yet, in logical coordinates.
    KWin::RectF m_newBackdrop;
    // Gone before the effect when KWin shuts down.
    QPointer<MaterialManager> m_manager;
};

} // namespace krema
