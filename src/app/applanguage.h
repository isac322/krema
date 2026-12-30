// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QString>

/// The language of Krema's texts: that of Plasma, or the one chosen in
/// Settings > About.
///
/// The choice never goes through the LANGUAGE variable, as KDE's own "Switch
/// Application Language" does: apps started from the dock would inherit it.
namespace krema::AppLanguage
{

struct Translation {
    QString code; ///< As in po/, "en_US" for the original texts.
    QString name; ///< In the language itself.
    QString level; ///< How well it is checked, see po/README.md.
};

/// Applies the stored choice. Call after setApplicationDomain() and before the
/// first text; needs no QApplication. A language that is not installed counts
/// as no choice.
void applyStored();

/// The language applyStored() chose, empty for that of Plasma.
[[nodiscard]] QString chosen();

/// The language the texts are in.
[[nodiscard]] QString current();

/// The translations that can be shown on this system, sorted by name. Only the
/// original with a "C" locale, in which gettext translates nothing.
[[nodiscard]] QList<Translation> available();

/// Puts the chosen language in front of the one that Kirigami loaded for its
/// own texts, which are translated by Qt and follow Plasma only. Does nothing
/// if the two are the same. Call when Kirigami is loaded, before its items are
/// created.
void applyToKirigami();

} // namespace krema::AppLanguage
