// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "processinfo.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

/// Which application a media player or an audio stream belongs to.
namespace krema::media
{

/// An application's windows in the dock.
struct WindowItem {
    QString app; ///< desktop entry name
    QList<int> pids; ///< processes owning the windows
    QStringList titles;
};

/// Where media comes from. Holds nothing that the player says about itself.
struct Source {
    process::Facts process;
    QString knownApp; ///< application its process had windows of before
    /// Track title. Only ever chooses between windows of the source's process.
    QString title;
    bool needsWindow = false; ///< a helper that is no application itself
};

struct Owner {
    int item = -1; ///< index of the window item
    /// Without a window: desktop entry name. Compare it exactly: names of
    /// sandboxes can differ in case only.
    QString app;
    [[nodiscard]] bool isValid() const
    {
        return item >= 0 || !app.isEmpty();
    }
    bool operator==(const Owner &) const = default;
};

/// Questions about this system, replaceable in tests.
struct Lookup {
    /// The first of these desktop entry names that is an application of its own
    /// (installed, not a terminal, which runs other programs), or "".
    std::function<QString(const QStringList &)> appNamed;
    std::function<bool(const process::Process &)> isRunning = process::isRunning;
};

/**
 * The owner of @p source, or none. Controls on the wrong application are worse
 * than none, so anything ambiguous has no owner. In this order:
 *
 * 1. The application of its sandbox.
 * 2. The item with a window of its process, else of the nearest parent process
 *    in the same application unit. @p owners names processes without windows
 *    whose owner is known already. Of several items sharing the process (a
 *    browser and its web apps), the one titled after the track.
 * 3. The application its process had windows of before.
 * 4. The application its systemd unit is named after.
 */
[[nodiscard]] Owner ownerOf(const QList<WindowItem> &items, const Source &source, const Lookup &lookup, const QHash<process::Process, Owner> &owners = {});

/// A process ID in the only spelling the audio servers use, 0 for anything else.
[[nodiscard]] int pidOf(const QVariant &value);

/// Whether pipewire-pulse marked the audio client with these properties as one
/// that it does not trust. A client cannot take the mark off again.
[[nodiscard]] bool isMarked(const QVariantMap &client);

/**
 * Whether the marks that pipewire-pulse, process @p server, puts on its clients
 * say what it wrote. Before 1.6.12 a client could overwrite them.
 *
 * Every connection of the server states the server's version. A client can
 * overwrite that, too, so one without a mark must state it as well, which Krema's
 * own connection does. Without one, or when any states an older version, the
 * answer is no.
 */
[[nodiscard]] bool marksAreGenuine(int server, const QList<QVariantMap> &clients);

} // namespace krema::media
