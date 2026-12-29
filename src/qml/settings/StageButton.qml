// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

// Icon button of a StagePill. What it acts on keeps the focus; it has keys for
// the same.
QQC2.ToolButton {
    display: QQC2.AbstractButton.IconOnly
    focusPolicy: Qt.NoFocus
    implicitWidth: Kirigami.Units.gridUnit * 1.5
    implicitHeight: implicitWidth
    QQC2.ToolTip.text: text
    QQC2.ToolTip.visible: hovered
    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
}
