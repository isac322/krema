// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

#include <errno.h> // program_invocation_short_name

namespace krema::test
{

/// Ends the process unless it runs in the private session of run-with-kwin.sh.
///
/// These tests move windows, press keys and write kremarc: outside it they
/// would act on the running desktop and the user's settings. Call this first
/// in main(), before helper modes and before anything of Qt can connect.
///
/// isolated-session.sh is the same check for shell scripts.
inline void requireIsolatedSession()
{
    const auto env = [](const char *name) -> std::string {
        const char *value = std::getenv(name);
        return value ? value : "";
    };
    // Exactly what run-with-kwin.sh set up in its scratch directory.
    const std::string scratch = env("KREMA_TEST_SESSION");
    const std::pair<const char *, std::string> expected[] = {
        {"DBUS_SESSION_BUS_ADDRESS", "unix:path=" + scratch + "/bus"},
        {"WAYLAND_DISPLAY", "krema-test"},
        {"WAYLAND_SOCKET", ""},
        {"DISPLAY", ""},
        {"XDG_RUNTIME_DIR", scratch + "/runtime"},
        {"XDG_CONFIG_HOME", scratch + "/config"},
        {"XDG_DATA_HOME", scratch + "/data"},
        {"XDG_CACHE_HOME", scratch + "/cache"},
        {"XDG_STATE_HOME", scratch + "/state"},
    };
    const char *wrong = scratch.empty() ? "KREMA_TEST_SESSION" : nullptr;
    for (const auto &[name, value] : expected) {
        if (!wrong && env(name) != value) {
            wrong = name;
        }
    }
    if (!wrong) {
        return;
    }
    std::fprintf(stderr,
                 "Refusing to run outside the private test session (%s): this test could act on your desktop.\n"
                 "Run it with: ctest --test-dir <build directory> --output-on-failure -R %s\n",
                 wrong,
                 program_invocation_short_name);
    std::_Exit(2);
}

/// The same for helpers of the E2E suite that write settings: ends the process
/// unless it runs in the session tests/appium/entrypoint.sh started, with the
/// config directory its caller prepared for it.
inline void requireE2eSession()
{
    const auto env = [](const char *name) -> std::string {
        const char *value = std::getenv(name);
        return value ? value : "";
    };
    const std::string runtime = env("XDG_RUNTIME_DIR");
    const std::string display = env("WAYLAND_DISPLAY");
    const std::string bus = env("DBUS_SESSION_BUS_ADDRESS");
    const std::string config = env("XDG_CONFIG_HOME");
    if (!runtime.empty() && !display.empty() && !bus.empty() && !config.empty() && env("KREMA_E2E_SESSION") == runtime + ' ' + display + ' ' + bus
        && env("KREMA_E2E_CONFIG_HOME") == config && env("WAYLAND_SOCKET").empty()) {
        return;
    }
    std::fprintf(stderr,
                 "Refusing to run outside the private E2E session: %s would change your settings.\n"
                 "tests/notification/record-visual-evidence.sh runs it.\n",
                 program_invocation_short_name);
    std::_Exit(2);
}

} // namespace krema::test
