// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QString>

/// Starts Krema again in the same process, so that a systemd unit goes on
/// watching it.
namespace krema::Restart
{

/// Remembers how Krema was started. Call first in main(): Qt takes its options
/// out of @p argv, and Krema changes its environment.
void remember(int argc, char **argv);

/// Quits Krema and has main() start it again, with Settings open on
/// @p settingsPage.
void request(const QString &settingsPage);

[[nodiscard]] bool isRequested();

/// Replaces this process. Returns only if that failed.
void execute();

/// The page to open after a restart, empty after any other start. Asking
/// removes it from the environment, which launched apps inherit.
[[nodiscard]] QString takeSettingsPage();

} // namespace krema::Restart
