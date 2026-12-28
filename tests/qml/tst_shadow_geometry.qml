// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtTest
import "../../src/qml/shadowgeometry.js" as ShadowGeometry

Item {
    TestCase {
        name: "ShadowGeometry"

        function test_lowLightHeightIncludesPanelOverhang() {
            const margin = ShadowGeometry.projectedMargin(584, 50, 15, 0, -150, 100, 5)
            verify(margin >= 70, "margin was " + margin)
        }

        function test_extremeValidSettingsAreNotCapped() {
            const margin = ShadowGeometry.projectedMargin(584, 50, 50, 300, 300, 100, 20)
            verify(margin > 200, "margin was " + margin)
        }

        function test_highLightHeightRemainsFinite() {
            const margin = ShadowGeometry.projectedMargin(584, 50, 15, 0, -150, 2000, 5)
            verify(Number.isFinite(margin))
            verify(margin >= 25)
        }

        function test_theSceneGrowsInStepsAndHoldsTheIconsShadows() {
            const smallest = ShadowGeometry.projectedMargin(584, 80, 50, 300, 300, 100, 20)
            // Usual heights and lamps change nothing.
            compare(ShadowGeometry.steppedMargin(smallest, 0), smallest)
            compare(ShadowGeometry.steppedMargin(smallest, ShadowGeometry.projectedMargin(584, 80, 14, 0, -265, 270, 8.5)), smallest)
            // The panel at 50 and the icons 30 above it, under the lowest lamp.
            const needed = ShadowGeometry.projectedMargin(584, 80, 80, 300, 300, 100, 20)
            verify(needed > smallest)
            const margin = ShadowGeometry.steppedMargin(smallest, needed)
            verify(margin >= needed && margin < 2 * needed, "margin was " + margin)
            compare(ShadowGeometry.steppedMargin(smallest, needed - 1), margin)
        }
    }
}
