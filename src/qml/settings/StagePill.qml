// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami

// Ground of a label or of buttons that lie on a stage.
Rectangle {
    radius: height / 2
    color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.9)
    border.width: 1
    border.color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
}
