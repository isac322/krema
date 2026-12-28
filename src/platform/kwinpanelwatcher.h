// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "kwinscript.h"

#include <QDBusContext>
#include <QHash>
#include <QList>
#include <QObject>
#include <QRect>
#include <QString>

#include <memory>
#include <optional>

class QDBusServiceWatcher;

namespace krema
{

/**
 * Reports where the compositor placed panels, per output.
 *
 * Wayland gives clients no way to read other surfaces' geometry, and the
 * work area (QScreen::availableGeometry, KX11Extras::workArea) is X11-only.
 * KWin's scripting API sees every layer-shell surface, so this runs a script
 * inside KWin (see KWinScript) that reports, for each output, the frame
 * of Krema's probe surface (see WaylandDockPlatform) and of every other
 * visible dock-type surface, whenever one of them is added, removed, shown,
 * hidden or moves.
 * KWin re-places the probe whenever a panel's reserved space changes, so
 * those changes are reported too. The script is reloaded when KWin restarts.
 *
 * One instance serves the whole process; docks share it through acquire().
 */
class KWinPanelWatcher : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.bhyoo.krema.PanelWatcher")

public:
    struct OutputPanels {
        QRect geometry;
        /// What the reservations of all surfaces leave of the output.
        QRect free;
        /// Frame of Krema's probe surface on this output; null when absent.
        QRect anchor;
        /// Frames of the other visible processes' dock-type surfaces on this
        /// output. A frame can include transparent floating padding because
        /// KWin exposes no supported painted-surface mask API.
        QList<QRect> panels;
        /// Frame of Krema's dock surface on this output; null when absent.
        QRect dock;
    };

    /// Shared instance, created on first use and destroyed with its last user.
    [[nodiscard]] static std::shared_ptr<KWinPanelWatcher> acquire();
    /// Hold the shared instance for the rest of the process, also while no dock
    /// exists. KWin names scripts by their count: after an unloaded one, the
    /// next script of another program can get a name in use and never start.
    static void keepUntilQuit();

    ~KWinPanelWatcher() override;

    /// False once KWin is gone, refused the script or lacks the scripting API;
    /// true again with the first report of a restarted KWin.
    [[nodiscard]] bool isAvailable() const;

    /// Last report for @p outputName; empty when it has not been reported.
    [[nodiscard]] OutputPanels output(const QString &outputName) const;

    /// Follows the pointer too, as long as any returned token exists. Else the
    /// script leaves the pointer alone: KWin would run it for every movement.
    [[nodiscard]] std::shared_ptr<void> trackCursor();

    /// Last reported cursor position in the coordinates of OutputPanels::geometry;
    /// nullopt before the first report and while nobody holds a trackCursor()
    /// token. The pointer may have moved since, but
    /// only within the same edge strips (kEdgeTriggerThickness along the edges
    /// of each reported output) or outside all of them.
    [[nodiscard]] std::optional<QPoint> cursorPos() const;

    /// Called from a cursorMoved() handler with the pointer off the strips:
    /// report again once it leaves @p rect.
    void reportLeaving(const QRect &rect);

public Q_SLOTS:
    /// Called by the KWin script over D-Bus with a JSON object keyed by output
    /// name: {"geometry": [x,y,w,h], "free": [x,y,w,h], "anchor": [x,y,w,h] | null,
    /// "dock": [x,y,w,h] | null, "panels": [[x,y,w,h], ...]}. Panels are visible
    /// frames; the probe-derived exclusive-zone depth may still be zero while
    /// panels is non-empty.
    /// A report with anything malformed or out of range is dropped whole.
    /// The cursor position comes along because the pointer can be in another
    /// edge strip of the new geometry without having moved.
    Q_SCRIPTABLE void updatePanels(const QString &json, int cursorX, int cursorY);
    /// Called by the KWin script when the pointer enters or leaves an edge strip,
    /// after every panel report (which can move the rectangle below), or when it
    /// leaves the rectangle this returned as "[x,y,w,h]" (see reportLeaving();
    /// empty for none).
    Q_SCRIPTABLE QString notifyCursorMoved(int x, int y);

Q_SIGNALS:
    void panelsChanged();
    void availableChanged();
    void cursorMoved();

private:
    KWinPanelWatcher();

    /// Asks who owns org.kde.KWin now and starts over when that changed.
    void queryOwner();
    void load();
    /// Replaces the script if it follows the pointer for nobody, or not at all.
    void updateTracking();
    void setAvailable(bool available);
    /// Any process on the session bus can call the slots above. Replies with
    /// an error and returns true unless the caller is KWin (or in-process).
    [[nodiscard]] bool refuseForeignCall() const;

    bool m_registered = false;
    KWinScript m_script;
    std::unique_ptr<QDBusServiceWatcher> m_kwinWatcher;
    QString m_kwinOwner; // unique bus name behind org.kde.KWin
    bool m_ownerConfirmed = true; // false from its loss until the bus has answered
    quint64 m_ownerQuery = 0;
    bool m_available = true;
    std::weak_ptr<void> m_tracking; // held by those that follow the pointer
    bool m_scriptTracks = false; // the script was loaded to follow it
    std::optional<QPoint> m_cursorPos;
    QRect m_leaveRect;
    QHash<QString, OutputPanels> m_outputs;
};

} // namespace krema
