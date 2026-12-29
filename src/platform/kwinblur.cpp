// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "kwinblur.h"

#include <KConfig>
#include <KConfigGroup>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace krema
{

KWinBlur KWinBlur::read(const KConfig &kwinrc, const QVersionNumber &kwin)
{
    const KConfigGroup effect = kwinrc.group(u"Effect-blur"_s);

    // BlurEffect::initBlurStrengthValues(): how often the picture is halved, and
    // how far apart the samples of each pass are. The same since KWin 6.0.
    const int strength = std::clamp(effect.readEntry("BlurStrength", 15), 1, 15);
    int halvings = 0;
    qreal offset = 0;
    if (strength <= 2) {
        halvings = 1;
        offset = 1 + strength / 2.0;
    } else if (strength <= 4) {
        halvings = 2;
        offset = 2 + (strength - 2) / 2.0;
    } else if (strength <= 9) {
        halvings = 3;
        offset = 2 + (strength - 4) * 3 / 5.0;
    } else {
        halvings = 4;
        offset = 3 + (strength - 9) * 5 / 6.0;
    }

    KWinBlur blur;
    // The variances of the passes add up: offset² × 4^i / 32 for the one that
    // makes picture i from the one before, offset² × 4^i / 3 for the way back.
    blur.radius = offset * std::sqrt(35.0 / 72.0 * (std::pow(4, halvings) - 1));
    if (kwin >= QVersionNumber(6, 6)) {
        blur.saturation = std::max(effect.readEntry("Saturation", 150), 0) / 100.0;
    }
    return blur;
}

} // namespace krema
