// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "systemcolors.h"

#include <KColorScheme>
#include <KSharedConfig>

#include <QCoreApplication>

namespace krema
{

SystemColors::SystemColors(QObject *parent)
    : QObject(parent)
    , m_watcher(KConfigWatcher::create(KSharedConfig::openConfig(QStringLiteral("kdeglobals"))))
{
    // Emitted once the change is on disk.
    connect(m_watcher.data(), &KConfigWatcher::configChanged, this, [this] {
        // KColorScheme reads kdeglobals through the application's own config.
        KSharedConfig::openConfig()->reparseConfiguration();
        Q_EMIT changed();
    });
}

SystemColors *SystemColors::instance()
{
    static auto *colors = new SystemColors(QCoreApplication::instance());
    return colors;
}

QColor SystemColors::header()
{
    return KColorScheme(QPalette::Normal, KColorScheme::Header).background(KColorScheme::NormalBackground).color();
}

QColor SystemColors::accent()
{
    return KColorScheme(QPalette::Normal, KColorScheme::Selection).background(KColorScheme::NormalBackground).color();
}

QColor SystemColors::acrylic()
{
    return isLight() ? QColor(0xfc, 0xfc, 0xfc) : QColor(0x2c, 0x2c, 0x2c);
}

bool SystemColors::isLight()
{
    return KColorScheme(QPalette::Normal, KColorScheme::Window).background(KColorScheme::NormalBackground).color().lightnessF() > 0.5;
}

} // namespace krema
