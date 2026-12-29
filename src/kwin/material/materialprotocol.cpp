// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "materialprotocol.h"

#include <wayland/display.h>
#include <wayland_server.h>

#include <QTimer>

#include <algorithm>
#include <chrono>
#include <utility>

using namespace std::chrono_literals;

namespace krema
{

namespace
{
// Beyond any output; keeps the arithmetic on hostile input small.
constexpr double s_maxSize = 32767.0;
}

void MaterialCommit::mergeInto(KWin::RawSurfaceAttachedState *target)
{
    auto other = static_cast<MaterialCommit *>(target);
    if (shape) {
        other->shape = std::exchange(shape, std::nullopt);
    }
    if (material) {
        other->material = std::exchange(material, std::nullopt);
    }
    if (smoothCorners) {
        other->smoothCorners = std::exchange(smoothCorners, std::nullopt);
    }
}

MaterialSurface::MaterialSurface(MaterialManager *manager, KWin::SurfaceInterface *surface)
    : SurfaceExtension(surface)
    , m_manager(manager)
{
}

void MaterialSurface::apply(MaterialCommit *commit)
{
    const MaterialState next{
        .shape = std::exchange(commit->shape, std::nullopt).value_or(m_state.shape),
        .material = std::exchange(commit->material, std::nullopt).value_or(m_state.material),
        .smoothCorners = std::exchange(commit->smoothCorners, std::nullopt).value_or(m_state.smoothCorners),
    };
    if (next != m_state) {
        m_state = next;
        Q_EMIT m_manager->changed(surface);
    }
}

void MaterialSurface::krema_material_v1_destroy_resource(Resource *)
{
    pending->shape = MaterialShape{};
    pending->material = Material{};
    pending->smoothCorners = MaterialState{}.smoothCorners;
}

void MaterialSurface::krema_material_v1_destroy(Resource *resource)
{
    wl_resource_destroy(resource->handle);
}

void MaterialSurface::krema_material_v1_set_panel(Resource *, wl_fixed_t x, wl_fixed_t y, wl_fixed_t width, wl_fixed_t height, wl_fixed_t radius)
{
    const double w = std::clamp(wl_fixed_to_double(width), 0.0, s_maxSize);
    const double h = std::clamp(wl_fixed_to_double(height), 0.0, s_maxSize);
    pending->shape = MaterialShape{
        .rect = KWin::RectF(wl_fixed_to_double(x), wl_fixed_to_double(y), w, h),
        .radius = std::clamp(wl_fixed_to_double(radius), 0.0, std::min(w, h) / 2.0),
    };
}

void MaterialSurface::krema_material_v1_set_liquid_glass(Resource *, uint32_t appearance, wl_fixed_t diffusion, wl_fixed_t opacity)
{
    pending->material = Material{
        .opacity = std::clamp(wl_fixed_to_double(opacity), 0.0, 1.0),
        .diffusion = std::clamp(wl_fixed_to_double(diffusion), 0.0, 1.0),
        .light = appearance == appearance_light,
    };
}

void MaterialSurface::krema_material_v1_set_acrylic(Resource *, uint32_t tint, wl_fixed_t luminosity, wl_fixed_t color, wl_fixed_t blur, wl_fixed_t opacity)
{
    pending->material = Material{
        .opacity = std::clamp(wl_fixed_to_double(opacity), 0.0, 1.0),
        .acrylic = true,
        .tint = tint,
        .luminosity = std::clamp(wl_fixed_to_double(luminosity), 0.0, 1.0),
        .color = std::clamp(wl_fixed_to_double(color), 0.0, 1.0),
        .blur = std::clamp(wl_fixed_to_double(blur), 0.0, 30.0),
    };
}

void MaterialSurface::krema_material_v1_set_corners(Resource *, uint32_t corners)
{
    pending->smoothCorners = corners != corners_round;
}

MaterialManager::MaterialManager()
    : QObject(KWin::waylandServer()->display())
{
    const auto bind = [](wl_client *client, void *data, uint32_t version, uint32_t id) {
        static_cast<MaterialManager *>(data)->add(client, id, int(version));
    };
    m_global = wl_global_create(*KWin::waylandServer()->display(), interface(), interface()->version, this, bind);
}

const MaterialState *MaterialManager::state(KWin::SurfaceInterface *surface) const
{
    const auto it = m_surfaces.find(surface);
    return it == m_surfaces.end() ? nullptr : &it->second->state();
}

void MaterialManager::retire()
{
    m_retired = true;
    wl_global_remove(m_global);
    m_surfaces.clear();
    // A client that binds before it hears of the removal would be killed with a
    // protocol error if the global were already destroyed.
    QTimer::singleShot(5s, this, [this]() {
        m_unreachable = true;
        deleteIfUnused();
    });
}

void MaterialManager::deleteIfUnused()
{
    // Bound managers need this object: without it the generated code would
    // ignore get_material, and the next request on the missing id kills the client.
    if (m_unreachable && resourceMap().isEmpty()) {
        // Not in the destructor: at shutdown the display has already freed it.
        wl_global_destroy(m_global);
        deleteLater();
    }
}

void MaterialManager::krema_material_manager_v1_destroy_resource(Resource *)
{
    deleteIfUnused();
}

void MaterialManager::krema_material_manager_v1_destroy(Resource *resource)
{
    wl_resource_destroy(resource->handle);
}

void MaterialManager::krema_material_manager_v1_get_material(Resource *resource, uint32_t id, wl_resource *surfaceResource)
{
    KWin::SurfaceInterface *surface = KWin::SurfaceInterface::get(surfaceResource);
    if (m_retired || !surface) {
        // The wrapper leaves an inert object behind when it goes out of scope.
        QtWaylandServer::krema_material_v1 inert(resource->client(), id, resource->version());
        return;
    }

    std::unique_ptr<MaterialSurface> &material = m_surfaces[surface];
    if (!material) {
        material = std::make_unique<MaterialSurface>(this, surface);
        connect(surface, &KWin::SurfaceInterface::aboutToBeDestroyed, this, [this, surface]() {
            m_surfaces.erase(surface);
        });
    } else if (material->resource()) {
        wl_resource_post_error(resource->handle, error_material_exists, "the surface already has a material object");
        return;
    }
    material->init(resource->client(), id, resource->version());
}

} // namespace krema
