// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QRect>
#include <QRectF>
#include <QRgb>

#include <functional>
#include <memory>
#include <optional>

struct wl_output;
struct wl_surface;

namespace krema
{

/// What a panel is made of: Liquid Glass or, if set, Acrylic.
struct MaterialLook {
    bool smoothCorners = true; ///< as on macOS, else parts of a circle
    double diffusion = 0.5;
    bool light = false;

    /// The Acrylic of Windows 11 (acrylic.glsl).
    struct Acrylic {
        QRgb tint = 0;
        double luminosity = 0; ///< how much of its lightness the panel takes
        double color = 0; ///< how much of its hue and saturation
        double blur = 0; ///< standard deviation
        bool operator==(const Acrylic &) const = default;
    };
    std::optional<Acrylic> acrylic;

    bool operator==(const MaterialLook &) const = default;
};

/// Draws the Liquid Glass or Acrylic of one dock when Krema's KWin effect cannot,
/// because it is missing or was built for another KWin.
///
/// KWin streams the screen behind the dock through PipeWire and leaves out the
/// windows of the process that asked. The material goes into a subsurface below the
/// dock, so that a change behind the dock redraws neither its icons nor the rest
/// of its surface, which is as wide as the screen. One thread draws the material of
/// all docks, straight from KWin's buffers.
///
/// All lengths are logical pixels.
class MaterialRenderer
{
public:
    enum class Event {
        Ready, ///< The first picture of the backdrop since resume() is there.
        Lost, ///< KWin ended a stream that had worked.
        Failed, ///< There is no stream.
    };

    struct Material {
        QRect dock; ///< The dock's surface, global.
        QRect surface; ///< The subsurface in the dock's, on whole device pixels.
        QRectF panel; ///< In the dock's surface.
        double radius = 0;
        double opacity = 1;
        MaterialLook look;
        bool operator==(const Material &) const = default;
    };

    /// Whether KWin can stream a region without Krema's own windows (6.6 or
    /// newer). Asks KWin once.
    [[nodiscard]] static bool isSupported();

    /// @p notify runs in the material thread or the GUI thread.
    MaterialRenderer(wl_surface *dock, std::function<void(Event)> notify);
    /// Waits for the material thread. The dock's surface must still exist.
    ~MaterialRenderer();
    Q_DISABLE_COPY_MOVE(MaterialRenderer)

    // The functions below run while the GUI thread does nothing else: in it, or
    // in the render thread that it waits for.

    /// Stream @p region of @p screen, both global, which @p output shows. The region
    /// starts on a whole device pixel. The previous region stays in use until the
    /// first picture of the new one.
    void setRegion(const QRect &region, const QRect &screen, double scale, wl_output *output);

    /// Without a dock on the screen, KWin has nothing to stream.
    void pause();
    void resume();

    // The rest runs in the thread that commits the dock's surface.

    /// Draw @p material, or remove it, with the dock's next commit.
    void setMaterial(const std::optional<Material> &material);
    /// Wait until what setMaterial() asked for is committed. Call it right before the
    /// dock's commit.
    void finish();
    /// After the dock's commit: changes of the backdrop appear on their own again.
    void release();

private:
    class Painter;
    std::unique_ptr<Painter> m_painter;
};

} // namespace krema
