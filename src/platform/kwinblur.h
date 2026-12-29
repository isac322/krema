// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QVersionNumber>

class KConfig;

namespace krema
{

/// What KWin's blur does to the picture behind a window, for the previews
/// that Krema draws itself.
struct KWinBlur {
    /// Standard deviation of the blur in logical pixels, 0 for none.
    qreal radius = 0;
    /// Factor on the saturation of the blurred picture.
    qreal saturation = 1;

    /// As set in @p kwinrc for a KWin of version @p kwin.
    [[nodiscard]] static KWinBlur read(const KConfig &kwinrc, const QVersionNumber &kwin);

    bool operator==(const KWinBlur &) const = default;
};

} // namespace krema
