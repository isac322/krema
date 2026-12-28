// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "displaycolors.h"

#include "wayland-color-management-v1-client-protocol.h"

#include <QMatrix4x4>
#include <QVector3D>

#include <unistd.h>

namespace krema
{

namespace
{

constexpr std::array<int32_t, 8> s_srgb{640'000, 330'000, 300'000, 600'000, 150'000, 60'000, 312'700, 329'000};

/// CIE XYZ of colour @p index of @p primaries, with Y = 1.
QVector3D xyz(const std::array<int32_t, 8> &primaries, size_t index)
{
    const double x = primaries[2 * index] / 1e6;
    const double y = primaries[2 * index + 1] / 1e6;
    return {float(x / y), 1.0F, float((1.0 - x - y) / y)};
}

/// From linear RGB to CIE XYZ.
QMatrix4x4 toXyz(const std::array<int32_t, 8> &primaries)
{
    const QVector3D r = xyz(primaries, 0);
    const QVector3D g = xyz(primaries, 1);
    const QVector3D b = xyz(primaries, 2);
    QMatrix4x4 result(r.x(), g.x(), b.x(), 0, r.y(), g.y(), b.y(), 0, r.z(), g.z(), b.z(), 0, 0, 0, 0, 1);
    result.scale(result.inverted().map(xyz(primaries, 3)));
    return result;
}

} // namespace

DisplayColors::DisplayColors(wp_color_manager_v1 *manager, wl_output *output, Changed changed)
    : m_manager(manager)
    , m_changed(std::move(changed))
    , m_output(wp_color_manager_v1_get_output(manager, output))
{
    static constexpr wp_color_management_output_v1_listener listener{
        .image_description_changed =
            [](void *data, wp_color_management_output_v1 *) {
                static_cast<DisplayColors *>(data)->ask();
            },
    };
    wp_color_management_output_v1_add_listener(m_output, &listener, this);
    ask();
}

DisplayColors::~DisplayColors()
{
    forget();
    wp_color_management_output_v1_destroy(m_output);
}

/// The same as KWin's relative colorimetric intent: Bradford's adaptation of white.
QMatrix3x3 DisplayColors::matrix(const Primaries &from, const Primaries &to)
{
    const QMatrix4x4 bradford(0.8951F, 0.2664F, -0.1614F, 0, -0.7502F, 1.7135F, 0.0367F, 0, 0.0389F, -0.0685F, 1.0296F, 0, 0, 0, 0, 1);
    QMatrix4x4 adaptation;
    adaptation.scale(bradford.map(xyz(to, 3)) / bradford.map(xyz(from, 3)));
    return (toXyz(to).inverted() * bradford.inverted() * adaptation * bradford * toXyz(from)).toGenericMatrix<3, 3>();
}

void DisplayColors::ask()
{
    forget();
    m_outputDescription = wp_color_management_output_v1_get_image_description(m_output);
    static constexpr wp_image_description_v1_listener listener{
        // The output is gone.
        .failed = [](void *, wp_image_description_v1 *, uint32_t, const char *) { },
        .ready =
            [](void *data, wp_image_description_v1 *, uint32_t) {
                static_cast<DisplayColors *>(data)->readInformation();
            },
    };
    wp_image_description_v1_add_listener(m_outputDescription, &listener, this);
}

void DisplayColors::readInformation()
{
    m_blending = m_display = s_srgb;
    m_information = wp_image_description_v1_get_information(m_outputDescription);
    using Info = wp_image_description_info_v1;
    static constexpr wp_image_description_info_v1_listener listener{
        .done =
            [](void *data, Info *) {
                auto *colors = static_cast<DisplayColors *>(data);
                wp_image_description_info_v1_destroy(std::exchange(colors->m_information, nullptr));
                colors->describeSurface();
            },
        .icc_file =
            [](void *, Info *, int32_t file, uint32_t) {
                close(file);
            },
        .primaries =
            [](void *data, Info *, int32_t rx, int32_t ry, int32_t gx, int32_t gy, int32_t bx, int32_t by, int32_t wx, int32_t wy) {
                static_cast<DisplayColors *>(data)->m_blending = {rx, ry, gx, gy, bx, by, wx, wy};
            },
        .primaries_named = [](void *, Info *, uint32_t) { },
        .tf_power = [](void *, Info *, uint32_t) { },
        // KWin always blends with gamma 2.2.
        .tf_named = [](void *, Info *, uint32_t) { },
        .luminances = [](void *, Info *, uint32_t, uint32_t, uint32_t) { },
        .target_primaries =
            [](void *data, Info *, int32_t rx, int32_t ry, int32_t gx, int32_t gy, int32_t bx, int32_t by, int32_t wx, int32_t wy) {
                static_cast<DisplayColors *>(data)->m_display = {rx, ry, gx, gy, bx, by, wx, wy};
            },
        .target_luminance = [](void *, Info *, uint32_t, uint32_t) { },
        .target_max_cll = [](void *, Info *, uint32_t) { },
        .target_max_fall = [](void *, Info *, uint32_t) { },
    };
    wp_image_description_info_v1_add_listener(m_information, &listener, this);
}

void DisplayColors::describeSurface()
{
    if (m_blending == s_srgb && m_display == s_srgb) {
        m_changed(nullptr, nullptr);
        return;
    }
    auto *creator = wp_color_manager_v1_create_parametric_creator(m_manager);
    wp_image_description_creator_params_v1_set_tf_named(creator, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22);
    const auto &[rx, ry, gx, gy, bx, by, wx, wy] = m_display;
    wp_image_description_creator_params_v1_set_primaries(creator, rx, ry, gx, gy, bx, by, wx, wy);
    // The luminances of sRGB, but with a black of 0: KWin subtracts the black from
    // premultiplied colours, which darkens translucent pixels.
    wp_image_description_creator_params_v1_set_luminances(creator, 0, 80, 80);
    m_surfaceDescription = wp_image_description_creator_params_v1_create(creator);
    static constexpr wp_image_description_v1_listener listener{
        .failed =
            [](void *data, wp_image_description_v1 *, uint32_t, const char *) {
                static_cast<DisplayColors *>(data)->m_changed(nullptr, nullptr);
            },
        .ready =
            [](void *data, wp_image_description_v1 *description, uint32_t) {
                const auto *colors = static_cast<DisplayColors *>(data);
                const Conversion conversion{
                    .srgbToBlending = matrix(s_srgb, colors->m_blending),
                    .blendingToDisplay = matrix(colors->m_blending, colors->m_display),
                    .displayToBlending = matrix(colors->m_display, colors->m_blending),
                };
                colors->m_changed(&conversion, description);
            },
    };
    wp_image_description_v1_add_listener(m_surfaceDescription, &listener, this);
}

void DisplayColors::forget()
{
    if (m_information) {
        wp_image_description_info_v1_destroy(std::exchange(m_information, nullptr));
    }
    for (wp_image_description_v1 **description : {&m_outputDescription, &m_surfaceDescription}) {
        if (*description) {
            wp_image_description_v1_destroy(std::exchange(*description, nullptr));
        }
    }
}

} // namespace krema
