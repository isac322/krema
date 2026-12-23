// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Templates as T
import org.kde.kirigami as Kirigami

// Vertical scroll bar that is only its handle: the desktop style's bar also
// draws a separator line along its whole length.
T.ScrollBar {
    id: bar

    readonly property bool needed: size > 0 && size < 1

    implicitWidth: contentItem.implicitWidth + leftPadding + rightPadding
    padding: 3
    minimumSize: height > 0 ? Math.min(1, Kirigami.Units.gridUnit * 2 / height) : 0
    interactive: needed && !Kirigami.Settings.hasTransientTouchInput

    contentItem: Rectangle {
        implicitWidth: 6
        radius: width / 2
        visible: bar.needed
        color: Qt.alpha(Kirigami.Theme.textColor, bar.pressed ? 0.5 : bar.hovered ? 0.4 : 0.25)

        Behavior on color {
            ColorAnimation { duration: Kirigami.Units.shortDuration }
        }
    }
}
