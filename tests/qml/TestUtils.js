// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Visual-tree helpers. Krema's QML uses ids (not objectName) for internal
// items, so tests locate them structurally by the properties they expose.
.pragma library
.import QtQuick as QQ

// Milliseconds after which a wait takes what it waits for as never coming. Only
// a guard against a hang, as kTimeoutMs of the C++ tests: how long something
// takes on a busy machine is not what a test checks.
const hangLimit = 60000

function findAll(root, predicate) {
    let out = []
    let stack = [root]
    while (stack.length > 0) {
        let node = stack.shift()
        if (!node) continue
        if (node !== root && predicate(node)) out.push(node)
        let kids = node.children
        if (kids) for (let i = 0; i < kids.length; i++) stack.push(kids[i])
    }
    return out
}

function findFirst(root, predicate) {
    let all = findAll(root, predicate)
    return all.length > 0 ? all[0] : null
}

function directChildren(item, predicate) {
    let out = []
    for (let i = 0; i < item.children.length; i++) {
        if (predicate(item.children[i])) out.push(item.children[i])
    }
    return out
}

// DockItem instances: the only items exposing both zoomScale and currentScale.
function isDockItem(o) {
    return o.zoomScale !== undefined && o.currentScale !== undefined
}

// krema::Decoration::Slot and ::Style by the order of the test data.
const badgeSlots = [3, 1, 0]
const badgeStyles = [1, 2, 3]

function named(root, name) {
    return findFirst(root, o => o.objectName === name)
}

// A decoration of a dock item as the test sees it over its whole life: it only
// exists while it is shown. The bounds are in the item, without the zoom.
function decoration(dockItem, name) {
    const read = (property, missing) => {
        const found = named(dockItem, name)
        return found ? found[property] : missing
    }
    const bounds = () => {
        const found = named(dockItem, name)
        return found ? found.mapToItem(dockItem, 0, 0, found.width, found.height) : { x: 0, y: 0, width: 0, height: 0 }
    }
    return {
        get item() { return named(dockItem, name) },
        get visible() { return read("visible", false) },
        get x() { return bounds().x },
        get y() { return bounds().y },
        get width() { return bounds().width },
        get height() { return bounds().height },
        get color() { return read("color", "transparent") },
        get text() { return read("text", "") },
        get isDot() { return read("isDot", false) },
        get source() { return read("source", "") },
        get children() { return read("children", []) },
        mapToItem(target, x, y, width, height) {
            return this.item.mapToItem(target, x, y, width, height)
        },
    }
}

// The dots that mark the open windows.
function indicatorDots(dockItem) {
    return findAll(dockItem, o => o.objectName === "windowDot")
}

// DockItem's app icon Image (direct child with sourceSize + status).
function iconImage(dockItem) {
    return directChildren(dockItem, c => c.sourceSize !== undefined && c.status !== undefined)[0]
}

// Whether nothing of a dock moves on its way to its place any more: the icons
// are in their slots, and the panel and its row have their size and place.
function atRest(dock, vertical) {
    const its = findAll(dock, isDockItem)
    const row = findFirst(dock, o => o.animatedContentWidth !== undefined)
    const panel = row.parent
    const entries = its.concat(dock.appMenuButton ?? [])
    const starts = entries.map(it => vertical ? it.y : it.x).sort((a, b) => a - b)
    return starts.every((start, slot) => start === slot * dock._slotPitch)
        && its.every(it => it.restOffset === dock._zoneGapsBefore(it.index))
        && (vertical ? row.animatedContentHeight - row.implicitHeight : row.animatedContentWidth - row.implicitWidth) === dock._zoneGaps
        && (vertical ? panel.height : panel.width) === panel.restLength
        && panel.x === panel.restX && panel.y === panel.restY
}

// Notes in the returned list, in their order, that a playing zoom curve reaches
// its hold, gets to the end of it and leaves it. A late frame skips none.
function followHold(curve) {
    const steps = []
    const note = step => { if (!steps.includes(step)) steps.push(step) }
    curve._progressHoldChanged.connect(() => {
        if (curve._progressHold > 0) note("reached")
        if (curve._progressHold === 1) note("held")
    })
    curve._progressOutChanged.connect(() => { if (curve._progressOut > 0) note("left") })
    return steps
}

function _motion(curve) {
    return Array.from(curve.resources).find(o => o.speed !== undefined)
}

// How long the animation of a zoom curve takes for its hold, in milliseconds.
function holdDuration(curve) {
    return Array.from(_motion(curve).animations).find(o => o.property === "_progressHold").duration
}

// Plays the hold of a zoom curve (ZoomCurveEditor.Curve) from its start in steps
// of @p step ms and calls @p look at each: frames can be far apart.
function playHold(curve, step, look) {
    _motion(curve).pause()
    curve._progressOut = 0
    for (let held = 0; held <= curve.holdDuration; held += step) {
        curve._progressHold = held / curve.holdDuration
        look()
    }
}

function isFitLabel(o) {
    return o.fontSizeMode === QQ.Text.Fit
}

function badge(dockItem) {
    return decoration(dockItem, "badge")
}

function badgeLabel(dockItem) {
    return decoration(dockItem, "badgeLabel")
}

function sniBadgeIcon(dockItem) {
    return decoration(dockItem, "sniBadgeIcon")
}

// The fallback initial shown inside the icon when no icon image is loaded.
function placeholderLabel(dockItem) {
    return findFirst(iconImage(dockItem), o => o.text !== undefined)
}

function progressBar(dockItem) {
    return decoration(dockItem, "progressBar")
}
