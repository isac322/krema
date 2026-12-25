// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QQuickImageProvider>

namespace krema
{

class TaskIconProvider;

/**
 * Soft black shadow of an icon, as a picture of a fixed small size: the icon
 * and krema::iconShadowMargin around it. Takes the same names as
 * TaskIconProvider.
 *
 * Used in QML by IconShadow.qml:
 *   Image { source: "image://iconshadow/" + iconName + "?v=" + cacheVersion }
 */
class IconShadowProvider : public QQuickImageProvider
{
public:
    /// @p icons must live in the same engine.
    explicit IconShadowProvider(TaskIconProvider *icons);

    QQuickTextureFactory *requestTexture(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    TaskIconProvider *m_icons;
};

} // namespace krema
