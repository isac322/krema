// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QGenericMatrix>

#include <array>
#include <cstdint>
#include <functional>

struct wl_output;
struct wp_color_manager_v1;
struct wp_color_management_output_v1;
struct wp_image_description_v1;
struct wp_image_description_info_v1;

namespace krema
{

/// The colours of one output, for MaterialRenderer. The KWin effect computes the material
/// in the primaries of the display, but KWin streams sRGB. Follows changes, such as
/// HDR or the night light.
///
/// Lives in the GUI thread, or where that waits.
class DisplayColors
{
public:
    /// Between linear RGB values.
    struct Conversion {
        QMatrix3x3 srgbToBlending; ///< To the primaries that KWin blends in.
        QMatrix3x3 blendingToDisplay;
        QMatrix3x3 displayToBlending;
    };

    /// @p conversion and the description of a surface in the primaries of the display
    /// with gamma 2.2; both are null for an sRGB output. The description is valid
    /// during the call.
    using Changed = std::function<void(const Conversion *conversion, wp_image_description_v1 *surface)>;

    DisplayColors(wp_color_manager_v1 *manager, wl_output *output, Changed changed);
    ~DisplayColors();
    Q_DISABLE_COPY_MOVE(DisplayColors)

private:
    /// x and y of red, green, blue and white in millionths, as in the protocol.
    using Primaries = std::array<int32_t, 8>;

    static QMatrix3x3 matrix(const Primaries &from, const Primaries &to);

    void ask();
    void readInformation();
    void describeSurface();
    void forget();

    wp_color_manager_v1 *const m_manager;
    const Changed m_changed;
    wp_color_management_output_v1 *m_output = nullptr;
    wp_image_description_v1 *m_outputDescription = nullptr;
    wp_image_description_info_v1 *m_information = nullptr;
    wp_image_description_v1 *m_surfaceDescription = nullptr;
    Primaries m_blending{};
    Primaries m_display{};
};

} // namespace krema
