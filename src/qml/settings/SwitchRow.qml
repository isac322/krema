// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2

// SettingRow with a switch; a click anywhere on the row toggles it.
// `checked` is only ever set by its user: toggled(checked) carries the
// requested state.
SettingRow {
    id: row

    property bool checked: false

    signal toggled(bool checked)

    clickable: true
    onClicked: row.toggled(!row.checked)

    QQC2.Switch {
        id: control

        checked: row.checked
        Accessible.role: Accessible.CheckBox
        Accessible.name: row.text
        Accessible.description: row.description

        onToggled: {
            const requested = control.checked
            // The control follows the setting, not its own click.
            control.checked = Qt.binding(() => row.checked)
            row.toggled(requested)
        }
    }
}
