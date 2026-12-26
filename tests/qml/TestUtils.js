// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Visual-tree helpers. Krema's QML uses ids (not objectName) for internal
// items, so tests locate them structurally by the properties they expose.
.pragma library
.import QtQuick as QQ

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
