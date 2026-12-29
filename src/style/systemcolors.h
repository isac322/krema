// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KConfigWatcher>

#include <QColor>
#include <QObject>

namespace krema
{

/// System colors the panel is drawn with, for the dock and its previews.
///
/// A palette change event alone is not enough to refresh them: with
/// `plasma-apply-colorscheme --accent-color` it arrives before kdeglobals is
/// written, so the old color would be read again and kept.
class SystemColors : public QObject
{
    Q_OBJECT

public:
    static SystemColors *instance();

    /// Header background of the color scheme.
    [[nodiscard]] static QColor header();
    /// Selection background, which follows the accent color.
    [[nodiscard]] static QColor accent();
    /// Tint of the Acrylic material of Windows 11, light or dark after the color
    /// scheme (docs/kde/kwindow-effects.md).
    [[nodiscard]] static QColor acrylic();
    /// Whether windows have a light background in the color scheme.
    [[nodiscard]] static bool isLight();

Q_SIGNALS:
    void changed();

private:
    explicit SystemColors(QObject *parent);

    KConfigWatcher::Ptr m_watcher;
};

} // namespace krema
