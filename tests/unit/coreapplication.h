// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QCoreApplication>

#include <memory>

/// For what needs an event dispatcher, such as SettingsHistory. Null if there is one.
inline std::unique_ptr<QCoreApplication> createCoreApplicationIfNeeded()
{
    if (QCoreApplication::instance()) {
        return nullptr;
    }

    static int argc = 1;
    static char name[] = "krema-unit-tests";
    static char *argv[] = {name, nullptr};
    return std::make_unique<QCoreApplication>(argc, argv);
}
