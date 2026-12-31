// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "materialrenderer.h"

#include "displaycolors.h"
#include "wayland-color-management-v1-client-protocol.h"
#include "wayland-viewporter-client-protocol.h"
#include "wayland-zkde-screencast-unstable-v1-client-protocol.h"

#include <QFile>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QRegion>

#include <algorithm>
#include <array>
#include <atomic>
#include <cinttypes>
#include <cmath>
#include <cstring>
#include <string_view>
#include <vector>

#include <dlfcn.h>
#include <epoxy/egl.h>
#include <epoxy/gl.h>
#include <pipewire/pipewire.h>
#include <spa/param/buffers.h>
#include <spa/param/video/format-utils.h>
#include <wayland-client.h>
#include <wayland-egl.h>

Q_LOGGING_CATEGORY(lcMaterialRenderer, "krema.shell.materialrenderer", QtInfoMsg)

using namespace Qt::StringLiterals;

namespace krema
{

namespace
{

/// How far around the panel Liquid Glass reads; see the KWin effect.
constexpr double s_backdropMargin = 14.0;
/// Texels of the last pyramid level around Acrylic; see the KWin effect.
constexpr int s_mirroredBefore = 2;
constexpr int s_mirroredAfter = 3;
/// How far a change of the backdrop can show in Liquid Glass: the lens reads up to
/// 30 pixels away, and the widest blur reaches about as far.
constexpr int s_spread = 64;
constexpr int s_sizeStep = 128;
/// Texels around the captured area that a pyramid step or the material can read.
constexpr int s_pyramidPadding = 8;
constexpr int s_maxLevels = 7;

// From drm_fourcc.h, which is all that libdrm would be needed for.
constexpr uint32_t s_drmArgb8888 = 'A' | 'R' << 8 | '2' << 16 | '4' << 24;
constexpr uint64_t s_implicitModifier = (uint64_t(1) << 56) - 1;

struct Globals {
    wl_compositor *compositor = nullptr;
    wl_subcompositor *subcompositor = nullptr;
    wp_viewporter *viewporter = nullptr;
    zkde_screencast_unstable_v1 *screencast = nullptr;
    wp_color_manager_v1 *colors = nullptr;
    /// KWin leaves the windows of a client out of the screens and regions that
    /// it streams to that client since 6.6. The state for that arrived in
    /// org_kde_plasma_window_management 20 with the same release.
    bool hidesOwnWindows = false;
};

wl_display *waylandDisplay()
{
    const auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    return app ? app->display() : nullptr;
}

const Globals &globals()
{
    static const Globals found = [] {
        Globals result;
        wl_display *display = waylandDisplay();
        if (!display) {
            return result;
        }
        static constexpr wl_registry_listener listener{
            .global =
                [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
                    auto *result = static_cast<Globals *>(data);
                    const auto bind = [&]<typename T>(T *&object, const wl_interface &type, uint32_t wanted) {
                        object = static_cast<T *>(wl_registry_bind(registry, name, &type, std::min(version, wanted)));
                        // Events go to the GUI thread.
                        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(object), nullptr);
                    };
                    const std::string_view global = interface;
                    if (global == wl_compositor_interface.name) {
                        bind(result->compositor, wl_compositor_interface, 4);
                    } else if (global == wl_subcompositor_interface.name) {
                        bind(result->subcompositor, wl_subcompositor_interface, 1);
                    } else if (global == wp_viewporter_interface.name) {
                        bind(result->viewporter, wp_viewporter_interface, 1);
                    } else if (global == zkde_screencast_unstable_v1_interface.name) {
                        bind(result->screencast, zkde_screencast_unstable_v1_interface, 6);
                    } else if (global == wp_color_manager_v1_interface.name) {
                        static constexpr wp_color_manager_v1_listener capabilities{
                            .supported_intent = [](void *, wp_color_manager_v1 *, uint32_t) { },
                            .supported_feature = [](void *, wp_color_manager_v1 *, uint32_t) { },
                            .supported_tf_named = [](void *, wp_color_manager_v1 *, uint32_t) { },
                            .supported_primaries_named = [](void *, wp_color_manager_v1 *, uint32_t) { },
                            .done = [](void *, wp_color_manager_v1 *) { },
                        };
                        bind(result->colors, wp_color_manager_v1_interface, 1);
                        // Every KWin that streams has what DisplayColors needs.
                        wp_color_manager_v1_add_listener(result->colors, &capabilities, nullptr);
                    } else if (global == "org_kde_plasma_window_management") {
                        result->hidesOwnWindows = version >= 20;
                    }
                },
            .global_remove = [](void *, wl_registry *, uint32_t) { },
        };
        wl_event_queue *queue = wl_display_create_queue(display);
        auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(display));
        wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
        wl_registry *registry = wl_display_get_registry(wrapper);
        wl_proxy_wrapper_destroy(wrapper);
        wl_registry_add_listener(registry, &listener, &result);
        wl_display_roundtrip_queue(display, queue);
        wl_registry_destroy(registry);
        wl_event_queue_destroy(queue);
        return result;
    }();
    return found;
}

int scaled(int length, double scale)
{
    return int(std::lround(length * scale));
}

QPoint scaled(const QPoint &point, double scale)
{
    return {scaled(point.x(), scale), scaled(point.y(), scale)};
}

QSize scaled(const QSize &size, double scale)
{
    return {scaled(size.width(), scale), scaled(size.height(), scale)};
}

/// See pyramidLevels() of the KWin effect.
int pyramidLevels(const MaterialLook &look)
{
    if (look.acrylic) {
        return std::max(int(std::floor(0.5 * std::log2((look.acrylic->blur * look.acrylic->blur + 1.2) / 1.619))) + 2, 1);
    }
    const double radius = 1.6 * (look.diffusion > 0.5 ? 8.0 : 3.0 * look.diffusion);
    const double level = std::log2(radius < 2.0 ? 0.5 * radius + 1.0 : radius);
    return std::clamp(int(std::ceil(level)) + 1, 1, s_maxLevels);
}

/// See textureSize() of the KWin effect.
QSize textureSize(const QSize &current, const QSize &needed)
{
    const auto length = [](int now, int wanted) {
        return now >= wanted && now <= wanted + 4 * s_sizeStep ? now : (wanted + s_sizeStep - 1) / s_sizeStep * s_sizeStep;
    };
    return {length(current.width(), needed.width()), length(current.height(), needed.height())};
}

GLuint compile(GLenum type, const QByteArray &body)
{
    const QByteArray source = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n" + body;
    const GLuint shader = glCreateShader(type);
    const char *text = source.constData();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint done = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &done);
    if (!done) {
        std::array<char, 1024> log{};
        glGetShaderInfoLog(shader, log.size(), nullptr, log.data());
        qCWarning(lcMaterialRenderer) << "Cannot compile a material shader:" << log.data();
    }
    return shader;
}

QByteArray shaderFile(const QString &name)
{
    QFile file(u":/qml/shaders/"_s + name);
    if (!file.open(QIODevice::ReadOnly)) {
        qFatal("Missing shader %s", qPrintable(name));
    }
    QByteArray text = file.readAll();
    if (text.startsWith("#version")) {
        text.remove(0, text.indexOf('\n'));
    }
    static constexpr QByteArrayView include = "#include \"";
    for (auto at = text.indexOf(include); at >= 0; at = text.indexOf(include, at)) {
        const auto file = at + include.size();
        const auto end = text.indexOf('"', file);
        text.replace(at, end + 1 - at, shaderFile(QString::fromLatin1(text.sliced(file, end - file))));
    }
    return text;
}

struct Program {
    GLuint id = 0;
    /// Of material_colors.glsl.
    GLint wide = -1, srgbToBlending = -1, blendingToDisplay = -1, displayToBlending = -1;

    void findColors()
    {
        wide = (*this)["wide"];
        srgbToBlending = (*this)["srgbToBlending"];
        blendingToDisplay = (*this)["blendingToDisplay"];
        displayToBlending = (*this)["displayToBlending"];
    }

    void setColors(const std::optional<DisplayColors::Conversion> &conversion) const
    {
        glUniform1i(wide, conversion.has_value());
        if (conversion) {
            glUniformMatrix3fv(srgbToBlending, 1, GL_FALSE, conversion->srgbToBlending.constData());
            glUniformMatrix3fv(blendingToDisplay, 1, GL_FALSE, conversion->blendingToDisplay.constData());
            glUniformMatrix3fv(displayToBlending, 1, GL_FALSE, conversion->displayToBlending.constData());
        }
    }

    bool load(const QString &fragment)
    {
        const GLuint vertex = compile(GL_VERTEX_SHADER, R"(
            void main()
            {
                gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);
            }
        )");
        const GLuint pixel = compile(GL_FRAGMENT_SHADER, shaderFile(fragment));
        id = glCreateProgram();
        glAttachShader(id, vertex);
        glAttachShader(id, pixel);
        glLinkProgram(id);
        glDeleteShader(vertex);
        glDeleteShader(pixel);
        GLint done = 0;
        glGetProgramiv(id, GL_LINK_STATUS, &done);
        return done;
    }

    [[nodiscard]] GLint operator[](const char *uniform) const
    {
        return glGetUniformLocation(id, uniform);
    }
};

/// The thread of all renderers, with their connection to PipeWire and their
/// OpenGL context.
class MaterialThread
{
public:
    /// Null without PipeWire or a usable OpenGL.
    static std::shared_ptr<MaterialThread> acquire()
    {
        static std::weak_ptr<MaterialThread> shared;
        auto thread = shared.lock();
        if (!thread || thread->m_disconnected) {
            thread = std::make_shared<MaterialThread>();
            if (!thread->start()) {
                return nullptr;
            }
            shared = thread;
        }
        return thread;
    }

    MaterialThread() = default;
    ~MaterialThread()
    {
        if (m_running) {
            run([this] {
                if (m_core) {
                    spa_hook_remove(&m_coreListener);
                    pw_core_disconnect(m_core);
                }
                if (m_context) {
                    pw_context_destroy(m_context);
                }
                if (context != EGL_NO_CONTEXT) {
                    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                    eglDestroyContext(display, context);
                }
                eglReleaseThread();
            });
            pw_thread_loop_stop(m_loop);
        }
        if (m_loop) {
            pw_loop_destroy_source(loop(), m_jobEvent);
            pw_thread_loop_destroy(m_loop);
        }
    }
    Q_DISABLE_COPY_MOVE(MaterialThread)

    /// Run @p job in the thread and wait for it. pw_loop_invoke() would also do
    /// that, but it can return early when two docks call it at once, and it runs the
    /// job in the calling thread before this one has reached its loop.
    void run(const std::function<void()> &job)
    {
        Lock lock(*this);
        Job entry{.run = &job};
        m_jobs.push_back(&entry);
        pw_loop_signal_event(loop(), m_jobEvent);
        while (!entry.done) {
            lock.wait();
        }
    }

    [[nodiscard]] pw_loop *loop() const
    {
        return pw_thread_loop_get_loop(m_loop);
    }
    [[nodiscard]] pw_core *core() const
    {
        return m_core;
    }

    /// Keeps the thread between two callbacks.
    class Lock
    {
    public:
        explicit Lock(const MaterialThread &thread)
            : m_loop(thread.m_loop)
        {
            pw_thread_loop_lock(m_loop);
        }
        ~Lock()
        {
            pw_thread_loop_unlock(m_loop);
        }
        Q_DISABLE_COPY_MOVE(Lock)

        void wait()
        {
            pw_thread_loop_wait(m_loop);
        }

    private:
        pw_thread_loop *m_loop;
    };

    void wakeWaiting()
    {
        pw_thread_loop_signal(m_loop, false);
    }

    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swapWithDamage = nullptr;
    bool software = false; ///< Mesa's llvmpipe draws
    std::vector<uint64_t> modifiers;

    struct : Program {
        GLint captured, mirrorEdge, pyramidOrigin, deviceScale;
    } backdropPass;
    struct : Program {
        GLint texel, content, mirrorEdge;
    } pyramidPass;
    struct : Program {
        GLint backdropSize, pyramidSize, pyramidOrigin, surface, panelBox, panelRadius, smoothCorners, deviceScale, diffusion, light, opacity, isAcrylic,
            acrylicTint, acrylicTintOpacity, acrylicBlur;
    } materialPass;

private:
    bool start()
    {
        pw_init(nullptr, nullptr);
        m_loop = pw_thread_loop_new("krema-material", nullptr);
        if (!m_loop) {
            return false;
        }
        m_jobEvent = pw_loop_add_event(
            loop(),
            [](void *data, uint64_t) {
                auto *thread = static_cast<MaterialThread *>(data);
                for (Job *job : std::exchange(thread->m_jobs, {})) {
                    (*job->run)();
                    job->done = true;
                }
                thread->wakeWaiting();
            },
            this);
        if (pw_thread_loop_start(m_loop) < 0) {
            return false;
        }
        m_running = true;
        bool started = false;
        run([&] {
            started = startGl() && startPipeWire();
        });
        return started;
    }

    bool startPipeWire()
    {
        m_context = pw_context_new(loop(), nullptr, 0);
        m_core = m_context ? pw_context_connect(m_context, nullptr, 0) : nullptr;
        if (!m_core) {
            qCWarning(lcMaterialRenderer) << "Cannot connect to PipeWire:" << std::strerror(errno);
            return false;
        }
        static constexpr pw_core_events events = [] {
            pw_core_events callbacks{};
            callbacks.version = PW_VERSION_CORE_EVENTS;
            callbacks.error = [](void *data, uint32_t id, int, int result, const char *) {
                if (id == PW_ID_CORE && result == -EPIPE) {
                    static_cast<MaterialThread *>(data)->m_disconnected = true;
                }
            };
            return callbacks;
        }();
        pw_core_add_listener(m_core, &m_coreListener, &events, this);
        return true;
    }

    bool startGl()
    {
        // epoxy ends the process when a function or this library is missing, so ask
        // first. It opens the library by itself: nothing else says that it is needed.
        if (!dlopen("libGLESv2.so.2", RTLD_LAZY | RTLD_LOCAL)) {
            qCWarning(lcMaterialRenderer) << "OpenGL ES is not installed:" << dlerror();
            return false;
        }
        if (!epoxy_has_egl_extension(EGL_NO_DISPLAY, "EGL_EXT_platform_base")) {
            return false;
        }
        display = eglGetPlatformDisplayEXT(EGL_PLATFORM_WAYLAND_EXT, waylandDisplay(), nullptr);
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr) || epoxy_egl_version(display) < 15 || !eglBindAPI(EGL_OPENGL_ES_API)) {
            return false;
        }
        for (const char *extension : {"EGL_KHR_surfaceless_context", "EGL_EXT_image_dma_buf_import_modifiers"}) {
            if (!epoxy_has_egl_extension(display, extension)) {
                qCInfo(lcMaterialRenderer) << "EGL has no" << extension;
                return false;
            }
        }
        static constexpr std::array configAttributes{EGL_SURFACE_TYPE,
                                                     EGL_WINDOW_BIT,
                                                     EGL_RENDERABLE_TYPE,
                                                     EGL_OPENGL_ES3_BIT,
                                                     EGL_RED_SIZE,
                                                     8,
                                                     EGL_GREEN_SIZE,
                                                     8,
                                                     EGL_BLUE_SIZE,
                                                     8,
                                                     EGL_ALPHA_SIZE,
                                                     8,
                                                     EGL_NONE};
        std::array<EGLConfig, 64> configs{};
        EGLint count = 0;
        eglChooseConfig(display, configAttributes.data(), configs.data(), configs.size(), &count);
        // EGL sorts deeper colours first.
        const auto end = configs.begin() + count;
        const auto wanted = std::find_if(configs.begin(), end, [this](EGLConfig candidate) {
            EGLint red = 0;
            eglGetConfigAttrib(display, candidate, EGL_RED_SIZE, &red);
            return red == 8;
        });
        if (wanted == end) {
            return false;
        }
        config = *wanted;
        static constexpr std::array contextAttributes{EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes.data());
        if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context) || !epoxy_has_gl_extension("GL_OES_EGL_image")) {
            return false;
        }
        software = QByteArrayView(reinterpret_cast<const char *>(glGetString(GL_RENDERER))).startsWith("llvmpipe");
        for (const char *name : {"KHR", "EXT"}) {
            if (!swapWithDamage && epoxy_has_egl_extension(display, QByteArray("EGL_").append(name).append("_swap_buffers_with_damage").constData())) {
                swapWithDamage =
                    reinterpret_cast<PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC>(eglGetProcAddress(QByteArray("eglSwapBuffersWithDamage").append(name).constData()));
            }
        }

        EGLint available = 0;
        eglQueryDmaBufModifiersEXT(display, s_drmArgb8888, 0, nullptr, nullptr, &available);
        std::vector<EGLuint64KHR> all(available);
        std::vector<EGLBoolean> external(available);
        eglQueryDmaBufModifiersEXT(display, s_drmArgb8888, available, all.data(), external.data(), &available);
        for (EGLint i = 0; i < available; ++i) {
            if (!external[i]) {
                modifiers.push_back(all[i]);
            }
        }
        modifiers.push_back(s_implicitModifier);

        if (!backdropPass.load(u"material_backdrop.frag"_s) || !pyramidPass.load(u"material_pyramid.frag"_s)
            || !materialPass.load(u"material_surface.frag"_s)) {
            return false;
        }
        backdropPass.findColors();
        materialPass.findColors();
        backdropPass.captured = backdropPass["captured"];
        backdropPass.mirrorEdge = backdropPass["mirrorEdge"];
        backdropPass.pyramidOrigin = backdropPass["pyramidOrigin"];
        backdropPass.deviceScale = backdropPass["deviceScale"];
        pyramidPass.texel = pyramidPass["texel"];
        pyramidPass.content = pyramidPass["content"];
        pyramidPass.mirrorEdge = pyramidPass["mirrorEdge"];
        materialPass.backdropSize = materialPass["backdropSize"];
        materialPass.pyramidSize = materialPass["pyramidSize"];
        materialPass.pyramidOrigin = materialPass["pyramidOrigin"];
        materialPass.surface = materialPass["surface"];
        materialPass.panelBox = materialPass["panelBox"];
        materialPass.panelRadius = materialPass["panelRadius"];
        materialPass.smoothCorners = materialPass["smoothCorners"];
        materialPass.deviceScale = materialPass["deviceScale"];
        materialPass.diffusion = materialPass["diffusion"];
        materialPass.light = materialPass["light"];
        materialPass.opacity = materialPass["opacity"];
        materialPass.isAcrylic = materialPass["isAcrylic"];
        materialPass.acrylicTint = materialPass["acrylicTint"];
        materialPass.acrylicTintOpacity = materialPass["acrylicTintOpacity"];
        materialPass.acrylicBlur = materialPass["acrylicBlur"];
        // The backdrop is always unit 0 and the pyramid unit 1.
        glUseProgram(materialPass.id);
        glUniform1i(materialPass["pyramid"], 1);
        glUseProgram(pyramidPass.id);
        glUniform1i(pyramidPass["source"], 1);
        return true;
    }

    struct Job {
        const std::function<void()> *run;
        bool done = false;
    };

    pw_thread_loop *m_loop = nullptr;
    bool m_running = false;
    spa_source *m_jobEvent = nullptr;
    std::vector<Job *> m_jobs;
    pw_context *m_context = nullptr;
    pw_core *m_core = nullptr;
    spa_hook m_coreListener{};
    std::atomic_bool m_disconnected = false;
};

} // namespace

/// Everything of one dock. Its streams change only while neither the GUI thread
/// nor the material thread uses them.
class MaterialRenderer::Painter
{
public:
    Painter(wl_surface *dock, std::function<void(Event)> notify)
        : m_notify(std::move(notify))
        , m_thread(MaterialThread::acquire())
    {
        if (!m_thread) {
            m_notify(Event::Failed);
            return;
        }
        const Globals &wayland = globals();
        m_surface = wl_compositor_create_surface(wayland.compositor);
        wl_region *nothing = wl_compositor_create_region(wayland.compositor);
        wl_surface_set_input_region(m_surface, nothing);
        wl_region_destroy(nothing);
        m_viewport = wp_viewporter_get_viewport(wayland.viewporter, m_surface);
        m_subsurface = wl_subcompositor_get_subsurface(wayland.subcompositor, m_surface, dock);
        wl_subsurface_place_below(m_subsurface, dock);

        const MaterialThread::Lock lock(*m_thread);
        m_paintEvent = pw_loop_add_event(
            m_thread->loop(),
            [](void *data, uint64_t) {
                auto *painter = static_cast<Painter *>(data);
                if (!painter->m_painted) {
                    painter->paint(nullptr);
                }
            },
            this);
    }

    ~Painter()
    {
        if (!m_thread) {
            return;
        }
        closeRequest(m_stream);
        closeRequest(m_next);
        m_colors.reset();
        m_thread->run([this] {
            pw_loop_destroy_source(m_thread->loop(), m_paintEvent);
            m_next.reset();
            m_stream.reset();
            eglMakeCurrent(m_thread->display, EGL_NO_SURFACE, EGL_NO_SURFACE, m_thread->context);
            glDeleteTextures(1, &m_pyramid);
            glDeleteFramebuffers(1, &m_framebuffer);
            if (m_window) {
                eglDestroySurface(m_thread->display, m_target);
                wl_egl_window_destroy(m_window);
            }
        });
        if (m_colorSurface) {
            wp_color_management_surface_v1_destroy(m_colorSurface);
        }
        wl_subsurface_destroy(m_subsurface);
        wp_viewport_destroy(m_viewport);
        wl_surface_destroy(m_surface);
    }
    Q_DISABLE_COPY_MOVE(Painter)

    void setRegion(const QRect &region, const QRect &screen, double scale, wl_output *output)
    {
        if (!m_thread) {
            return;
        }
        if (globals().colors && std::exchange(m_output, output) != output) {
            m_colors = std::make_unique<DisplayColors>(globals().colors,
                                                       output,
                                                       [this](const DisplayColors::Conversion *conversion, wp_image_description_v1 *surface) {
                                                           setColors(conversion, surface);
                                                       });
        }
        auto &slot = m_stream ? m_next : m_stream;
        auto stream = std::make_unique<Stream>(this, region, screen, scale);
        closeRequest(slot);
        m_thread->run([&] {
            std::swap(slot, stream);
            stream.reset();
        });
        // Scale 0 is that of the screen, which wl_fixed_t cannot always hold.
        slot->request = zkde_screencast_unstable_v1_stream_region(globals().screencast,
                                                                  region.x(),
                                                                  region.y(),
                                                                  region.width(),
                                                                  region.height(),
                                                                  0,
                                                                  ZKDE_SCREENCAST_UNSTABLE_V1_POINTER_HIDDEN);
        static constexpr zkde_screencast_stream_unstable_v1_listener listener{
            .closed =
                [](void *data, zkde_screencast_stream_unstable_v1 *) {
                    static_cast<Stream *>(data)->painter->end(Event::Lost);
                },
            .created =
                [](void *data, zkde_screencast_stream_unstable_v1 *, uint32_t node) {
                    auto *stream = static_cast<Stream *>(data);
                    stream->painter->connectStream(stream, node);
                },
            .failed =
                [](void *data, zkde_screencast_stream_unstable_v1 *, const char *error) {
                    qCInfo(lcMaterialRenderer) << "KWin does not stream the backdrop:" << error;
                    static_cast<Stream *>(data)->painter->end(Event::Failed);
                },
            .serial =
                [](void *data, zkde_screencast_stream_unstable_v1 *, uint32_t high, uint32_t low) {
                    static_cast<Stream *>(data)->serial = uint64_t(high) << 32 | low;
                },
        };
        zkde_screencast_stream_unstable_v1_add_listener(slot->request, &listener, slot.get());
    }

    void setColors(const DisplayColors::Conversion *conversion, wp_image_description_v1 *surface)
    {
        if (!conversion && !m_conversion) {
            return;
        }
        const MaterialThread::Lock lock(*m_thread);
        // Applies with the next picture, which has the new colours.
        if (surface) {
            if (!m_colorSurface) {
                m_colorSurface = wp_color_manager_v1_get_surface(globals().colors, m_surface);
            }
            wp_color_management_surface_v1_set_image_description(m_colorSurface, surface, WP_COLOR_MANAGER_V1_RENDER_INTENT_RELATIVE_BPC);
        } else {
            wp_color_management_surface_v1_unset_image_description(m_colorSurface);
        }
        m_conversion = conversion ? std::optional(*conversion) : std::nullopt;
        m_pyramidKey.reset();
        m_painted = false;
        pw_loop_signal_event(m_thread->loop(), m_paintEvent);
    }

    void setActive(bool active)
    {
        if (!m_thread || m_active == active) {
            return;
        }
        const MaterialThread::Lock lock(*m_thread);
        m_active = active;
        for (Stream *stream : {m_stream.get(), m_next.get()}) {
            if (stream && stream->stream) {
                stream->forget();
                pw_stream_set_active(stream->stream, active);
            }
        }
    }

    void setMaterial(const std::optional<Material> &material)
    {
        if (!m_thread) {
            return;
        }
        MaterialThread::Lock lock(*m_thread);
        if (m_material == material) {
            return;
        }
        wl_subsurface_set_sync(m_subsurface);
        m_synchronized = true;
        if (material && m_position != material->surface.topLeft()) {
            m_position = material->surface.topLeft();
            wl_subsurface_set_position(m_subsurface, m_position.x(), m_position.y());
        }
        m_material = material;
        m_painted = false;
        pw_loop_signal_event(m_thread->loop(), m_paintEvent);
    }

    void finish()
    {
        if (m_synchronized) {
            MaterialThread::Lock lock(*m_thread);
            while (!m_painted) {
                lock.wait();
            }
        }
    }

    void release()
    {
        if (std::exchange(m_synchronized, false)) {
            wl_subsurface_set_desync(m_subsurface);
        }
    }

private:
    struct Buffer {
        EGLDisplay display;
        EGLImage image;
        GLuint texture = 0;
        ~Buffer()
        {
            glDeleteTextures(1, &texture);
            eglDestroyImage(display, image);
        }
    };

    /// One region that KWin streams. The request belongs to the GUI thread, the
    /// rest to the material thread.
    struct Stream {
        Stream(Painter *painter, const QRect &region, const QRect &screen, double scale)
            : painter(painter)
            , region(region)
            , screen(screen)
            , scale(scale)
        {
        }
        ~Stream()
        {
            if (stream) {
                spa_hook_remove(&listener);
                for (pw_buffer *buffer : imported) {
                    delete static_cast<Buffer *>(std::exchange(buffer->user_data, nullptr));
                }
                glDeleteTextures(1, &copy);
                pw_stream_destroy(stream);
            }
        }
        Q_DISABLE_COPY_MOVE(Stream)

        /// Give the buffer back.
        void forget()
        {
            if (current) {
                pw_stream_queue_buffer(stream, std::exchange(current, nullptr));
            }
        }

        Painter *const painter;
        const QRect region;
        const QRect screen;
        const double scale;

        zkde_screencast_stream_unstable_v1 *request = nullptr;
        uint64_t serial = 0;

        pw_stream *stream = nullptr;
        spa_hook listener{};
        QSize size;
        uint64_t modifier = s_implicitModifier;
        std::vector<pw_buffer *> imported;
        /// The newest picture. The material is drawn right from it, or from the copy
        /// if there is one (see copyPicture()).
        pw_buffer *current = nullptr;
        GLuint copy = 0;
        uint64_t sequence = 0;
    };

    // --- GUI thread ---

    static void closeRequest(const std::unique_ptr<Stream> &stream)
    {
        if (stream && stream->request) {
            zkde_screencast_stream_unstable_v1_close(std::exchange(stream->request, nullptr));
        }
    }

    void connectStream(Stream *stream, uint32_t node)
    {
        const MaterialThread::Lock lock(*m_thread);
        auto *properties = pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_NAME, "Krema dock background", nullptr);
        if (stream->serial) {
            pw_properties_setf(properties, PW_KEY_TARGET_OBJECT, "%" PRIu64, stream->serial);
            node = PW_ID_ANY;
        }
        stream->stream = pw_stream_new(m_thread->core(), "krema-material", properties);
        static constexpr pw_stream_events events = [] {
            pw_stream_events callbacks{};
            callbacks.version = PW_VERSION_STREAM_EVENTS;
            callbacks.state_changed = [](void *data, pw_stream_state old, pw_stream_state state, const char *error) {
                if (state == PW_STREAM_STATE_ERROR || (state == PW_STREAM_STATE_UNCONNECTED && old != PW_STREAM_STATE_UNCONNECTED)) {
                    qCInfo(lcMaterialRenderer) << "The stream of the backdrop ended:" << error;
                    static_cast<Stream *>(data)->painter->post([](Painter *painter) {
                        painter->end(painter->m_worked ? Event::Lost : Event::Failed);
                    });
                }
            };
            callbacks.param_changed = [](void *data, uint32_t id, const spa_pod *param) {
                if (id == SPA_PARAM_Format && param) {
                    useFormat(static_cast<Stream *>(data), param);
                }
            };
            callbacks.remove_buffer = [](void *data, pw_buffer *buffer) {
                dropBuffer(static_cast<Stream *>(data), buffer);
            };
            callbacks.process = [](void *data) {
                auto *stream = static_cast<Stream *>(data);
                stream->painter->process(stream);
            };
            return callbacks;
        }();
        pw_stream_add_listener(stream->stream, &stream->listener, &events, stream);

        std::vector<uint8_t> storage(1024 + 16 * m_thread->modifiers.size());
        spa_pod_builder builder{};
        spa_pod_builder_init(&builder, storage.data(), storage.size());
        const spa_pod *format = offeredFormat(&builder, scaled(stream->region.size(), stream->scale), m_thread->modifiers);
        int flags = PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_DONT_RECONNECT;
        if (!m_active) {
            flags |= PW_STREAM_FLAG_INACTIVE;
        }
        pw_stream_connect(stream->stream, PW_DIRECTION_INPUT, node, pw_stream_flags(flags), &format, 1);
    }

    /// Only buffers of the GPU: a copy through the CPU for every frame costs more
    /// than the material is worth.
    static const spa_pod *offeredFormat(spa_pod_builder *builder, const QSize &size, const std::vector<uint64_t> &modifiers)
    {
        const spa_rectangle usual(size.width(), size.height());
        const spa_rectangle smallest(1, 1);
        const spa_rectangle largest(16384, 16384);
        const spa_fraction variable(0, 1);
        const spa_fraction fastest(1000, 1);
        std::array<spa_pod_frame, 2> frames{};
        spa_pod_builder_push_object(builder, &frames[0], SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
        spa_pod_builder_add(builder,
                            SPA_FORMAT_mediaType,
                            SPA_POD_Id(SPA_MEDIA_TYPE_video),
                            SPA_FORMAT_mediaSubtype,
                            SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
                            SPA_FORMAT_VIDEO_format,
                            SPA_POD_Id(SPA_VIDEO_FORMAT_BGRA),
                            SPA_FORMAT_VIDEO_size,
                            SPA_POD_CHOICE_RANGE_Rectangle(&usual, &smallest, &largest),
                            SPA_FORMAT_VIDEO_framerate,
                            SPA_POD_Fraction(&variable),
                            // 0 lets KWin send a picture right after a change. At the
                            // refresh rate it would wait for its next tick, and the
                            // material would be a frame late.
                            SPA_FORMAT_VIDEO_maxFramerate,
                            SPA_POD_CHOICE_RANGE_Fraction(&variable, &variable, &fastest),
                            0);
        spa_pod_builder_prop(builder, SPA_FORMAT_VIDEO_modifier, SPA_POD_PROP_FLAG_MANDATORY | SPA_POD_PROP_FLAG_DONT_FIXATE);
        spa_pod_builder_push_choice(builder, &frames[1], SPA_CHOICE_Enum, 0);
        spa_pod_builder_long(builder, int64_t(modifiers.front()));
        for (const uint64_t modifier : modifiers) {
            spa_pod_builder_long(builder, int64_t(modifier));
        }
        spa_pod_builder_pop(builder, &frames[1]);
        return static_cast<spa_pod *>(spa_pod_builder_pop(builder, &frames[0]));
    }

    /// The first picture of a new region is there.
    void adoptNext()
    {
        bool adopted = false;
        std::unique_ptr<Stream> old;
        m_thread->run([&] {
            // It can have been replaced or paused since.
            if (m_next && m_next->current) {
                old = std::exchange(m_stream, std::move(m_next));
                m_pyramidKey.reset();
                paint(nullptr);
                adopted = true;
            }
        });
        if (adopted) {
            closeRequest(old);
            m_thread->run([&] {
                old.reset();
            });
            m_notify(Event::Ready);
        }
    }

    void end(Event event)
    {
        m_notify(event);
    }

    /// Run @p job in the GUI thread, unless the painter is gone by then.
    void post(void (*job)(Painter *))
    {
        QMetaObject::invokeMethod(
            qApp,
            [painter = std::weak_ptr(m_self), job] {
                if (const auto self = painter.lock()) {
                    job(*self);
                }
            },
            Qt::QueuedConnection);
    }

    // --- Material thread ---

    static void useFormat(Stream *stream, const spa_pod *param)
    {
        spa_video_info_raw info{};
        spa_format_video_raw_parse(param, &info);
        stream->size = QSize(int(info.size.width), int(info.size.height));
        stream->modifier = info.modifier;

        std::array<uint8_t, 1024> storage{};
        spa_pod_builder builder{};
        spa_pod_builder_init(&builder, storage.data(), storage.size());
        std::array params{
            static_cast<const spa_pod *>(spa_pod_builder_add_object(&builder,
                                                                    SPA_TYPE_OBJECT_ParamBuffers,
                                                                    SPA_PARAM_Buffers,
                                                                    SPA_PARAM_BUFFERS_buffers,
                                                                    SPA_POD_CHOICE_RANGE_Int(4, 4, 8),
                                                                    SPA_PARAM_BUFFERS_dataType,
                                                                    SPA_POD_CHOICE_FLAGS_Int(1 << SPA_DATA_DmaBuf))),
            static_cast<const spa_pod *>(spa_pod_builder_add_object(&builder,
                                                                    SPA_TYPE_OBJECT_ParamMeta,
                                                                    SPA_PARAM_Meta,
                                                                    SPA_PARAM_META_type,
                                                                    SPA_POD_Id(SPA_META_Header),
                                                                    SPA_PARAM_META_size,
                                                                    SPA_POD_Int(sizeof(spa_meta_header)))),
            static_cast<const spa_pod *>(
                spa_pod_builder_add_object(&builder,
                                           SPA_TYPE_OBJECT_ParamMeta,
                                           SPA_PARAM_Meta,
                                           SPA_PARAM_META_type,
                                           SPA_POD_Id(SPA_META_VideoDamage),
                                           SPA_PARAM_META_size,
                                           SPA_POD_CHOICE_RANGE_Int(16 * sizeof(spa_meta_region), sizeof(spa_meta_region), 16 * sizeof(spa_meta_region)))),
        };
        pw_stream_update_params(stream->stream, params.data(), params.size());
    }

    static void dropBuffer(Stream *stream, pw_buffer *buffer)
    {
        delete static_cast<Buffer *>(std::exchange(buffer->user_data, nullptr));
        std::erase(stream->imported, buffer);
        if (stream->current == buffer) {
            stream->current = nullptr;
        }
    }

    /// The texture of @p buffer, 0 if the GPU cannot read it.
    GLuint texture(Stream *stream, pw_buffer *buffer)
    {
        if (const auto *known = static_cast<Buffer *>(buffer->user_data)) {
            return known->texture;
        }
        static constexpr std::array<std::array<EGLAttrib, 5>, 4> planes{{
            {EGL_DMA_BUF_PLANE0_FD_EXT,
             EGL_DMA_BUF_PLANE0_OFFSET_EXT,
             EGL_DMA_BUF_PLANE0_PITCH_EXT,
             EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT,
             EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT},
            {EGL_DMA_BUF_PLANE1_FD_EXT,
             EGL_DMA_BUF_PLANE1_OFFSET_EXT,
             EGL_DMA_BUF_PLANE1_PITCH_EXT,
             EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT,
             EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT},
            {EGL_DMA_BUF_PLANE2_FD_EXT,
             EGL_DMA_BUF_PLANE2_OFFSET_EXT,
             EGL_DMA_BUF_PLANE2_PITCH_EXT,
             EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT,
             EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT},
            {EGL_DMA_BUF_PLANE3_FD_EXT,
             EGL_DMA_BUF_PLANE3_OFFSET_EXT,
             EGL_DMA_BUF_PLANE3_PITCH_EXT,
             EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT,
             EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT},
        }};
        std::vector<EGLAttrib> attributes{EGL_WIDTH, stream->size.width(), EGL_HEIGHT, stream->size.height(), EGL_LINUX_DRM_FOURCC_EXT, s_drmArgb8888};
        const spa_buffer *data = buffer->buffer;
        for (size_t i = 0; i < std::min<size_t>(data->n_datas, planes.size()); ++i) {
            const spa_data &plane = data->datas[i];
            attributes.insert(attributes.end(),
                              {planes[i][0], EGLAttrib(plane.fd), planes[i][1], EGLAttrib(plane.chunk->offset), planes[i][2], EGLAttrib(plane.chunk->stride)});
            if (stream->modifier != s_implicitModifier) {
                attributes.insert(attributes.end(), {planes[i][3], EGLAttrib(stream->modifier & 0xffffffff), planes[i][4], EGLAttrib(stream->modifier >> 32)});
            }
        }
        attributes.push_back(EGL_NONE);
        EGLImage image = eglCreateImage(m_thread->display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attributes.data());
        if (image == EGL_NO_IMAGE) {
            return 0;
        }
        auto *imported = new Buffer{.display = m_thread->display, .image = image};
        glActiveTexture(GL_TEXTURE0);
        glGenTextures(1, &imported->texture);
        glBindTexture(GL_TEXTURE_2D, imported->texture);
        glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        buffer->user_data = imported;
        stream->imported.push_back(buffer);
        return imported->texture;
    }

    /// Copy @p picture for the drawing. Mesa's llvmpipe maps a buffer of KWin again
    /// for every draw from it: it never unmaps some of these, and can read another
    /// one after it is gone, which crashes. Reading the buffer once does neither.
    bool copyPicture(Stream *stream, GLuint picture)
    {
        const QSize size = stream->size;
        const bool readable = attach(picture);
        if (readable) {
            m_pixels.resize(size_t(size.width()) * size.height());
            glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, m_pixels.data());
            glActiveTexture(GL_TEXTURE0);
            if (!stream->copy) {
                glGenTextures(1, &stream->copy);
            }
            glBindTexture(GL_TEXTURE_2D, stream->copy);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size.width(), size.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, m_pixels.data());
        }
        attach(0); // or it would keep KWin's buffer
        return readable;
    }

    /// Let the framebuffer draw into @p texture, or read it.
    bool attach(GLuint texture)
    {
        if (!m_framebuffer) {
            glGenFramebuffers(1, &m_framebuffer);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    void process(Stream *stream)
    {
        pw_buffer *newest = nullptr;
        QRegion changed;
        bool everything = !stream->current;
        while (pw_buffer *buffer = pw_stream_dequeue_buffer(stream->stream)) {
            const auto *header = static_cast<spa_meta_header *>(spa_buffer_find_meta_data(buffer->buffer, SPA_META_Header, sizeof(spa_meta_header)));
            // PipeWire drops a picture when this thread is late for the one before. The
            // next one shows what changed in it, but its damage does not say so.
            if (header && header->seq != std::exchange(stream->sequence, header->seq) + 1) {
                changed += QRect(QPoint(), stream->size);
            }
            if ((header && header->flags & SPA_META_HEADER_FLAG_CORRUPTED) || buffer->buffer->datas[0].chunk->flags & SPA_CHUNK_FLAG_CORRUPTED) {
                pw_stream_queue_buffer(stream->stream, buffer);
                continue;
            }
            if (newest) {
                pw_stream_queue_buffer(stream->stream, newest);
            }
            newest = buffer;
            if (const spa_meta *meta = spa_buffer_find_meta(buffer->buffer, SPA_META_VideoDamage)) {
                spa_meta_region *region = nullptr;
                spa_meta_for_each(region, meta)
                {
                    if (!spa_meta_region_is_valid(region)) {
                        break;
                    }
                    changed += QRect(region->region.position.x, region->region.position.y, int(region->region.size.width), int(region->region.size.height));
                }
            } else {
                everything = true;
            }
        }
        if (!newest) {
            return;
        }
        if (!everything && changed.isEmpty()) {
            // KWin also sends a picture when the dock itself changes, which the
            // picture does not show. Drawing the material for it would never end.
            pw_stream_queue_buffer(stream->stream, newest);
            return;
        }
        if (const GLuint picture = texture(stream, newest); !picture || (m_thread->software && !copyPicture(stream, picture))) {
            qCWarning(lcMaterialRenderer) << "Cannot read the buffers of KWin";
            pw_stream_queue_buffer(stream->stream, newest);
            post([](Painter *painter) {
                painter->end(Event::Failed);
            });
            return;
        }
        // PipeWire returns one buffer per picture: with one more kept here, KWin
        // would run out of its four and skip pictures.
        stream->forget();
        stream->current = newest;

        m_worked = true;
        if (stream != m_stream.get()) {
            if (everything) {
                post(&Painter::adopt);
            }
            return;
        }
        if (everything) {
            m_pyramidKey.reset();
            m_notify(Event::Ready);
        }
        if (!m_material) {
            m_pyramidKey.reset();
        } else if (everything || changed.intersects(m_reads)) {
            paint(everything ? nullptr : &changed);
        }
    }

    static void adopt(Painter *painter)
    {
        painter->adoptNext();
    }

    void detach()
    {
        if (std::exchange(m_attached, false)) {
            wl_surface_attach(m_surface, nullptr, 0, 0);
            wl_surface_commit(m_surface);
        }
    }

    bool prepareTarget(const QSize &size, const QSize &logicalSize)
    {
        if (!m_window) {
            m_window = wl_egl_window_create(m_surface, size.width(), size.height());
            m_target = eglCreateWindowSurface(m_thread->display, m_thread->config, reinterpret_cast<EGLNativeWindowType>(m_window), nullptr);
        } else if (m_size != size) {
            wl_egl_window_resize(m_window, size.width(), size.height(), 0, 0);
        }
        if (eglGetCurrentSurface(EGL_DRAW) != m_target) {
            if (!eglMakeCurrent(m_thread->display, m_target, m_target, m_thread->context)) {
                return false;
            }
            // KWin's pictures set the pace.
            eglSwapInterval(m_thread->display, 0);
        }
        if (m_size != size || m_logicalSize != logicalSize) {
            m_size = size;
            m_logicalSize = logicalSize;
            wp_viewport_set_destination(m_viewport, logicalSize.width(), logicalSize.height());
        }
        return true;
    }

    /// Draw the material and commit it. @p changed is the part of the backdrop that
    /// is new, in device pixels of the region; null means that anything can be.
    void paint(const QRegion *changed)
    {
        const bool done = m_material && m_stream && m_stream->current && paintMaterial(changed);
        if (!done) {
            detach();
        }
        m_painted = true;
        m_thread->wakeWaiting();
    }

    bool paintMaterial(const QRegion *changed)
    {
        const Material &material = *m_material;
        const Stream &stream = *m_stream;
        const double scale = stream.scale;

        // Device pixels, counted from the top left of the screen. KWin rounds the
        // position of a window and that of a subsurface in it separately.
        const QPoint regionPos = scaled(stream.region.topLeft() - stream.screen.topLeft(), scale);
        const QPoint dock = scaled(material.dock.topLeft() - stream.screen.topLeft(), scale);
        const QRect surface(dock + scaled(material.surface.topLeft(), scale), scaled(material.surface.size(), scale));
        const QRectF panel(dock + material.panel.topLeft() * scale, material.panel.size() * scale);
        const bool mirrorEdge = material.look.acrylic.has_value();
        const double margin = mirrorEdge ? 0 : s_backdropMargin * scale;
        // KWin limits an effect behind a window to the window, and the blur repeats
        // the edge of that.
        const QRectF reach = panel.adjusted(-margin, -margin, margin, margin) & QRectF(dock, QSizeF(material.dock.size()) * scale);
        const QRect area(QPoint(qRound(reach.left()), qRound(reach.top())), QPoint(qRound(reach.right()) - 1, qRound(reach.bottom()) - 1));
        const QRect captured = area & QRect(regionPos, stream.size);
        // The outermost pixel is the dark line beside the panel.
        const QRect visible = panel.adjusted(-1, -1, 1, 1).toAlignedRect() & surface;
        if (captured.isEmpty() || visible.isEmpty() || !prepareTarget(surface.size(), material.surface.size())) {
            return false;
        }
        m_reads = captured.translated(-regionPos);

        // The pyramid is that of the KWin effect. Its texels keep their place on
        // the screen while the panel grows.
        const int levels = pyramidLevels(material.look);
        const double grid = 1 << (levels - 1);
        const int before = mirrorEdge ? s_mirroredBefore : 0;
        const QPointF firstTexel((std::floor(area.x() / scale / grid) - before) * grid, (std::floor(area.y() / scale / grid) - before) * grid);
        const QPointF pyramidOrigin = firstTexel * scale - regionPos;
        const GLuint backdrop = stream.copy ? stream.copy : static_cast<Buffer *>(stream.current->user_data)->texture;

        glDisable(GL_SCISSOR_TEST);
        const PyramidKey key{.area = area, .captured = captured, .levels = levels};
        if (changed || m_pyramidKey != key) {
            const QRectF content(QPointF(area.x() / scale, area.y() / scale) - firstTexel, QSizeF(area.size()) / scale);
            if (!buildPyramid(backdrop, captured.translated(-regionPos), content, pyramidOrigin, scale, levels, mirrorEdge)) {
                return false;
            }
            m_pyramidKey = key;
        }

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, surface.width(), surface.height());
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        const auto flipped = [&surface](const QRect &rect) {
            return std::array<EGLint, 4>{rect.x() - surface.x(), surface.bottom() - rect.bottom(), rect.width(), rect.height()};
        };
        const auto scissor = flipped(visible);
        glEnable(GL_SCISSOR_TEST);
        glScissor(scissor[0], scissor[1], scissor[2], scissor[3]);

        const auto &pass = m_thread->materialPass;
        glUseProgram(pass.id);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_pyramid);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, backdrop);
        const QPointF center = (panel.center() - regionPos - pyramidOrigin) / scale;
        const QPoint origin = surface.topLeft() - regionPos;
        glUniform2f(pass.backdropSize, float(stream.size.width()), float(stream.size.height()));
        glUniform2f(pass.pyramidSize, float(m_pyramidSize.width()), float(m_pyramidSize.height()));
        glUniform2f(pass.pyramidOrigin, float(pyramidOrigin.x()), float(pyramidOrigin.y()));
        glUniform3f(pass.surface, float(origin.x()), float(origin.y()), float(surface.height()));
        glUniform4f(pass.panelBox, float(center.x()), float(center.y()), float(material.panel.width() / 2), float(material.panel.height() / 2));
        glUniform1f(pass.panelRadius, float(material.radius));
        glUniform1i(pass.smoothCorners, material.look.smoothCorners ? 1 : 0);
        glUniform1f(pass.deviceScale, float(scale));
        glUniform1f(pass.diffusion, float(material.look.diffusion));
        glUniform1f(pass.light, material.look.light ? 1.0F : 0.0F);
        glUniform1f(pass.opacity, float(material.opacity));
        const auto &acrylic = material.look.acrylic;
        glUniform1i(pass.isAcrylic, acrylic ? 1 : 0);
        if (acrylic) {
            glUniform3f(pass.acrylicTint, float(qRed(acrylic->tint)) / 255, float(qGreen(acrylic->tint)) / 255, float(qBlue(acrylic->tint)) / 255);
            glUniform1f(pass.acrylicTintOpacity, float(acrylic->tintOpacity));
            glUniform1f(pass.acrylicBlur, float(acrylic->blur));
        }
        pass.setColors(m_conversion);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // KWin repaints the screen only where the material is different. The blur of
        // Acrylic reaches farther than most panels are thick.
        QRect damage = visible | m_visible;
        if (changed && m_attached && m_visible == visible && !acrylic) {
            const int spread = scaled(s_spread, scale);
            damage &= changed->boundingRect().translated(regionPos).adjusted(-spread, -spread, spread, spread);
        }
        m_visible = visible;
        updateOpaqueRegion(material);
        m_attached = true;
        if (m_thread->swapWithDamage) {
            auto rect = flipped(damage & surface);
            m_thread->swapWithDamage(m_thread->display, m_target, rect.data(), 1);
        } else {
            eglSwapBuffers(m_thread->display, m_target);
        }
        return true;
    }

    /// See drawMaterial() of the KWin effect. Here the first row of every texture is
    /// the topmost.
    bool buildPyramid(GLuint backdrop, const QRect &captured, const QRectF &content, const QPointF &origin, double scale, int levels, bool mirrorEdge)
    {
        const int after = mirrorEdge ? s_mirroredAfter << (levels - 1) : 0;
        const QSize size = textureSize(m_pyramidSize, QSize(int(std::ceil(content.right())) + after, int(std::ceil(content.bottom())) + after));
        glActiveTexture(GL_TEXTURE1);
        if (size != m_pyramidSize || levels != m_pyramidLevels) {
            m_pyramidSize = size;
            m_pyramidLevels = levels;
            glDeleteTextures(1, &m_pyramid);
            glGenTextures(1, &m_pyramid);
            glBindTexture(GL_TEXTURE_2D, m_pyramid);
            glTexStorage2D(GL_TEXTURE_2D, levels, GL_RGB10_A2, size.width(), size.height());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glBindTexture(GL_TEXTURE_2D, m_pyramid);
        if (!attach(m_pyramid)) {
            return false;
        }

        const auto &base = m_thread->backdropPass;
        glUseProgram(base.id);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, backdrop);
        glUniform4f(base.captured, float(captured.left()), float(captured.top()), float(captured.right()), float(captured.bottom()));
        glUniform1i(base.mirrorEdge, mirrorEdge ? 1 : 0);
        glUniform2f(base.pyramidOrigin, float(origin.x()), float(origin.y()));
        glUniform1f(base.deviceScale, float(scale));
        base.setColors(m_conversion);
        const auto limitTo = [&](int level) {
            const double texel = 1 << level;
            const QRect used = QRectF(content.topLeft() / texel, content.size() / texel).toAlignedRect();
            glScissor(used.x() - s_pyramidPadding, used.y() - s_pyramidPadding, used.width() + 2 * s_pyramidPadding, used.height() + 2 * s_pyramidPadding);
        };
        glEnable(GL_SCISSOR_TEST);
        limitTo(0);
        glViewport(0, 0, size.width(), size.height());
        glDrawArrays(GL_TRIANGLES, 0, 3);

        const auto &step = m_thread->pyramidPass;
        glUseProgram(step.id);
        glUniform1i(step.mirrorEdge, mirrorEdge ? 1 : 0);
        glActiveTexture(GL_TEXTURE1);
        for (int level = 1; level < levels; ++level) {
            // Reading a level while drawing into another one of the same texture
            // is defined only if the sampler cannot reach the latter.
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, level - 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, level - 1);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_pyramid, level);
            glViewport(0, 0, size.width() >> level, size.height() >> level);
            const float above = float(1 << (level - 1));
            glUniform2f(step.texel, above / float(size.width()), above / float(size.height()));
            // Centres of the outermost texels, or the edges for a mirror image.
            const double texel = 1 << level;
            const QPointF inset = mirrorEdge ? QPointF() : QPointF(0.5, 0.5);
            const QPointF first = content.topLeft() / texel + inset;
            const QPointF last = content.bottomRight() / texel - inset;
            glUniform4f(step.content, float(first.x()), float(first.y()), float(std::max(first.x(), last.x())), float(std::max(first.y(), last.y())));
            limitTo(level);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        glDisable(GL_SCISSOR_TEST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, levels - 1);
        return true;
    }

    /// The middle of the material hides what is below, so KWin need not paint that.
    void updateOpaqueRegion(const Material &material)
    {
        const double corner = 1.53 * material.radius;
        const QRectF panel = material.panel.translated(-material.surface.topLeft());
        const auto inside = [&panel](double x, double y) {
            const QRectF rect = panel.adjusted(x, y, -x, -y);
            const QPoint topLeft(int(std::ceil(rect.left())), int(std::ceil(rect.top())));
            const QPoint bottomRight(int(std::floor(rect.right())) - 1, int(std::floor(rect.bottom())) - 1);
            return QRect(topLeft, bottomRight);
        };
        const std::array rects = material.opacity < 1 ? std::array{QRect(), QRect()} : std::array{inside(corner, 1), inside(1, corner)};
        if (m_opaque == rects) {
            return;
        }
        m_opaque = rects;
        wl_region *region = wl_compositor_create_region(globals().compositor);
        for (const QRect &rect : rects) {
            if (!rect.isEmpty()) {
                wl_region_add(region, rect.x(), rect.y(), rect.width(), rect.height());
            }
        }
        wl_surface_set_opaque_region(m_surface, region);
        wl_region_destroy(region);
    }

    struct PyramidKey {
        QRect area, captured;
        int levels;
        bool operator==(const PyramidKey &) const = default;
    };

    const std::function<void(Event)> m_notify;
    const std::shared_ptr<MaterialThread> m_thread;
    /// Lives as long as this, for post().
    const std::shared_ptr<Painter *> m_self = std::make_shared<Painter *>(this);

    wl_surface *m_surface = nullptr;
    wl_subsurface *m_subsurface = nullptr;
    wp_viewport *m_viewport = nullptr;

    /// The next one replaces the other with its first picture.
    std::unique_ptr<Stream> m_stream;
    std::unique_ptr<Stream> m_next;
    bool m_active = true;
    std::atomic_bool m_worked = false;

    wl_output *m_output = nullptr;
    std::unique_ptr<DisplayColors> m_colors;
    wp_color_management_surface_v1 *m_colorSurface = nullptr;

    // Shared under the lock of the thread.
    spa_source *m_paintEvent = nullptr;
    std::optional<Material> m_material;
    std::optional<DisplayColors::Conversion> m_conversion;
    QPoint m_position;
    bool m_painted = true;

    /// Belongs to the thread that commits the dock's surface.
    bool m_synchronized = false;

    // Material thread
    wl_egl_window *m_window = nullptr;
    EGLSurface m_target = EGL_NO_SURFACE;
    QSize m_size;
    QSize m_logicalSize;
    bool m_attached = false;
    QRect m_visible;
    std::array<QRect, 2> m_opaque;
    /// What the material shows of the region, in device pixels.
    QRect m_reads;
    GLuint m_pyramid = 0;
    GLuint m_framebuffer = 0;
    std::vector<uint32_t> m_pixels; ///< for copyPicture()
    QSize m_pyramidSize = QSize(0, 0);
    int m_pyramidLevels = 0;
    std::optional<PyramidKey> m_pyramidKey;
};

bool MaterialRenderer::isSupported()
{
    const Globals &wayland = globals();
    return wayland.compositor && wayland.subcompositor && wayland.viewporter && wayland.screencast && wayland.hidesOwnWindows;
}

MaterialRenderer::MaterialRenderer(wl_surface *dock, std::function<void(Event)> notify)
    : m_painter(std::make_unique<Painter>(dock, std::move(notify)))
{
}

MaterialRenderer::~MaterialRenderer() = default;

void MaterialRenderer::setRegion(const QRect &region, const QRect &screen, double scale, wl_output *output)
{
    m_painter->setRegion(region, screen, scale, output);
}

void MaterialRenderer::pause()
{
    m_painter->setActive(false);
}

void MaterialRenderer::resume()
{
    m_painter->setActive(true);
}

void MaterialRenderer::setMaterial(const std::optional<Material> &material)
{
    m_painter->setMaterial(material);
}

void MaterialRenderer::finish()
{
    m_painter->finish();
}

void MaterialRenderer::release()
{
    m_painter->release();
}

} // namespace krema
