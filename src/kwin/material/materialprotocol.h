// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "qwayland-server-krema-material-v1.h"

#include <core/rect.h>
#include <wayland/surface.h>

#include <QObject>

#include <memory>
#include <optional>
#include <unordered_map>

namespace krema
{

/// Shape of the panel in surface-local coordinates; an empty rect is no panel.
struct MaterialShape {
    KWin::RectF rect;
    double radius = 0.0;

    bool operator==(const MaterialShape &) const = default;
};

struct Material {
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

    bool operator==(const Material &) const = default;
};

struct MaterialState {
    MaterialShape shape;
    Material material;
    bool smoothCorners = true;

    bool operator==(const MaterialState &) const = default;
};

/// What one wl_surface.commit changes. Not a KWin::SurfaceAttachedState: that
/// one replaces the target as a whole, so a commit without material requests would
/// undo an earlier one that is still waiting in the same transaction.
struct MaterialCommit final : public KWin::RawSurfaceAttachedState {
    void mergeInto(KWin::RawSurfaceAttachedState *target) override;

    std::optional<MaterialShape> shape;
    std::optional<Material> material;
    std::optional<bool> smoothCorners;
};

class MaterialManager;

/// The material of one wl_surface. Lives as long as the surface, so that a panel
/// whose client object is destroyed still goes away with the next commit.
class MaterialSurface final : public KWin::SurfaceExtension<MaterialSurface, MaterialCommit>, public QtWaylandServer::krema_material_v1
{
public:
    MaterialSurface(MaterialManager *manager, KWin::SurfaceInterface *surface);

    void apply(MaterialCommit *commit);

    [[nodiscard]] const MaterialState &state() const
    {
        return m_state;
    }

protected:
    void krema_material_v1_destroy_resource(Resource *resource) override;
    void krema_material_v1_destroy(Resource *resource) override;
    void krema_material_v1_set_panel(Resource *resource, wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height, wl_fixed_t radius) override;
    void krema_material_v1_set_liquid_glass(Resource *resource, uint32_t appearance, wl_fixed_t diffusion, wl_fixed_t opacity) override;
    void
    krema_material_v1_set_acrylic(Resource *resource, uint32_t tint, wl_fixed_t luminosity, wl_fixed_t color, wl_fixed_t blur, wl_fixed_t opacity) override;
    void krema_material_v1_set_corners(Resource *resource, uint32_t corners) override;

private:
    MaterialManager *const m_manager;
    MaterialState m_state;
};

/// The krema_material_manager_v1 global. Owned by the Wayland display.
class MaterialManager final : public QObject, public QtWaylandServer::krema_material_manager_v1
{
    Q_OBJECT

public:
    MaterialManager();

    /// Null if the surface never had material.
    [[nodiscard]] const MaterialState *state(KWin::SurfaceInterface *surface) const;

    /// Withdraws the global and all material, then deletes itself as soon as no
    /// client can reach it any more.
    void retire();

Q_SIGNALS:
    void changed(KWin::SurfaceInterface *surface);

protected:
    void krema_material_manager_v1_destroy_resource(Resource *resource) override;
    void krema_material_manager_v1_destroy(Resource *resource) override;
    void krema_material_manager_v1_get_material(Resource *resource, uint32_t id, wl_resource *surface) override;

private:
    void deleteIfUnused();

    // Not the generated global: that one can only be destroyed, not removed.
    wl_global *m_global = nullptr;
    std::unordered_map<KWin::SurfaceInterface *, std::unique_ptr<MaterialSurface>> m_surfaces;
    bool m_retired = false;
    bool m_unreachable = false;
};

} // namespace krema
