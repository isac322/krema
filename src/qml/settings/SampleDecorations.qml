// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import ".."

// The decorations of an app with something to say about everything, around a
// picture of its icon that is `cell` pixels wide and fills the parent.
DecorationLayer {
    id: sample

    property real cell: 64
    /// Kind to draw alone, or -1 for all.
    property int only: -1
    /// The app calls for attention instead of having unread notifications.
    property bool urgentOnly: false

    function wants(kind) {
        return only < 0 || only === kind
    }

    edge: 1
    iconSize: 48
    spacing: 8
    windows: wants(Decoration.Windows) ? 3 : 0
    active: true
    badgeCount: wants(Decoration.Badge) && !urgentOnly ? 8 : 0
    urgent: wants(Decoration.Badge) && urgentOnly
    statusIcon: wants(Decoration.Status) ? "mail-unread" : ""
    statusUrgent: true
    progressVisible: wants(Decoration.Progress)
    progress: 60
    audio: wants(Decoration.Audio) ? 1 : 0

    width: iconSize
    height: iconSize + indicatorSpace
    transformOrigin: Item.TopLeft
    detail: Math.max(1, scale)
    scale: cell / iconSize
}
