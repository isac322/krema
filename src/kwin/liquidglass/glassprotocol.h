// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "qwayland-server-krema-liquid-glass-v1.h"

#include <core/rect.h>
#include <wayland/surface.h>

#include <QObject>

#include <memory>
#include <optional>
#include <unordered_map>

namespace krema
{

/// Shape of the glass in surface-local coordinates; an empty rect is no glass.
struct GlassShape {
    KWin::RectF rect;
    double radius = 0.0;

    bool operator==(const GlassShape &) const = default;
};

struct GlassMaterial {
    double opacity = 1.0;
    // Liquid Glass
    double diffusion = 0.5;
    bool light = false;
    // Acrylic
    bool acrylic = false;
    uint32_t tint = 0; // 0xRRGGBB
    double luminosity = 0.0;
    double color = 0.0;
    double blur = 0.0; // standard deviation in logical pixels

    bool operator==(const GlassMaterial &) const = default;
};

struct GlassState {
    GlassShape shape;
    GlassMaterial material;

    bool operator==(const GlassState &) const = default;
};

/// What one wl_surface.commit changes. Not a KWin::SurfaceAttachedState: that
/// one replaces the target as a whole, so a commit without glass requests would
/// undo an earlier one that is still waiting in the same transaction.
struct GlassCommit final : public KWin::RawSurfaceAttachedState {
    void mergeInto(KWin::RawSurfaceAttachedState *target) override;

    std::optional<GlassShape> shape;
    std::optional<GlassMaterial> material;
};

class GlassManager;

/// The glass of one wl_surface. Lives as long as the surface, so that a panel
/// whose client object is destroyed still goes away with the next commit.
class GlassSurface final : public KWin::SurfaceExtension<GlassSurface, GlassCommit>, public QtWaylandServer::krema_liquid_glass_v1
{
public:
    GlassSurface(GlassManager *manager, KWin::SurfaceInterface *surface);

    void apply(GlassCommit *commit);

    [[nodiscard]] const GlassState &state() const
    {
        return m_state;
    }

protected:
    void krema_liquid_glass_v1_destroy_resource(Resource *resource) override;
    void krema_liquid_glass_v1_destroy(Resource *resource) override;
    void krema_liquid_glass_v1_set_panel(Resource *resource, wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height, wl_fixed_t radius) override;
    void krema_liquid_glass_v1_set_material(Resource *resource, uint32_t appearance, wl_fixed_t diffusion, wl_fixed_t opacity) override;
    void
    krema_liquid_glass_v1_set_acrylic(Resource *resource, uint32_t tint, wl_fixed_t luminosity, wl_fixed_t color, wl_fixed_t blur, wl_fixed_t opacity) override;

private:
    GlassManager *const m_manager;
    GlassState m_state;
};

/// The krema_liquid_glass_manager_v1 global. Owned by the Wayland display.
class GlassManager final : public QObject, public QtWaylandServer::krema_liquid_glass_manager_v1
{
    Q_OBJECT

public:
    GlassManager();

    /// Null if the surface never had glass.
    [[nodiscard]] const GlassState *state(KWin::SurfaceInterface *surface) const;

    /// Withdraws the global and all glass, then deletes itself as soon as no
    /// client can reach it any more.
    void retire();

Q_SIGNALS:
    void changed(KWin::SurfaceInterface *surface);

protected:
    void krema_liquid_glass_manager_v1_destroy_resource(Resource *resource) override;
    void krema_liquid_glass_manager_v1_destroy(Resource *resource) override;
    void krema_liquid_glass_manager_v1_get_glass(Resource *resource, uint32_t id, wl_resource *surface) override;

private:
    void deleteIfUnused();

    // Not the generated global: that one can only be destroyed, not removed.
    wl_global *m_global = nullptr;
    std::unordered_map<KWin::SurfaceInterface *, std::unique_ptr<GlassSurface>> m_surfaces;
    bool m_retired = false;
    bool m_unreachable = false;
};

} // namespace krema
