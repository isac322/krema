// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

// A delay as a moment on a line: something happens at the start node, the
// answer follows where the marker is. The scale is a square root, so short
// delays have room.
//
// play(), also behind the play button, runs a playhead to the marker in real
// time while the page acts the delay out: playStarted(), then reached() at
// the marker, or playStopped() when it was stopped before. A page whose own
// stage is already waiting for the delay calls follow() instead, which only
// moves the playhead.
//
//     Timeline {
//         startLabel: i18n("Pointer reaches the edge"); startIcon: "input-mouse"
//         endLabel: i18n("Dock appears")
//         settingName: i18n("Show delay"); exactKey: "showDelay"
//         value: DockSettings.showDelay; from: 0; to: 2000; stepSize: 50
//         onMoved: (value) => DockSettings.showDelay = value
//     }
FocusScope {
    id: root

    property string settingName
    property string startLabel
    property string startIcon
    property string endLabel
    property real value: 0
    property real from: 0
    property real to: 2000
    property real stepSize: 50
    /// The value 0 means "never on its own" and sits at the far right.
    property bool infiniteAtZero: false
    property string infiniteText: i18nc("@label moment on a timeline", "Until I look")
    /// Real milliseconds per value unit (1000 for seconds) and its name.
    property real millisecondsPerUnit: 1
    property string suffix: i18nc("@label milliseconds", "ms")
    property string exactText: infinite ? infiniteText
        : i18nc("@label number and unit", "%1 %2", control.numberText(value), suffix)
    property string exactKey
    property var words: value => defaultWords(value)
    /// Shows the play button.
    property bool playable: true
    /// Milliseconds between playStarted() and the start of the playhead, for
    /// a page that first moves something into place.
    property int leadIn: 0

    readonly property bool infinite: _isInfinite(value)
    readonly property bool pressed: control.dragging
    readonly property bool hovered: control.pointerOver
    readonly property bool active: pressed || hovered || activeFocus
    /// Between play() and its end. At the infinite stop, until stop().
    readonly property alias playing: playState.playing

    signal moved(real value)
    /// play() began: show the state before the delay.
    signal playStarted()
    /// play() was stopped before it reached the marker.
    signal playStopped()
    /// play() arrived at the marker. Never at the infinite stop.
    signal reached()

    QtObject {
        id: playState
        property bool playing: false
    }

    function defaultWords(v) {
        const ms = v * millisecondsPerUnit
        return ms <= 0 ? i18nc("@label duration", "Immediately")
            : ms <= 250 ? i18nc("@label duration", "Quick")
            : ms <= 800 ? i18nc("@label duration", "Relaxed")
            : i18nc("@label duration", "Slow")
    }

    /// `words` for how long something lasts, up to a minute.
    function lastingWords(v) {
        const ms = v * millisecondsPerUnit
        return ms <= 5000 ? i18nc("@label duration", "A moment")
            : ms <= 25000 ? i18nc("@label duration", "A while")
            : i18nc("@label duration", "A long while")
    }

    /// Plays the delay, or stops it while it is playing.
    function play() {
        if (playing) {
            stop()
            return
        }
        playAnimation.stop()
        playState.playing = true
        playStarted()
        // The page may have stopped it right away.
        if (playing) {
            if (leadIn > 0) {
                leadInTimer.restart()
            } else {
                _run()
            }
        }
    }

    Timer {
        id: leadInTimer
        interval: root.leadIn
        onTriggered: root._run()
    }

    /// Moves the playhead from the start for a delay that is running on the
    /// stage. Without signals, and without effect during play().
    function follow() {
        if (!playing) {
            playAnimation.stop()
            _run()
        }
    }

    /// Ends play() or follow() at once.
    function stop() {
        leadInTimer.stop()
        playAnimation.stop()
        _elapsed = 0
        playButton.started = false
        if (playing) {
            playState.playing = false
            playStopped()
        }
    }

    onValueChanged: stop()
    onEnabledChanged: if (!enabled) stop()
    onVisibleChanged: if (!visible) stop()

    function _run() {
        const end = infinite ? to : value
        const duration = Math.round(end * millisecondsPerUnit)
        if (duration <= 0) {
            _arrive()
            return
        }
        playAnimation.to = end
        playAnimation.duration = duration
        playAnimation.start()
    }

    function _arrive() {
        if (infinite && playing) {
            // The playhead rests at the end until stop().
            return
        }
        _elapsed = 0
        playButton.started = false
        if (!infinite) {
            pulseAnimation.restart()
        }
        if (playing) {
            playState.playing = false
            reached()
        }
    }

    // --- Scale: positions are 0..1 along the line ---

    readonly property real _finiteEnd: infiniteAtZero ? 0.86 : 1
    readonly property real _step: stepSize > 0 ? stepSize : (to - from) / 100

    function _isInfinite(v) {
        return infiniteAtZero && v <= from
    }

    function _finitePosition(v) {
        return to > from ? Math.sqrt(Math.max(0, Math.min(1, (v - from) / (to - from)))) * _finiteEnd : 0
    }

    function _positionOf(v) {
        return _isInfinite(v) ? 1 : _finitePosition(v)
    }

    function _valueAt(position) {
        if (infiniteAtZero && position > (1 + _finiteEnd) / 2) {
            return from
        }
        const p = Math.max(0, Math.min(1, position / _finiteEnd))
        const v = from + p * p * (to - from)
        return infiniteAtZero ? Math.max(from + _step, v) : v
    }

    // Steps follow the line, so the infinite stop comes after `to`.
    function _stepFrom(v, steps) {
        if (!infiniteAtZero) {
            return v + steps * _step
        }
        if (_isInfinite(v)) {
            return steps > 0 ? from : Math.max(from + _step, to + (steps + 1) * _step)
        }
        if (steps > 0 && v >= to - 1e-9) {
            return from
        }
        return Math.max(from + _step, Math.min(to, v + steps * _step))
    }

    property real _elapsed: 0

    NumberAnimation {
        id: playAnimation
        target: root
        property: "_elapsed"
        from: 0
        onFinished: root._arrive()
    }

    // The line's direction is time.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true

    implicitWidth: Kirigami.Units.gridUnit * 20
    implicitHeight: startText.y + startText.implicitHeight
    Layout.fillWidth: true

    // What happens at the marker, and when in words.
    Item {
        id: endText
        width: Math.min(root.width, Math.max(endLabelText.implicitWidth, wordText.implicitWidth))
        height: endLabelText.implicitHeight + wordText.implicitHeight
        x: Math.max(0, Math.min(root.width - width, control.x + control.markerX - width / 2))

        QQC2.Label {
            id: endLabelText
            width: parent.width
            text: root.endLabel
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            color: control.textColor
            Accessible.ignored: true
        }
        QQC2.Label {
            id: wordText
            anchors.top: endLabelText.bottom
            width: parent.width
            text: control.exactValuesShown ? root.exactText : control.valueText
            elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
            font.pointSize: Kirigami.Theme.smallFont.pointSize
            font.features: ({ "tnum": 1 })
            color: root.active ? control.accentColor : control.secondaryTextColor
            Accessible.ignored: true
        }
    }

    ValueControl {
        id: control

        readonly property real lineStart: 28 + 12
        readonly property real lineEnd: Math.max(lineStart + 1, width - 14)
        readonly property real lineLength: lineEnd - lineStart

        // While dragging the marker stays under the pointer and the value
        // snaps; on release the marker settles on the value. Two flags,
        // because the settling Behavior must be on before the target changes.
        property bool followPointer: false
        property bool atPointer: false
        property real pointerPosition: 0
        property real markerPosition: atPointer ? pointerPosition : root._positionOf(root.value)
        Behavior on markerPosition {
            enabled: !control.followPointer
            NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
        }
        readonly property real markerX: lineStart + markerPosition * lineLength

        onDraggingChanged: {
            if (dragging) {
                followPointer = true
                atPointer = true
            } else {
                followPointer = false
                atPointer = false
            }
        }

        anchors.top: endText.bottom
        width: root.width - (playButton.visible ? playButton.width + Kirigami.Units.smallSpacing : 0)
        height: 36
        settingName: root.settingName
        currentValue: root.value
        minimumValue: root.from
        maximumValue: root.to
        stepSize: root.stepSize
        stepFrom: root._stepFrom
        homeValue: root.infiniteAtZero ? root.from + root._step : root.from
        endValue: root.infiniteAtZero ? root.from : root.to
        valueText: root.infinite ? root.infiniteText : root.words(root.value)
        exactText: root.exactText
        exactKey: root.exactKey
        onRequested: value => root.moved(value)

        // Line and ticks.
        Rectangle {
            x: 28
            anchors.verticalCenter: parent.verticalCenter
            width: control.lineEnd - x
            height: 2
            radius: 1
            color: Qt.alpha(control.textColor, 0.2)
        }
        Repeater {
            // Quarters of the time range, not of the line.
            model: 5
            Rectangle {
                required property int index
                x: Math.round(control.lineStart + root._finitePosition(root.from + (root.to - root.from) * index / 4) * control.lineLength)
                y: control.height / 2 - height / 2
                width: 1
                height: 9
                color: Qt.alpha(control.textColor, 0.25)
            }
        }

        // The delay.
        Rectangle {
            x: 28
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, control.markerX - x)
            height: 4
            radius: 2
            color: control.accentColor
            opacity: played.visible ? 0.35 : 1
        }
        Rectangle {
            id: played
            readonly property real position: root.infinite
                ? root._elapsed / Math.max(1e-6, root.to)
                : root._finitePosition(root._elapsed)
            x: 28
            anchors.verticalCenter: parent.verticalCenter
            visible: root.playing || playAnimation.running
            width: control.lineStart + position * control.lineLength - x
            height: 4
            radius: 2
            color: Kirigami.Theme.highlightColor

            Rectangle {
                x: parent.width - width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: 10
                height: 10
                radius: 5
                color: Kirigami.Theme.highlightColor
                border.width: 2
                border.color: Kirigami.Theme.backgroundColor
            }
        }

        // Start node.
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 28
            height: 28
            radius: 14
            color: Kirigami.Theme.alternateBackgroundColor
            border.width: 1
            border.color: Qt.alpha(control.textColor, 0.2)

            Kirigami.Icon {
                id: startNodeIcon
                anchors.centerIn: parent
                width: Kirigami.Units.iconSizes.small
                height: width
                // Not hidden while unresolved: an invisible icon never loads.
                visible: root.startIcon.length > 0
                source: root.startIcon
                fallback: ""
            }

            // Without an icon, or with one the icon theme does not have.
            Rectangle {
                anchors.centerIn: parent
                visible: root.startIcon.length === 0 || !startNodeIcon.valid
                width: 8
                height: 8
                radius: 4
                color: control.secondaryTextColor
            }
        }

        // Infinite stop.
        Rectangle {
            x: control.lineEnd - width / 2
            anchors.verticalCenter: parent.verticalCenter
            visible: root.infiniteAtZero
            width: 24
            height: 24
            radius: 12
            color: Kirigami.Theme.backgroundColor
            border.width: 1
            border.color: Qt.alpha(control.textColor, 0.25)

            QQC2.Label {
                anchors.centerIn: parent
                text: "∞"
                color: control.secondaryTextColor
                Accessible.ignored: true
            }
        }

        // Pulse of the marker when the playhead arrives.
        Rectangle {
            id: pulse
            x: control.markerX - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: 20
            height: 20
            radius: 10
            color: Kirigami.Theme.highlightColor
            opacity: 0
            visible: opacity > 0

            ParallelAnimation {
                id: pulseAnimation
                NumberAnimation {
                    target: pulse
                    property: "scale"
                    from: 1
                    to: 2.2
                    duration: Kirigami.Units.longDuration * 2
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: pulse
                    property: "opacity"
                    from: 0.5
                    to: 0
                    duration: Kirigami.Units.longDuration * 2
                    easing.type: Easing.OutCubic
                }
            }
        }

        Rectangle {
            anchors.centerIn: marker
            visible: control.visualFocus
            width: marker.width + 8
            height: width
            radius: width / 2
            color: Qt.alpha(Kirigami.Theme.focusColor, 0.15)
            border.width: 2
            border.color: Kirigami.Theme.focusColor
        }

        Kirigami.ShadowedRectangle {
            id: marker
            x: control.markerX - width / 2
            anchors.verticalCenter: parent.verticalCenter
            width: root.infinite ? 24 : root.pressed ? 20 : root.hovered || control.visualFocus ? 18 : 16
            height: width
            radius: width / 2
            color: Kirigami.Theme.backgroundColor
            border.width: 3
            border.color: control.accentColor
            shadow.size: Kirigami.Units.smallSpacing * 2
            shadow.yOffset: 1
            shadow.color: Qt.alpha(Qt.darker(Kirigami.Theme.backgroundColor, 4), 0.35)
            Behavior on width {
                NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
            }

            QQC2.Label {
                anchors.centerIn: parent
                visible: root.infinite
                text: "∞"
                font.weight: Font.DemiBold
                color: control.accentColor
                Accessible.ignored: true
            }
        }

        MouseArea {
            // Pointer distance from the marker's centre, kept while dragging.
            property real grabOffset: 0

            function pointerAt(x) {
                return Math.max(0, Math.min(1, (x - grabOffset - control.lineStart) / control.lineLength))
            }

            anchors.fill: parent
            preventStealing: true
            cursorShape: Qt.SizeHorCursor
            onPressed: mouse => {
                const offset = mouse.x - control.markerX
                const onMarker = Math.abs(offset) <= 16
                grabOffset = onMarker ? offset : 0
                control.pointerPosition = pointerAt(mouse.x)
                control.beginDrag()
                if (!onMarker) {
                    control.commit(root._valueAt(control.pointerPosition))
                }
            }
            onPositionChanged: mouse => {
                if (control.dragging) {
                    control.pointerPosition = pointerAt(mouse.x)
                    control.commit(root._valueAt(control.pointerPosition))
                }
            }
            onReleased: control.endDrag()
            onCanceled: control.endDrag()
            onDoubleClicked: control.openExactValue()
        }
    }

    QQC2.ToolButton {
        id: playButton
        // Set by a click, so leaving the button does not stop what the page
        // started.
        property bool started: false

        anchors.right: parent.right
        anchors.verticalCenter: control.verticalCenter
        visible: root.playable
        display: QQC2.AbstractButton.IconOnly
        icon.name: root.playing ? "media-playback-stop" : "media-playback-start"
        text: i18nc("@action:button plays the delay in real time", "Play %1", root.settingName)

        onClicked: {
            root.play()
            started = root.playing
        }
        onHoveredChanged: {
            if (!hovered && started) {
                root.stop()
            }
        }
    }

    QQC2.Label {
        id: startText
        anchors.top: control.bottom
        width: root.width
        text: root.startLabel
        elide: Text.ElideRight
        font: Kirigami.Theme.smallFont
        color: control.secondaryTextColor
        Accessible.ignored: true
    }
}
