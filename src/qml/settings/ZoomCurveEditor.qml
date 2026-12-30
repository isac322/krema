// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import QtQuick.Shapes
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

// Editor of the custom zoom animation. One graph shows the icon growing, held
// and shrinking again: pull a foot of the hill to make that side longer, click
// or drag the knob on a flank (or pick a glyph below) to change its shape. On
// the top, while the icon is held, the pointer stops at its mark and the zoom
// arrives at the other one: pull them apart to let the zoom trail. The icons
// beside the graph play the result in the same time as the graph.
//
// Durations are settings milliseconds, easings ZoomAnimationProfile indices.
// The editor only reports changes; the owner stores them.
Item {
    id: editor

    /// Control points of the zoom curve in the sample.
    property list<int> zoomPoints: DockSettings.zoomCurve

    property int inDuration
    property int outDuration
    property int inEasing
    property int outEasing
    /// Time the zoom arrives after the pointer.
    property int followDelay
    /// Magnification the sample icon plays.
    property real zoomFactor: 1.6
    /// The result may play.
    property bool active: true

    signal inDurationPicked(int value)
    signal outDurationPicked(int value)
    signal inEasingPicked(int index)
    signal outEasingPicked(int index)
    signal followDelayPicked(int value)

    readonly property int maximumDuration: 1000
    readonly property int maximumFollowDelay: 1000
    readonly property var easingNames: [
        i18nc("@option easing curve", "Linear"),
        i18nc("@option easing curve", "Ease in"),
        i18nc("@option easing curve", "Ease out"),
        i18nc("@option easing curve", "Ease in and out"),
        i18nc("@option easing curve", "Gentle ease in and out")
    ]
    // Easings from the latest to the earliest halfway point: the order in
    // which dragging a knob to the left passes them.
    readonly property var _dragOrder: [1, 0, 4, 3, 2]

    function durationWords(ms) {
        return ms <= 0 ? i18nc("@label duration", "Immediately")
            : ms <= 140 ? i18nc("@label duration", "Quick")
            : ms <= 280 ? i18nc("@label duration", "Moderate")
            : ms <= 600 ? i18nc("@label duration", "Relaxed")
            : i18nc("@label duration", "Slow")
    }

    function followWords(ms) {
        return ms <= 0 ? i18nc("@label how far the zoom lags behind the pointer", "With the pointer")
            : ms <= 40 ? i18nc("@label how far the zoom lags behind the pointer", "Close behind")
            : ms <= 100 ? i18nc("@label how far the zoom lags behind the pointer", "Gliding behind")
            : ms <= 300 ? i18nc("@label how far the zoom lags behind the pointer", "Trailing")
            : i18nc("@label how far the zoom lags behind the pointer", "Far behind")
    }

    // The hold: the pointer moves on to the next icon and stops _pointerStop
    // into it, and the zoom arrives there followDelay later.
    readonly property int _pointerStop: 150
    readonly property int _pointerTravel: 120
    readonly property int _holdTime: Math.max(500, 2 * _pointerStop + followDelay)
    // The hold as drawn, in milliseconds on the scale of the flanks. It keeps
    // its width whatever the delay: _pointerLead up to the pointer's mark, then
    // the reach of the zoom's mark and some room behind it.
    readonly property int _holdRoom: 800
    readonly property int _pointerLead: 100
    readonly property int _followReach: 600
    // Where the zoom's mark is for a delay, from the pointer's mark. The short
    // delays, where 10 ms can be felt, get most of the way: 200 ms is past half.
    function _reachOf(ms) {
        return _followReach * Math.log(1 + ms / 40) / Math.log(1 + maximumFollowDelay / 40)
    }
    // Where the playhead is on the hold: on each mark at its moment.
    function _holdPlace(ms) {
        if (ms <= _pointerStop) {
            return _pointerLead * ms / _pointerStop
        }
        const behind = ms - _pointerStop
        if (behind <= followDelay) {
            return _pointerLead + _reachOf(behind)
        }
        const arrived = _pointerLead + _reachOf(followDelay)
        return arrived + (_holdRoom - arrived) * (behind - followDelay) / (_holdTime - _pointerStop - followDelay)
    }
    // Same scaling as ZoomAnimationProfile.effectiveGlideDuration.
    readonly property real _speed: Kirigami.Units.shortDuration / 100
    // Milliseconds into the hold. While the lag is pulled, the moment the
    // pointer stops: the distance still to go is the lag.
    readonly property real _heldTime: followHandle.pressed ? _pointerStop
        : _speed > 0 ? graph.held / _speed : 0

    function _travelled(duration) {
        const start = _pointerStop - _pointerTravel
        return graph.ease(4, Math.max(0, Math.min(1, (_heldTime - start) / duration)))
    }

    implicitWidth: Kirigami.Units.gridUnit * 30
    implicitHeight: content.implicitHeight

    // The zoom amount over time as a hill around a fixed hold, so a longer
    // side is a wider flank. Also the picture on the preset tiles.
    component Curve: Item {
        id: curve

        property int inDuration
        property int outDuration
        property int inEasing
        property int outEasing
        /// Milliseconds that fill the room on one side of the hold.
        property real span: 1000
        property real holdWidth: Kirigami.Units.gridUnit * 2
        property real sideMargin: 2
        property real topMargin: 2
        property real bottomMargin: 2
        /// Milliseconds the zoom is held.
        property int holdDuration: 450
        /// Where the playhead is on the hold, 0 to 1.
        property real holdPlace: _progressHold
        /// Loop the motion: moves the playhead and `amount`.
        property bool playing: false

        /// Zoom at the playhead: 0 at rest, 1 fully magnified.
        readonly property real amount: _progressOut > 0 ? 1 - outShape(_progressOut) : inShape(_progressIn)
        readonly property bool running: motion.running
        /// Milliseconds the zoom has been held.
        readonly property real held: _progressHold * holdDuration

        readonly property real pixelsPerMs: Math.max(0, (width - holdWidth) / 2 - sideMargin) / span
        readonly property real holdLeft: (width - holdWidth) / 2
        readonly property real holdRight: (width + holdWidth) / 2
        readonly property real inFoot: holdLeft - inDuration * pixelsPerMs
        readonly property real outFoot: holdRight + outDuration * pixelsPerMs
        readonly property real baseY: height - bottomMargin

        property real _progressIn: 0
        property real _progressHold: 0
        property real _progressOut: 0

        // A new easing morphs out of the previous one.
        property int _inFrom: 0
        property int _inLast: 0
        property real _inBlend: 1
        property int _outFrom: 0
        property int _outLast: 0
        property real _outBlend: 1

        function ease(index, t) {
            switch (index) {
            case 0: return t
            case 1: return t * t * t
            case 2: return 1 - Math.pow(1 - t, 3)
            case 4: return -(Math.cos(Math.PI * t) - 1) / 2
            default: return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2
            }
        }

        function inShape(t) {
            const value = ease(inEasing, t)
            return _inBlend < 1 ? ease(_inFrom, t) * (1 - _inBlend) + value * _inBlend : value
        }

        function outShape(t) {
            const value = ease(outEasing, t)
            return _outBlend < 1 ? ease(_outFrom, t) * (1 - _outBlend) + value * _outBlend : value
        }

        /// Where the easing passes half the zoom.
        function halfTime(index) {
            return index === 1 ? Math.cbrt(0.5) : index === 2 ? 1 - Math.cbrt(0.5) : 0.5
        }

        function yAt(amount) {
            return baseY - amount * (baseY - topMargin)
        }

        function replay() {
            if (motion.running) {
                motion.restart()
            }
        }

        readonly property var _hill: {
            const samples = 24
            const result = []
            for (let i = 0; i <= samples; ++i) {
                const t = i / samples
                result.push(Qt.point(inFoot + (holdLeft - inFoot) * t, yAt(inShape(t))))
            }
            for (let i = 0; i <= samples; ++i) {
                const t = i / samples
                result.push(Qt.point(holdRight + (outFoot - holdRight) * t, yAt(1 - outShape(t))))
            }
            return result
        }

        Component.onCompleted: {
            _inLast = inEasing
            _outLast = outEasing
        }
        onInEasingChanged: {
            _inFrom = _inLast
            _inLast = inEasing
            inMorph.restart()
            replay()
        }
        onOutEasingChanged: {
            _outFrom = _outLast
            _outLast = outEasing
            outMorph.restart()
            replay()
        }

        NumberAnimation {
            id: inMorph
            target: curve
            property: "_inBlend"
            from: 0
            to: 1
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            id: outMorph
            target: curve
            property: "_outBlend"
            from: 0
            to: 1
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }

        SequentialAnimation {
            id: motion

            // Same scaling as ZoomAnimationProfile.effectiveZoom*Duration.
            readonly property real speed: Kirigami.Units.shortDuration / 100

            running: curve.playing && Kirigami.Units.longDuration > 0
            loops: Animation.Infinite
            onRunningChanged: {
                if (!running) {
                    curve._progressOut = 0
                    curve._progressHold = 0
                    curve._progressIn = 0
                }
            }

            ScriptAction {
                script: {
                    curve._progressOut = 0
                    curve._progressHold = 0
                    curve._progressIn = 0
                }
            }
            PauseAnimation { duration: 250 }
            NumberAnimation {
                target: curve
                property: "_progressIn"
                to: 1
                duration: Math.round(curve.inDuration * motion.speed)
            }
            NumberAnimation {
                target: curve
                property: "_progressHold"
                to: 1
                duration: curve.holdDuration
            }
            NumberAnimation {
                target: curve
                property: "_progressOut"
                to: 1
                duration: Math.round(curve.outDuration * motion.speed)
            }
            PauseAnimation { duration: 600 }
        }

        Rectangle {
            y: Math.round(curve.baseY)
            width: parent.width
            height: 1
            color: Qt.alpha(Kirigami.Theme.textColor, 0.12)
        }

        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer

            ShapePath {
                strokeWidth: -1
                fillGradient: LinearGradient {
                    x1: 0
                    x2: 0
                    y1: curve.topMargin
                    y2: curve.baseY
                    GradientStop { position: 0; color: Qt.alpha(Kirigami.Theme.highlightColor, 0.28) }
                    GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.highlightColor, 0.04) }
                }
                PathPolyline { path: curve._hill }
            }
            ShapePath {
                strokeColor: Kirigami.Theme.highlightColor
                strokeWidth: 2
                fillColor: Qt.alpha(Kirigami.Theme.highlightColor, 0)
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathPolyline { path: curve._hill }
            }
        }

        Rectangle {
            visible: curve.running
            width: Kirigami.Units.smallSpacing * 2
            height: width
            radius: width / 2
            x: (curve._progressOut > 0 ? curve.holdRight + (curve.outFoot - curve.holdRight) * curve._progressOut
                : curve._progressHold > 0 ? curve.holdLeft + curve.holdWidth * curve.holdPlace
                : curve.inFoot + (curve.holdLeft - curve.inFoot) * curve._progressIn) - width / 2
            y: curve.yAt(curve.amount) - height / 2
            color: Kirigami.Theme.highlightColor
        }
    }

    // A row of icons, magnified by `amount` around `waveSlot`, and the pointer
    // at `pointerSlot`, both in icons. Also the picture on the preset tiles.
    component FollowSample: Item {
        id: sample
        property alias zoomPoints: sampleDock.zoomPoints

        property int count: 3
        property real zoomFactor: 1.6
        property real amount: 0
        /// The motion plays: the sample follows `amount` as it is.
        property bool running: false
        /// Shown still while magnified, `running` or not.
        property bool held: false
        property real pointerSlot: 0
        property real waveSlot: 0

        MiniDock {
            id: sampleDock

            edge: 1
            apps: SettingsWindow.previewApps.slice(0, sample.count).map(app => Object.assign({}, app, { state: "launcher" }))
            iconSize: 48
            iconSpacing: 6
            maxZoomFactor: sample.zoomFactor
            floating: false
            backgroundStyle: 1
            badges: false
            // The row grows most around its middle icon.
            readonly property real growthReal: {
                const grown = SettingsWindow.zoomLayout(count, 0, iconSize, iconSpacing, -1, 0, 0, restLengthReal,
                    maxZoomFactor, 0, zoomSpreadFactor, zoomShape, zoomShape === 3 ? zoomPoints : [], true,
                    middleIndex * (iconSize + iconSpacing) + iconSize / 2, -Infinity, Infinity)
                return grown.leadingGrowth + grown.trailingGrowth
            }
            unit: Math.min(sample.height / (iconSize * maxZoomFactor),
                sample.width / (count * (iconSize + iconSpacing) + growthReal))
            x: (sample.width - width) / 2
            y: sample.height - padPx - iconPx

            followsPointer: false
            playedSlot: sample.waveSlot
            // Zooms with the curve, and eases back when it stops.
            zoomAmount: sample.amount
            zoomInDuration: sample.held ? Kirigami.Units.shortDuration : 0
            zoomOutDuration: sample.running ? 0 : Kirigami.Units.shortDuration
        }

        PointerArrow {
            x: sampleDock.x + sampleDock.restStart + sampleDock.pitch * sample.pointerSlot + sampleDock.iconPx / 2
            y: sampleDock.y + sampleDock.padPx + sampleDock.iconPx * 0.4
            opacity: (sample.running || sample.held) && sample.amount > 0 ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }
        }
    }

    // The mouse pointer; its tip is the item's origin.
    component PointerArrow: Shape {
        width: 11
        height: 16
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: Kirigami.Theme.backgroundColor
            strokeWidth: 1.5
            joinStyle: ShapePath.RoundJoin
            fillColor: Kirigami.Theme.textColor
            PathSvg { path: "M 0 0 L 0 13 L 3.2 10.3 L 5.4 15.2 L 7.6 14.2 L 5.5 9.5 L 9.6 9.5 Z" }
        }
    }

    // Knob on a flank, always at half height and so clear of the foot's
    // handle. The glyph buttons are its accessible counterpart.
    component EasingKnob: Item {
        id: knob

        property int easing
        /// The flank from its left to its right end.
        property real from
        property real to
        property real halfTime: graph.halfTime(easing)
        signal picked(int index)

        Behavior on halfTime {
            NumberAnimation { duration: Kirigami.Units.longDuration; easing.type: Easing.OutCubic }
        }

        x: from + (to - from) * halfTime - width / 2
        y: graph.yAt(0.5) - height / 2
        width: Kirigami.Units.gridUnit * 1.75
        height: width

        Rectangle {
            anchors.centerIn: parent
            width: 12
            height: width
            radius: width / 2
            color: Kirigami.Theme.highlightColor
            border.width: 2
            border.color: Kirigami.Theme.backgroundColor
            scale: knobArea.pressed ? 1.4 : knobArea.containsMouse ? 1.25 : 1
            Behavior on scale {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }
        }

        MouseArea {
            id: knobArea

            property real startX: 0
            property int startSlot: 0
            property int startEasing: 0
            property bool dragged: false

            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.PointingHandCursor

            // Measured in the graph: the knob itself moves with the shape.
            function graphX(mouse) {
                return mapToItem(knob.parent, mouse.x, mouse.y).x
            }

            onPressed: mouse => {
                startX = graphX(mouse)
                startEasing = knob.easing
                startSlot = editor._dragOrder.indexOf(knob.easing)
                dragged = false
            }
            onPositionChanged: mouse => {
                if (!pressed) {
                    return
                }
                const moved = graphX(mouse) - startX
                if (!dragged && Math.abs(moved) < Application.styleHints.startDragDistance) {
                    return
                }
                dragged = true
                const slots = editor._dragOrder.length
                const slotWidth = Math.max(Kirigami.Units.gridUnit, (knob.to - knob.from) / slots)
                const steps = Math.round(-moved / slotWidth)
                const index = editor._dragOrder[Math.max(0, Math.min(slots - 1, startSlot + steps))]
                if (index !== knob.easing) {
                    knob.picked(index)
                }
            }
            onCanceled: {
                if (dragged && knob.easing !== startEasing) {
                    knob.picked(startEasing)
                }
            }
            onClicked: {
                if (!dragged) {
                    knob.picked((knob.easing + 1) % editor.easingNames.length)
                }
            }
        }
    }

    // One side's title and its five shapes: a single Tab stop, the arrow keys
    // choose.
    component EasingPicker: ColumnLayout {
        id: picker

        property string title
        property string settingName
        property int easing
        property bool rising: true
        signal picked(int index)

        spacing: Kirigami.Units.smallSpacing

        QQC2.Label {
            Layout.alignment: Qt.AlignHCenter
            text: picker.title
            font: Kirigami.Theme.smallFont
            color: Qt.alpha(Kirigami.Theme.textColor, enabled ? 0.7 : 0.5)
            Accessible.ignored: true
        }

        // A plain item takes the whole half; a nested layout would pass its
        // buttons' maximum width on and pack both groups to the left.
        Item {
            Layout.fillWidth: true
            implicitHeight: glyphRow.implicitHeight

            RowLayout {
                id: glyphRow

                readonly property real buttonWidth: Kirigami.Units.gridUnit * 3

                function choose(index) {
                    const count = glyphs.count
                    const button = glyphs.itemAt((index + count) % count)
                    button.pick()
                    button.forceActiveFocus(Qt.TabFocusReason)
                }

                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(parent.width - Kirigami.Units.gridUnit,
                    glyphs.count * buttonWidth + (glyphs.count - 1) * spacing)
                spacing: Kirigami.Units.smallSpacing

                Accessible.role: Accessible.Grouping
                Accessible.name: picker.settingName

                Keys.onPressed: event => {
                    const forward = LayoutMirroring.enabled ? -1 : 1
                    switch (event.key) {
                    case Qt.Key_Right:
                        choose(picker.easing + forward)
                        break
                    case Qt.Key_Left:
                        choose(picker.easing - forward)
                        break
                    case Qt.Key_Down:
                        choose(picker.easing + 1)
                        break
                    case Qt.Key_Up:
                        choose(picker.easing - 1)
                        break
                    case Qt.Key_Home:
                        choose(0)
                        break
                    case Qt.Key_End:
                        choose(glyphs.count - 1)
                        break
                    default:
                        return
                    }
                    event.accepted = true
                }

                Repeater {
                    id: glyphs
                    model: editor.easingNames

                    QQC2.AbstractButton {
                        id: glyphButton

                        required property string modelData
                        required property int index

                        function pick() {
                            checked = true
                            picker.picked(index)
                        }

                        text: modelData
                        checkable: true
                        autoExclusive: true
                        hoverEnabled: true
                        focusPolicy: picker.easing === index ? Qt.StrongFocus : Qt.ClickFocus
                        padding: 0
                        Layout.fillWidth: true
                        Layout.minimumWidth: Kirigami.Units.gridUnit * 1.25
                        Layout.preferredWidth: glyphRow.buttonWidth
                        Layout.maximumWidth: glyphRow.buttonWidth
                        implicitHeight: Kirigami.Units.gridUnit * 2.5

                        Accessible.role: Accessible.RadioButton
                        Accessible.name: text
                        Accessible.checkable: true
                        Accessible.checked: checked
                        Accessible.onPressAction: pick()
                        Accessible.onToggleAction: pick()

                        onClicked: picker.picked(index)
                        Keys.onReturnPressed: pick()
                        Keys.onEnterPressed: pick()

                        QQC2.ToolTip.visible: hovered || visualFocus
                        QQC2.ToolTip.text: text
                        QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay

                        // Re-applied after a click toggled the button.
                        Binding {
                            target: glyphButton
                            property: "checked"
                            value: picker.easing === glyphButton.index
                        }

                        background: Rectangle {
                            radius: Kirigami.Units.cornerRadius
                            color: glyphButton.checked ? Qt.alpha(Kirigami.Theme.highlightColor, 0.16)
                                : Qt.alpha(Kirigami.Theme.textColor, glyphButton.hovered ? 0.08 : 0)
                            border.width: glyphButton.visualFocus ? 2 : 0
                            border.color: Kirigami.Theme.focusColor
                            Behavior on color {
                                ColorAnimation { duration: Kirigami.Units.shortDuration }
                            }
                        }

                        contentItem: Item {
                            Shape {
                                id: glyph

                                anchors.centerIn: parent
                                width: Math.min(Kirigami.Units.gridUnit * 1.75, parent.width - Kirigami.Units.largeSpacing)
                                height: Kirigami.Units.gridUnit * 1.25
                                preferredRendererType: Shape.CurveRenderer

                                ShapePath {
                                    strokeColor: !glyphButton.enabled ? Qt.alpha(Kirigami.Theme.textColor, 0.5)
                                        : glyphButton.checked ? Kirigami.Theme.highlightColor
                                        : Qt.alpha(Kirigami.Theme.textColor, 0.7)
                                    strokeWidth: 2
                                    fillColor: Qt.alpha(Kirigami.Theme.highlightColor, 0)
                                    capStyle: ShapePath.RoundCap
                                    joinStyle: ShapePath.RoundJoin
                                    PathPolyline {
                                        path: {
                                            const samples = 12
                                            const result = []
                                            for (let i = 0; i <= samples; ++i) {
                                                const t = i / samples
                                                const amount = graph.ease(glyphButton.index, t)
                                                result.push(Qt.point(glyph.width * t, glyph.height * (picker.rising ? 1 - amount : amount)))
                                            }
                                            return result
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    RowLayout {
        id: content

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: Kirigami.Units.largeSpacing * 2

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Curve {
                id: graph

                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 7
                inDuration: editor.inDuration
                outDuration: editor.outDuration
                inEasing: editor.inEasing
                outEasing: editor.outEasing
                span: editor.maximumDuration
                holdWidth: editor._holdRoom * Math.max(0, width / 2 - sideMargin) / (span + editor._holdRoom / 2)
                holdPlace: editor._holdPlace(editor._heldTime) / editor._holdRoom
                holdDuration: Math.round(editor._holdTime * editor._speed)
                sideMargin: Kirigami.Units.gridUnit
                topMargin: Kirigami.Units.gridUnit
                bottomMargin: Kirigami.Units.gridUnit
                playing: editor.active && editor.enabled && editor.visible && !inFootHandle.pressed && !outFootHandle.pressed
                    && !followHandle.pressed

                EasingKnob {
                    from: graph.inFoot
                    to: graph.holdLeft
                    easing: editor.inEasing
                    onPicked: index => editor.inEasingPicked(index)
                }
                EasingKnob {
                    from: graph.holdRight
                    to: graph.outFoot
                    easing: editor.outEasing
                    onPicked: index => editor.outEasingPicked(index)
                }

                StageHandle {
                    id: inFootHandle
                    centerX: graph.inFoot
                    centerY: graph.baseY
                    settingName: i18n("Zoom-in duration")
                    exactKey: "zoomInDuration"
                    suffix: i18n("ms")
                    kind: StageHandle.Dot
                    value: editor.inDuration
                    minimumValue: 0
                    maximumValue: editor.maximumDuration
                    stepSize: 10
                    axis: Qt.vector2d(-1, 0)
                    pixelsPerUnit: graph.pixelsPerMs
                    valueText: editor.durationWords(editor.inDuration)
                    onMoved: value => editor.inDurationPicked(Math.round(value))
                }
                Item {
                    id: followMarks

                    readonly property real pointerX: graph.holdLeft + editor._pointerLead * graph.pixelsPerMs
                    readonly property real zoomX: pointerX + editor._reachOf(editor.followDelay) * graph.pixelsPerMs

                    anchors.fill: parent

                    Rectangle {
                        x: followMarks.pointerX
                        y: graph.topMargin
                        width: followMarks.zoomX - x
                        height: graph.baseY - y
                        gradient: Gradient {
                            GradientStop { position: 0; color: Qt.alpha(Kirigami.Theme.highlightColor, 0.35) }
                            GradientStop { position: 1; color: Qt.alpha(Kirigami.Theme.highlightColor, 0) }
                        }
                    }

                    // Hangs clear of the handle, which covers the line at 0.
                    PointerArrow {
                        x: followMarks.pointerX
                        y: graph.topMargin + Kirigami.Units.largeSpacing
                    }
                }

                StageHandle {
                    id: followHandle
                    centerX: followMarks.zoomX
                    centerY: graph.topMargin
                    settingName: i18n("Follow delay")
                    exactKey: "zoomFollowDelay"
                    suffix: i18n("ms")
                    kind: StageHandle.Dot
                    value: editor.followDelay
                    minimumValue: 0
                    maximumValue: editor.maximumFollowDelay
                    stepSize: 10
                    axis: Qt.vector2d(1, 0)
                    path: value => Qt.point(editor._reachOf(value) * graph.pixelsPerMs, 0)
                    valueText: editor.followWords(editor.followDelay)
                    // A drag that ends beside the pointer means on it.
                    onMoved: value => editor.followDelayPicked(pressed && value < 20 ? 0 : Math.round(value))
                }

                StageHandle {
                    id: outFootHandle
                    centerX: graph.outFoot
                    centerY: graph.baseY
                    settingName: i18n("Zoom-out duration")
                    exactKey: "zoomOutDuration"
                    suffix: i18n("ms")
                    kind: StageHandle.Dot
                    value: editor.outDuration
                    minimumValue: 0
                    maximumValue: editor.maximumDuration
                    stepSize: 10
                    axis: Qt.vector2d(1, 0)
                    pixelsPerUnit: graph.pixelsPerMs
                    valueText: editor.durationWords(editor.outDuration)
                    onMoved: value => editor.outDurationPicked(Math.round(value))
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Kirigami.Units.largeSpacing

                EasingPicker {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    title: i18nc("@label phase of the zoom animation, noun", "Growing")
                    settingName: i18n("Zoom-in easing")
                    easing: editor.inEasing
                    onPicked: index => editor.inEasingPicked(index)
                }
                EasingPicker {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    title: i18nc("@label phase of the zoom animation, noun", "Shrinking")
                    settingName: i18n("Zoom-out easing")
                    easing: editor.outEasing
                    rising: false
                    onPicked: index => editor.outEasingPicked(index)
                }
            }
        }

        FollowSample {
            zoomPoints: editor.zoomPoints
            Layout.preferredWidth: Math.min(Kirigami.Units.gridUnit * 10, editor.width * 0.22)
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            Layout.alignment: Qt.AlignVCenter
            count: 2
            zoomFactor: editor.zoomFactor
            amount: held ? 1 : graph.amount
            running: graph.running
            held: followHandle.pressed
            pointerSlot: editor._travelled(editor._pointerTravel)
            waveSlot: editor._travelled(editor._pointerTravel + editor.followDelay)
        }
    }
}
