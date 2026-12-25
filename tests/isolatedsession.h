// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include <errno.h> // program_invocation_short_name

namespace krema::test
{

/// Ends the process unless it runs in the private session of run-with-kwin.sh.
///
/// These tests move windows, press keys and restart services: on the user's
/// bus or compositor they would act on the running desktop. Call this first in
/// main(), before helper modes and before anything of Qt can connect.
inline void requireIsolatedSession()
{
    const auto env = [](const char *name) -> std::string_view {
        const char *value = std::getenv(name);
        return value ? value : "";
    };
    // Exactly what run-with-kwin.sh set up in its scratch directory.
    const std::string scratch(env("KREMA_TEST_SESSION"));
    if (!scratch.empty() && env("DBUS_SESSION_BUS_ADDRESS") == "unix:path=" + scratch + "/bus" && env("XDG_RUNTIME_DIR") == scratch + "/runtime"
        && env("WAYLAND_DISPLAY") == "krema-test" && env("WAYLAND_SOCKET").empty() && env("DISPLAY").empty()) {
        return;
    }
    std::fprintf(stderr,
                 "Refusing to run outside the private test session: this test could act on your desktop.\n"
                 "Run it with: ctest --test-dir <build directory> --output-on-failure -R %s\n",
                 program_invocation_short_name);
    std::_Exit(2);
}

} // namespace krema::test
