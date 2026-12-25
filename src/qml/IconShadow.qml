// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Effects

/**
 * Soft shadow under an icon, as a layer effect: it follows the icon's zoom,
 * opacity and animations. The dock and the Settings previews share it.
 */
MultiEffect {
    /// Size the icon is drawn at; the shadow falls in proportion to it.
    property real iconSize: 48

    shadowEnabled: true
    shadowColor: "black"
    shadowOpacity: 0.9
    shadowBlur: 0.5
    blurMax: 28
    shadowVerticalOffset: iconSize * 0.06
}
