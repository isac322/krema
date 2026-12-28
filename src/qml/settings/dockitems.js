// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// The picture of the dock on the Dock Items page (ItemsStage). Its items stand
// in four zones, in this order; a divider can be in front of the last two.
//   lead     the app menu button at the start
//   pinned   pinned apps, and the Trash among them
//   running  running apps, recent apps and players
//   end      the Trash and the app menu button at the end
// An item is { key, kind, icon, fallback, name, url }.
const zoneNames = ["lead", "pinned", "running", "end"]

function items(zones) {
    return zoneNames.reduce((all, zone) => all.concat(zones[zone]), [])
}

/// The zones without the item called `key`.
function without(zones, key) {
    const result = {}
    for (const zone of zoneNames)
        result[zone] = zones[zone].filter(item => item.key !== key)
    return result
}

/// The zones with `item` at `place`, { zone, index } counted without it.
function withItemAt(zones, item, place) {
    const result = without(zones, item.key)
    result[place.zone].splice(place.index, 0, item)
    return result
}

/// Where the user can put `item`, in the order of the dock. Empty for one with
/// a fixed place.
function places(zones, item) {
    const pinned = without(zones, item.key).pinned.length
    const amongPinned = Array.from({ length: pinned + 1 }, (_, index) => ({ zone: "pinned", index: index }))
    switch (item.kind) {
    case "pinned":
        return amongPinned
    case "trash":
        return amongPinned.concat([{ zone: "end", index: 0 }])
    case "menu":
        return [{ zone: "lead", index: 0 }, { zone: "end", index: without(zones, item.key).end.length }]
    }
    return []
}

/// Index in places() of where `item` is.
function placeOf(zones, item) {
    return places(zones, item).findIndex(place => zones[place.zone][place.index]?.key === item.key)
}

/// Pinned launchers in the order of the picture.
function launchers(zones) {
    return zones.pinned.filter(item => item.kind === "pinned").map(item => item.url)
}

/// TrashSlot of the picture. Hidden, the Trash keeps behind the same launchers
/// of `before`, the list that `slot` belongs to.
function trashSlot(zones, before, slot) {
    const place = zones.pinned.findIndex(item => item.kind === "trash")
    if (place >= 0)
        return zones.pinned.slice(0, place).filter(item => item.kind === "pinned").length
    if (slot < 0 || zones.end.some(item => item.kind === "trash"))
        return -1
    const kept = before.slice(0, slot)
    return launchers(zones).reduce((last, url, index) => {
        const found = kept.indexOf(url)
        if (found < 0) return last
        kept.splice(found, 1) // the same app can be pinned twice
        return index + 1
    }, 0)
}

// Below this an icon can be neither told apart nor grabbed. A longer dock is
// scrolled instead.
const smallestSize = 16

/// Places of all items for a picture `width` wide:
///   size      of an icon; `spacing` is relative to it
///   start     of the panel
///   x         start of each item by its key
///   dividers  { launchers, rest }: { x, width } of the space between two zones,
///             null where there is nothing to divide
///   zones     { pinned, running, end }: { x, width }, null for empty ones
/// `margins` are those of the dividers in percent, negative without one.
function arrange(zones, margins, width, largest, spacing) {
    const pad = 0.2
    // Without a divider there is still room to click.
    const undivided = Math.max(0.45, spacing)
    const count = items(zones).length
    const isDivided = {
        launchers: zones.pinned.some(item => item.kind === "pinned") && zones.running.length > 0,
        rest: zones.end.length > 0 && count > zones.end.length
    }
    const share = name => margins[name] < 0 ? undivided : 2 * margins[name] / 100
    const divided = ["launchers", "rest"].filter(name => isDivided[name])
    const length = count + Math.max(0, count - 1 - divided.length) * spacing + 2 * pad
        + divided.reduce((sum, name) => sum + share(name), 0)
    const size = Math.max(smallestSize, Math.min(largest, Math.floor(width / length)))

    const result = { size: size, length: length * size, start: Math.max(0, (width - length * size) / 2), x: {}, dividers: {}, zones: {} }
    let x = result.start + pad * size
    let isFirst = true
    for (const zone of zoneNames) {
        const name = zone === "running" ? "launchers" : zone === "end" ? "rest" : ""
        if (name.length > 0) {
            const gap = isDivided[name] ? share(name) * size : 0
            result.dividers[name] = isDivided[name] ? { x: x, width: gap } : null
            x += gap
            isFirst = isFirst || isDivided[name]
        }
        const start = isFirst ? x : x + spacing * size
        for (const item of zones[zone]) {
            if (!isFirst)
                x += spacing * size
            isFirst = false
            result.x[item.key] = x
            x += size
        }
        result.zones[zone] = zones[zone].length > 0 ? { x: start, width: x - start } : null
    }
    return result
}

/// `layout` moved along by `distance`.
function shifted(layout, distance) {
    const moved = place => place ? { x: place.x + distance, width: place.width } : null
    const result = Object.assign({}, layout, { start: layout.start + distance, x: {}, dividers: {}, zones: {} })
    for (const key in layout.x)
        result.x[key] = layout.x[key] + distance
    for (const name in layout.dividers)
        result.dividers[name] = moved(layout.dividers[name])
    for (const name in layout.zones)
        result.zones[name] = moved(layout.zones[name])
    return result
}

/// The entry of `candidates` whose `position(candidate)` is closest to `x`.
function closest(candidates, x, position) {
    let best = null
    let distance = Infinity
    for (const candidate of candidates) {
        const d = Math.abs(position(candidate) - x)
        if (d < distance) {
            best = candidate
            distance = d
        }
    }
    return best
}
