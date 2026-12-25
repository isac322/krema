// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/// An app's icon in a preview as the dock draws it, with its shadow if on.
Item {
    id: sample

    property alias source: iconImage.source
    property alias fallback: iconImage.fallback
    property alias roundToIconSize: iconImage.roundToIconSize
    /// The icon without its shadow.
    readonly property alias icon: iconImage
    property bool shadowed: DockSettings.iconShadowEnabled

    Accessible.ignored: true

    Loader {
        active: sample.shadowed
        anchors.centerIn: parent
        sourceComponent: SampleShadow { sampleIcon: iconImage }
    }

    Kirigami.Icon {
        id: iconImage
        anchors.fill: parent
    }
}
