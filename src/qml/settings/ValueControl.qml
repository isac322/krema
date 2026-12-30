// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Templates as T
import org.kde.kirigami as Kirigami

// Shared behaviour of the direct-manipulation controls (StageHandle,
// VisualTrack, Timeline): the accessible slider, keyboard and wheel stepping,
// snapping, Escape to undo a drag and the jump to the exact value. It draws
// nothing. The owner adds a MouseArea that calls beginDrag(), commit() and
// endDrag(), and writes the setting in onRequested.
T.Control {
    id: control

    required property string settingName
    /// The setting; `value` follows it.
    required property real currentValue
    /// The setting itself, where `currentValue` is what it amounts to: a negative
    /// one for "automatic", or one beyond what fits. Escape brings it back.
    property real storedValue: currentValue
    property real minimumValue: 0
    property real maximumValue: 1
    property real stepSize: 0
    /// Value in words and the real value with its unit.
    property string valueText
    property string exactText
    /// DockSettings property opened by Enter or a double click.
    property string exactKey
    /// Optional (value, steps) => value for scales that are not linear.
    property var stepFrom: null
    property real homeValue: minimumValue
    property real endValue: maximumValue
    /// Controls stepped by Left/Right and by Up/Down, for a field that two
    /// controls share.
    property var horizontalKeys: control
    property var verticalKeys: control

    // The Theme colours of a disabled item are already faded, by an amount
    // that depends on the colour scheme. Taken from the window's content,
    // which is never disabled, a disabled label keeps half its strength.
    readonly property color _windowTextColor: Window.contentItem
        ? Window.contentItem.Kirigami.Theme.textColor : Kirigami.Theme.textColor
    readonly property color _disabledTextColor: Kirigami.ColorUtils.linearInterpolation(
        Kirigami.Theme.backgroundColor, _windowTextColor, 0.5)
    /// Colours for the owner's drawing, legible while disabled.
    readonly property color textColor: enabled ? Kirigami.Theme.textColor : _disabledTextColor
    readonly property color secondaryTextColor: enabled ? Qt.alpha(Kirigami.Theme.textColor, 0.7) : _disabledTextColor
    readonly property color accentColor: enabled ? Kirigami.Theme.highlightColor
        : Kirigami.ColorUtils.linearInterpolation(Kirigami.Theme.backgroundColor, _windowTextColor, 0.35)

    // A control that moves away under a resting pointer gets no leave event,
    // so the last pointer position is checked against where it is now.
    readonly property bool pointerOver: {
        if (!hoverHandler.hovered) {
            return false
        }
        // mapFromItem() is not observable: read what moves this control.
        let geometry = 0
        for (let item = control; item; item = item.parent) {
            geometry += item.x + item.y + item.width + item.height
        }
        return contains(mapFromItem(null, scenePointer.x, scenePointer.y))
    }
    /// Last pointer position in the scene; an owner whose control moves
    /// during a drag updates it, because hovering pauses then.
    property point scenePointer
    readonly property bool exactValuesShown: Window.window ? Window.window.exactValuesShown === true : false
    property bool dragging: false
    property real pressValue: 0
    property real _pressStoredValue: 0

    /// The user asks for `value` (clamped and snapped).
    signal requested(real value)

    // Read and written by assistive technology through the Slider role.
    property real value: currentValue
    onValueChanged: {
        if (!same(value, currentValue)) {
            // Written by assistive technology, which broke the binding.
            commit(value)
            value = Qt.binding(() => control.currentValue)
        }
    }

    function same(a, b) {
        return Math.abs(a - b) < 1e-9
    }

    function snapped(v) {
        const s = stepSize > 0 ? Math.round((v - minimumValue) / stepSize) * stepSize + minimumValue : v
        // Rounded, so a step of 0.05 does not store 1.6500000000000001.
        return Math.max(minimumValue, Math.min(maximumValue, Math.round(s * 1e6) / 1e6))
    }

    function commit(v) {
        const next = snapped(v)
        if (!same(next, currentValue)) {
            requested(next)
        }
    }

    function stepBy(steps) {
        const step = stepSize > 0 ? stepSize : (maximumValue - minimumValue) / 100
        commit(stepFrom ? stepFrom(currentValue, steps) : currentValue + steps * step)
    }

    function beginDrag() {
        forceActiveFocus(Qt.MouseFocusReason)
        pressValue = currentValue
        _pressStoredValue = storedValue
        dragging = true
    }

    function endDrag() {
        dragging = false
    }

    function cancelDrag() {
        dragging = false
        // Unsnapped: the value at the press may lie between two steps.
        if (!same(_pressStoredValue, storedValue)) {
            requested(_pressStoredValue)
        }
    }

    function openExactValue() {
        const window = Window.window
        if (exactKey.length > 0 && window && window.focusExactValue) {
            window.focusExactValue(exactKey)
        }
    }

    function numberText(v) {
        let decimals = stepSize > 0 ? 0 : 2
        while (decimals < 3 && Math.abs(stepSize * Math.pow(10, decimals) - Math.round(stepSize * Math.pow(10, decimals))) > 1e-6) {
            ++decimals
        }
        return Number(v).toLocaleString(Qt.locale(), "f", decimals)
    }

    focus: true
    activeFocusOnTab: true
    focusPolicy: Qt.StrongFocus
    hoverEnabled: false

    Accessible.role: Accessible.Slider
    Accessible.name: settingName
    Accessible.description: valueText.length > 0 && valueText !== exactText
        ? i18nc("@info:accessible value in words, exact value", "%1, %2", valueText, exactText)
        : exactText
    Accessible.focusable: true
    Accessible.onIncreaseAction: stepBy(1)
    Accessible.onDecreaseAction: stepBy(-1)

    // The settings window closes on Escape; during a drag the key is ours.
    Keys.onShortcutOverride: event => {
        event.accepted = control.dragging && event.key === Qt.Key_Escape
    }
    Keys.onPressed: event => {
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) {
            return
        }
        const steps = event.modifiers & Qt.ShiftModifier ? 10 : 1
        switch (event.key) {
        case Qt.Key_Right:
            horizontalKeys.stepBy(steps)
            break
        case Qt.Key_Left:
            horizontalKeys.stepBy(-steps)
            break
        case Qt.Key_Up:
            verticalKeys.stepBy(steps)
            break
        case Qt.Key_Down:
            verticalKeys.stepBy(-steps)
            break
        case Qt.Key_PageUp:
            stepBy(10)
            break
        case Qt.Key_PageDown:
            stepBy(-10)
            break
        case Qt.Key_Home:
            commit(homeValue)
            break
        case Qt.Key_End:
            commit(endValue)
            break
        case Qt.Key_Return:
        case Qt.Key_Enter:
            if (exactKey.length === 0) {
                return
            }
            openExactValue()
            break
        case Qt.Key_Escape:
            if (!dragging) {
                return
            }
            cancelDrag()
            break
        default:
            return
        }
        event.accepted = true
    }

    // Even without `blocking`, siblings under a hovered HoverHandler get no
    // hover: a dock under a handle does not see the pointer. Ancestors do.
    HoverHandler {
        id: hoverHandler
        onHoveredChanged: if (hovered) control.scenePointer = point.scenePosition
        onPointChanged: if (hovered) control.scenePointer = point.scenePosition
    }

    WheelHandler {
        // Only while focused, so scrolling the page never edits a value.
        enabled: control.activeFocus && !control.dragging
        target: null
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        property real pending: 0
        onWheel: event => {
            pending += event.angleDelta.y
            const steps = Math.trunc(pending / 120)
            if (steps !== 0) {
                pending -= steps * 120
                control.stepBy(steps)
            }
        }
    }
}
