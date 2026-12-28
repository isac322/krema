// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "liquidglass.h"

// Part of the interface ID that KWin compares with its own.
#undef KWIN_PLUGIN_VERSION_STRING
#define KWIN_PLUGIN_VERSION_STRING KREMA_KWIN_RELEASE

namespace krema
{

KWIN_EFFECT_FACTORY_SUPPORTED(LiquidGlassEffect, "metadata.json", return LiquidGlassEffect::supported();)

} // namespace krema

#include "main.moc"
