// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// Places the decorations of a dock icon in the slots around it. Everything is
// in coordinates of the resting icon cell (0..cell on both axes): the dock's
// zoom scales the finished arrangement, so none of this runs per frame.
//
// A decoration alone in its usual slot keeps its usual place exactly. Anything
// else is arranged: decorations that share a slot stand side by side, on up to
// three lines. Where decorations would meet, all of that side shrink together
// down to a readable size; then numbers give way to their dot or bar.

// krema::Decoration::Slot
const Auto = 0
const TopLeft = 1
const Top = 2
const TopRight = 3
const Left = 4
const Right = 5
const BottomLeft = 6
const Bottom = 7
const BottomRight = 8

// krema::Decoration::Kind
const Windows = 0
const Badge = 1
const Status = 2
const Progress = 3
const Audio = 4

const Gap = 2
// Part of a decoration that hangs over the icon's corner or edge.
const Overhang = 0.2

function edgeSlot(edge) {
    return [Top, Bottom, Left, Right][edge]
}

/// The slot a decoration set to "auto" takes. `badgeSlot` is the badge's.
function resolveSlot(kind, slot, edge, badgeSlot) {
    if (slot !== Auto) return slot
    switch (kind) {
    case Windows:
        return edgeSlot(edge)
    case Audio:
        return resolveSlot(Badge, badgeSlot, edge, badgeSlot) === TopLeft ? TopRight : TopLeft
    default:
        return edge === 2 ? TopLeft : TopRight
    }
}

function isUsualSlot(kind, slot, edge) {
    switch (kind) {
    case Windows:
        return slot === edgeSlot(edge)
    case Badge:
    case Audio:
        return slot === TopLeft || slot === TopRight
    case Status:
        return slot === BottomLeft || slot === BottomRight
    default:
        return slot === Bottom
    }
}

function isLeft(slot) { return slot === TopLeft || slot === Left || slot === BottomLeft }
function isRight(slot) { return slot === TopRight || slot === Right || slot === BottomRight }
function isTop(slot) { return slot >= TopLeft && slot <= TopRight }
function isBottom(slot) { return slot >= BottomLeft }
function isUpright(slot) { return slot === Left || slot === Right }

function isMiddle(slot) { return slot === Top || slot === Bottom }
// Whole-pixel centre, as Qt Quick's anchors compute it.
function centered(outer, inner) {
    const half = value => {
        const whole = Math.trunc(value)
        return whole % 2 ? (whole + 1) / 2 : whole / 2
    }
    return half(outer) - half(inner)
}

// The place a decoration has while it is alone in its usual slot.
function usualRect(item, slot, cell) {
    const w = item.width
    const h = item.height
    let x = 0
    let y = 0
    switch (item.kind) {
    case Badge:
        x = isLeft(slot) ? -w * Overhang : cell - w * (1 - Overhang)
        y = -h * Overhang
        break
    case Status:
        x = isLeft(slot) ? -w * Overhang : cell - w * (1 - Overhang)
        y = cell - h * (1 - Overhang)
        break
    case Audio:
        x = isLeft(slot) ? 0 : cell - w
        break
    case Progress:
        x = centered(cell, w)
        y = cell - item.inset - h
        break
    }
    return { x: x, y: y, width: w, height: h }
}

function along(item, upright) { return upright ? item.height : item.width }
function across(item, upright) { return upright ? item.width : item.height }
// Length an item can shrink to without being scaled.
function shortest(item, upright) { return item.shortest ?? along(item, upright) }

function lineLength(line, upright, measure) {
    return line.reduce((sum, item) => sum + measure(item, upright), (line.length - 1) * Gap)
}

function lineDepth(line, upright) {
    return Math.max(...line.map(item => across(item, upright)))
}

// Splits `items` into the lines that need the least shrinking to fit into
// `room` x `depth`.
function fit(items, upright, room, depth, maxLines) {
    let best = null
    for (let breaks = 0; breaks < 1 << (items.length - 1); ++breaks) {
        const lines = [[items[0]]]
        for (let i = 1; i < items.length; ++i) {
            if (breaks & (1 << (i - 1))) lines.push([items[i]])
            else lines[lines.length - 1].push(items[i])
        }
        if (lines.length > maxLines) continue
        const length = Math.max(...lines.map(line => lineLength(line, upright, shortest)))
        const thickness = lines.reduce((sum, line) => sum + lineDepth(line, upright), (lines.length - 1) * Gap)
        const scale = Math.min(1, Math.max(1, room) / length, Math.max(1, depth) / thickness)
        if (!best || scale > best.scale + 1e-6
                || (scale > best.scale - 1e-6 && lines.length < best.lines.length)) {
            best = { lines: lines, scale: scale, thickness: thickness * scale }
        }
    }
    // Flexible items take up what is left of the line.
    best.lengths = best.lines.map(line => {
        let spare = Math.max(0, room / best.scale - lineLength(line, upright, shortest))
        return line.map(item => {
            const extra = Math.min(spare, along(item, upright) - shortest(item, upright))
            spare -= extra
            return shortest(item, upright) + extra
        })
    })
    best.length = best.scale * Math.max(...best.lengths.map(line => line.reduce((sum, l) => sum + l, (line.length - 1) * Gap)))
    return best
}

/// Size of a row of `count` dots: { dot, gap, along, across }, no longer than
/// `room`. A pill adds a rim.
function dotRow(count, dot, gap, pill, room) {
    const fitting = Math.min(1, room / Math.max(1, count * dot + (count - 1) * gap + (pill ? 2 * gap : 0)))
    const d = dot * fitting
    const g = gap * fitting
    return { dot: d, gap: g, along: count * d + (count - 1) * g + (pill ? 2 * g : 0), across: d + (pill ? g : 0) }
}

/// How far a decoration of the size `natural` may be scaled down to stay
/// readable at `readable`.
function leastScale(natural, readable) {
    return Math.min(1, readable / natural)
}

const ShrinkStep = 0.88

/// Arranges `items`, one per shown decoration, indexed by kind:
///   width, height   natural size
///   least           smallest scale at which it can be read
///   shortest        length a flexible item (the progress bar) can shrink to
///   thin, still     how it hangs over the icon's edge: completely, or not
///   simple          the same for its simpler form, which takes over when
///                   there is no room for a readable number
///   near(depth)     open windows only: distance between the icon and an
///                   indicator of this depth at the screen edge; negative over
///                   the icon
///   room            open windows only: distance to the neighbour's
///   pitch           open windows only: distance to the next icon if the panel's
///                   border lifts them, else 0
///   reach           open windows only: how far others may hang over the icon
///                   beside them
///
/// slots     per kind
/// used      which slots any icon may use, indexed by slot
/// sideRoom  how far a decoration may reach towards the neighbouring icon
/// maxZoom   highest zoom the arrangement is shown at
/// edgeRoom, awayRoom  how far something may hang over the icon towards the
///           screen edge and away from it
///
/// Returns { places, bounds, overhangs }: per kind { x, y, width, height, scale,
/// length, simple, atEdge }; what moves together to stay on the screen, and whether
/// anything might have to.
function arrange(cell, edge, slots, items, used, sideRoom, maxZoom, edgeRoom, awayRoom) {
    const kinds = [Windows, Badge, Status, Progress, Audio].filter(kind => items[kind])
    const result = { places: [null, null, null, null, null], bounds: null, overhangs: false }
    if (kinds.length === 0) return result
    // Overlap that is not visible: at most a pixel on the screen.
    const tolerance = Math.min(0.45, 1 / maxZoom)

    // What gives way, per kind.
    let states = []
    // The corners next to the number of windows stand in a second row, on the
    // icon's side of it.
    let secondRow = false
    const atEdgeSide = kind => isTop(slots[kind]) && edge === 0 || isBottom(slots[kind]) && edge === 1
        || isLeft(slots[kind]) && edge === 2 || isRight(slots[kind]) && edge === 3
    const form = kind => states[kind].simple ? items[kind].simple : items[kind]
    const isBar = kind => form(kind).shortest !== undefined
    const sides = kind => [isTop(slots[kind]), isBottom(slots[kind]), isLeft(slots[kind]), isRight(slots[kind])]
    const neighbours = (a, b) => {
        const other = sides(b)
        return sides(a).some((on, i) => on && other[i])
    }

    function sized() {
        return items.map((item, kind) => {
            if (!item) return null
            const f = states[kind].shrink
            const base = form(kind)
            return Object.assign({}, base, {
                kind: kind, width: base.width * f, height: base.height * f,
                shortest: base.shortest !== undefined ? Math.min(base.shortest, Math.max(base.width, base.height) * f) : undefined,
                near: item.near, room: item.room, reach: item.reach, pitch: item.pitch
            })
        })
    }

    // Past double size the open windows at the screen edge shrink towards the
    // icon: where they are on the way there.
    const shrunken = [0.75, 0.5, 2 / maxZoom].filter(k => k < 1 && k >= 2 / maxZoom)
    function onTheWay(box) {
        if (!box.atEdge) return [box]
        const [x, y] = edge >= 2 ? [edge === 2 ? 0 : cell, (box.top + box.bottom) / 2] : [(box.left + box.right) / 2, edge === 0 ? 0 : cell]
        return [box].concat(shrunken.map(k => ({ left: x + (box.left - x) * k, right: x + (box.right - x) * k,
                                                 top: y + (box.top - y) * k, bottom: y + (box.bottom - y) * k })))
    }

    // The kinds that overlap or are too small, or null.
    function conflict(boxes) {
        for (const a of kinds) {
            const box = boxes[a]
            if (box.scale < form(a).least - 1e-3) return [a]
            for (const b of kinds) {
                if (b >= a) break
                if (onTheWay(boxes[b]).some(other => Math.min(box.right, other.right) - Math.max(box.left, other.left) > tolerance
                        && Math.min(box.bottom, other.bottom) - Math.max(box.top, other.top) > tolerance)) return [a, b]
            }
        }
        return null
    }

    function relax(clash) {
        // A bar gets shorter before anything else moves.
        const bar = clash.find(kind => kind === Progress && isBar(kind) && states[kind].usual)
        if (bar !== undefined && clash.length > 1) {
            states[bar].usual = false
            return true
        }
        const usual = clash.filter(kind => states[kind].usual && kind !== Windows)
        if (usual.length > 0) {
            // With the other corner of the row, so that both shrink alike.
            for (const kind of kinds) {
                if (usual.includes(kind) || (kind !== Windows && !isBar(kind) && usual.some(one =>
                        (isTop(slots[one]) && isTop(slots[kind])) || (isBottom(slots[one]) && isBottom(slots[kind]))))) states[kind].usual = false
            }
            return true
        }
        const side = kinds.filter(kind => clash.some(one => one === kind || neighbours(one, kind)))
        let shrunk = false
        for (const kind of side) {
            const f = Math.max(form(kind).least, states[kind].shrink * ShrinkStep)
            if (f < states[kind].shrink - 1e-6) {
                states[kind].shrink = f
                shrunk = true
            }
        }
        if (shrunk) return true
        const plain = [Progress, Windows, Badge].find(kind => side.includes(kind) && !states[kind].simple && items[kind].simple)
        if (plain === undefined) return false
        states[plain].simple = true
        for (const kind of side) states[kind].shrink = 1
        return true
    }

    // Every step takes something away for good: 5 usual places, 3 simpler
    // forms, one overhang, and between those each size in at most 20 steps.
    const MostSteps = 100

    // Returns { boxes, states, simple, scale }: how many gave way to their
    // simpler form and the smallest share of its size that one has.
    function solve(second) {
        secondRow = second
        states = [0, 1, 2, 3, 4].map(kind => ({ simple: false, shrink: 1, usual: !second || kind === Windows
            || (items[kind]?.shortest !== undefined && !atEdgeSide(kind)) }))
        let boxes = null
        for (let step = 0; ; ++step) {
            boxes = attempt(cell, edge, slots, sized(), states, used, sideRoom, secondRow)
            // A click on the speaker badge must reach it, and beyond the panel
            // only the icon takes clicks: no overhang for its group, then.
            const speaker = boxes[Audio]
            if (speaker && !states[Audio].inside && Math.min(speaker.left, speaker.top, cell - speaker.right, cell - speaker.bottom) < -1e-6) {
                states[Audio].inside = true
                continue
            }
            const clash = conflict(boxes)
            if (!clash) break
            if (step < MostSteps && relax(clash)) continue
            for (const kind of kinds) states[kind].simple = states[kind].simple || items[kind].simple !== undefined
            for (let f = 1; f > 0.1; f *= ShrinkStep) {
                for (const kind of kinds) states[kind].shrink = Math.max(form(kind).least, f)
                boxes = stack(cell, slots, sized(), states)
                if (!conflict(boxes)) break
            }
            break
        }
        return { boxes: boxes, states: states, simple: kinds.filter(kind => states[kind].simple).length,
                 scale: Math.min(...kinds.map(kind => boxes[kind].scale)) }
    }

    let best = solve(false)
    if ((best.simple > 0 || best.scale < 0.8) && items[Windows] && slots[Windows] === edgeSlot(edge)
            && kinds.some(kind => kind !== Windows && atEdgeSide(kind))) {
        const other = solve(true)
        if (other.simple < best.simple || (other.simple === best.simple && other.scale > best.scale + 0.05)) best = other
    }
    states = best.states
    const boxes = best.boxes

    for (const kind of kinds) {
        const box = boxes[kind]
        const place = { x: box.left, y: box.top, width: box.right - box.left, height: box.bottom - box.top, scale: box.scale, length: box.length, simple: states[kind].simple, atEdge: box.atEdge }
        result.places[kind] = place
        if (box.atEdge) continue
        // Also inside the icon: the end of a long dock is off the surface.
        if (!box.usual || kind === Badge) result.overhangs = true
        const b = result.bounds
        result.bounds = b ? { left: Math.min(b.left, box.left), top: Math.min(b.top, box.top),
                              right: Math.max(b.right, box.right), bottom: Math.max(b.bottom, box.bottom) }
                          : { left: box.left, top: box.top, right: box.right, bottom: box.bottom }
    }
    if (!result.overhangs && result.bounds) {
        const b = result.bounds
        result.overhangs = edge >= 2 ? b.top < 0 || b.bottom > cell : b.left < 0 || b.right > cell
    }
    return result

    function attempt(cell, edge, slots, items, states, used, sideRoom, secondRow) {
        const boxes = [null, null, null, null, null]
        const sideDock = edge >= 2
        const groups = {}
        for (const item of items) {
            if (!item) continue
            const slot = slots[item.kind]
            const group = groups[slot] ?? (groups[slot] = { slot: slot, upright: isUpright(slot), items: [] })
            group.items.push(item)
        }

        // The open windows by themselves, or with the progress, keep to the
        // screen edge.
        let windows = null
        const edgeGroup = groups[edgeSlot(edge)]
        if (edgeGroup && edgeGroup.items[0].kind === Windows
                && edgeGroup.items.every(item => item.kind === Windows || (item.kind === Progress && edgeSlot(edge) === Bottom))) {
            windows = edgeGroup.items.shift()
            if (edgeGroup.items.length === 0) delete groups[edgeSlot(edge)]
        }
        const windowsAlong = windows ? along(windows, sideDock) : 0
        const windowsReach = windows ? Math.max(0, -windows.near(across(windows, sideDock))) : 0

        const all = Object.values(groups)
        for (const group of all) {
            group.usual = group.items.length === 1 && isUsualSlot(group.items[0].kind, group.slot, edge)
                && states[group.items[0].kind].usual
        }

        // Room to hang over the icon's side, towards `slot`'s left/right or top/bottom.
        function outside(horizontal, first, last) {
            if (horizontal === sideDock) {
                if (first === last) return Infinity
                if (first !== (edge === 0 || edge === 2)) return awayRoom
                // Leaves the indicator at the screen edge free.
                return windows ? Math.min(windows.reach, edgeRoom) : edgeRoom
            }
            const opposed = horizontal
                ? used.some((on, slot) => on && isLeft(slot)) && used.some((on, slot) => on && isRight(slot))
                : used.some((on, slot) => on && isTop(slot)) && used.some((on, slot) => on && isBottom(slot))
            return opposed ? sideRoom / 2 : sideRoom
        }
        const horizontalRoom = slot => outside(true, isLeft(slot), isRight(slot))
        const verticalRoom = slot => outside(false, isTop(slot), isBottom(slot))
        function overhang(items, size, room) {
            if (states[Audio].inside && items.some(item => item.kind === Audio)) return 0
            const wanted = items.every(item => item.thin) ? Math.max(...items.map(size)) + Gap
                : Math.max(...items.map(item => item.still ? 0 : size(item) * Overhang))
            return Math.min(wanted, room)
        }

        const placed = []
        function put(item, group, x, y, scale, length) {
            const f = states[item.kind].shrink
            const w = group.upright || item.shortest === undefined ? item.width : length
            const h = group.upright && item.shortest !== undefined ? length : item.height
            const box = { left: x, top: y, right: x + w * scale, bottom: y + h * scale,
                          scale: scale * f, length: length / f, usual: group.usual, atEdge: false }
            boxes[item.kind] = box
            placed.push(box)
            return box
        }

        function putUsual(group) {
            const item = group.items[0]
            const inset = item.kind !== Progress ? 0
                : (edge === 1 && windowsReach > 0 ? windowsReach + (item.shortest !== undefined ? 2 : 0)
                    : item.shortest !== undefined ? 2 : -Math.min(item.height * Overhang, sideDock ? sideRoom : Infinity,
                        // The dots below move up to it past double size.
                        edge === 1 && windows && windows.reach === 0 ? 0 : Infinity))
            const r = usualRect(Object.assign({}, item, { inset: inset }), group.slot, cell)
            // On the surface, across the dock.
            const [before, behind] = edge === 0 || edge === 2 ? [edgeRoom, awayRoom] : [awayRoom, edgeRoom]
            const inside = (at, size) => Math.max(-before, Math.min(cell + behind - size, at))
            group.box = put(item, group, sideDock ? inside(r.x, r.width) : r.x, sideDock ? r.y : inside(r.y, r.height), 1, item.width)
        }

        // How deep a row between `from` and `to` may reach into the cell before
        // it meets something on the other side.
        function freeDepth(group, from, to, inwards) {
            let depth = cell * 0.8
            for (const box of placed) {
                const opposite = (box.top + box.bottom > cell) === (inwards > 0)
                if (!opposite || box.left >= to || box.right <= from) continue
                depth = Math.min(depth, (inwards > 0 ? box.top : cell - box.bottom) - Gap)
            }
            // The indicator in the middle of a dock's side.
            if (sideDock && windows && !secondRow && (edge === 2 ? isLeft(group.slot) : isRight(group.slot)) && windowsReach > 0) {
                const facing = groups[inwards > 0 ? group.slot + 5 : group.slot - 5]
                depth = Math.min(depth, (facing ? (cell - windowsAlong) / 2 : cell - windowsAlong) - Gap)
            }
            return depth
        }

        // Puts a fitted group with its first line at the outer side. `start` is
        // along the group's lines, `outer` where the first line begins across them.
        function putFitted(group, fitted, start, outer, inwards) {
            const s = fitted.scale
            // Whole pixels, towards the icon rather than the neighbour.
            // But not out of the cell.
            const snap = (value, down, size) => {
                const whole = s !== 1 ? value : down ? Math.floor(value + 1e-6) : Math.ceil(value - 1e-6)
                return (whole < 0 && value >= 0) || (whole + size > cell && value + size <= cell + 1e-6) ? value : whole
            }
            let line = outer
            fitted.lines.forEach((items, row) => {
                const depth = lineDepth(items, group.upright) * s
                const lengths = fitted.lengths[row]
                const total = lengths.reduce((sum, length) => sum + length, (items.length - 1) * Gap) * s
                // The first decoration stands in the corner itself.
                const fromEnd = isRight(group.slot) && !group.upright
                let at = fromEnd ? start + fitted.length
                    : isLeft(group.slot) && !group.upright ? start : start + (fitted.length - total) / 2
                items.forEach((item, i) => {
                    const length = lengths[i] * s
                    if (fromEnd) at -= length
                    const center = line + inwards * depth / 2
                    const thickness = across(item, group.upright) * s
                    const cross = center - thickness / 2
                    put(item, group, snap(group.upright ? cross : at, isRight(group.slot), group.upright ? thickness : length),
                        snap(group.upright ? at : cross, isBottom(group.slot), group.upright ? length : thickness), s, lengths[i])
                    at += fromEnd ? -Gap * s : length + Gap * s
                })
                line += inwards * (depth + Gap * s)
            })
            group.box = group.upright
                ? { left: inwards > 0 ? outer : outer - fitted.thickness, right: inwards > 0 ? outer + fitted.thickness : outer,
                    top: start, bottom: start + fitted.length }
                : { left: start, right: start + fitted.length,
                    top: inwards > 0 ? outer : outer - fitted.thickness, bottom: inwards > 0 ? outer + fitted.thickness : outer }
        }

        function row(first, inwards) {
            const line = [first, first + 1, first + 2].map(slot => groups[slot] ?? null)
            const free = line.map(group => group !== null && !group.usual)
            if (!free.includes(true)) {
                return
            }
            // Next to an arranged corner the progress bar gets shorter.
            const middle = line[1]
            const bar = middle && middle.items.length === 1 && middle.items[0].kind === Progress
                && middle.items[0].shortest !== undefined && isBottom(first)
            const opposite = [TopLeft, Top, TopRight, BottomLeft, Bottom, BottomRight].some(slot =>
                groups[slot] && !groups[slot].usual && isTop(slot) !== (inwards > 0))
            if (bar && !free[1]) {
                free[1] = true
                placed.splice(placed.indexOf(boxes[Progress]), 1)
            }
            const corner = group => group.items[0].thin || group.items[0].still ? 0
                : overhang(group.items, item => item === group.items[0] ? item.width : 0, horizontalRoom(group.slot))
            const rim = bar ? Math.max(0, (cell - middle.items[0].width) / 2) : 0
            let low = !line[0] ? (free[1] ? rim : 0) : free[0] ? -corner(line[0]) : line[0].box.right + Gap
            let high = !line[2] ? cell - (free[1] ? rim : 0) : free[2] ? cell + corner(line[2]) : line[2].box.left - Gap
            if (secondRow && windowsReach > 0) {
                if (edge === 2) low = Math.max(low, windowsReach + Gap)
                if (edge === 3) high = Math.min(high, cell - windowsReach - Gap)
            }
            const sharing = line.filter((group, i) => free[i])
            const room = Math.max(1, high - low - Gap * (sharing.length - 1))
            const wanted = sharing.map(group => lineLength(group.items, false, along))
            const least = sharing.map(group => lineLength(group.items, false, shortest))
            const sum = values => values.reduce((total, value) => total + value, 0)
            const spare = room - sum(least)
            const stretch = sum(wanted) - sum(least)
            // The number of windows stands between the corners.
            const beside = windows && !sideDock && windowsReach > 0 && isTop(first) === (edge === 0)
            const cap = group => !beside || secondRow || isMiddle(group.slot) ? Infinity
                : (line[0] && line[2] ? (cell - windowsAlong) / 2 : cell - windowsAlong) - Gap + corner(group)
            const share = sharing.map((group, i) => Math.min(cap(group), spare < 0 ? room * least[i] / sum(least)
                : least[i] + (stretch > 0 ? (wanted[i] - least[i]) * Math.min(1, spare / stretch) : 0)))
            const outer = group => {
                const out = bar && group === middle ? -(edge === 1 ? windowsReach : 0) - 2
                    : beside && (secondRow || isMiddle(group.slot)) ? -windowsReach - Gap
                    : overhang(group.items, item => item.height, verticalRoom(group.slot))
                return inwards > 0 ? -out : cell + out
            }
            const fits = line.map((group, i) => {
                if (!free[i]) return null
                const length = share[sharing.indexOf(group)]
                const from = [low, (cell - length) / 2, high - length][i]
                const inset = Math.max(0, inwards > 0 ? outer(group) : cell - outer(group))
                return fit(group.items, false, length,
                           Math.min(opposite ? cell * 0.5 : cell, cell - inset, freeDepth(group, from, from + length, inwards)), 3)
            })
            // The corners shrink alike, as far as each can.
            const ends = [0, 2].filter(i => free[i])
            const common = Math.min(...ends.map(i => fits[i].scale))
            for (const i of ends) {
                const least = Math.max(...line[i].items.map(item => form(item.kind).least / states[item.kind].shrink))
                const ratio = Math.min(1, Math.max(common, least) / fits[i].scale)
                fits[i].scale *= ratio
                fits[i].length *= ratio
                fits[i].thickness *= ratio
            }
            let start = low
            let end = high
            if (free[0]) {
                putFitted(line[0], fits[0], low, outer(line[0]), inwards)
                start = low + fits[0].length + Gap
            }
            if (free[2]) {
                putFitted(line[2], fits[2], high - fits[2].length, outer(line[2]), inwards)
                end = high - fits[2].length - Gap
            }
            if (free[1]) {
                const length = fits[1].length
                putFitted(line[1], fits[1], Math.max(start, Math.min(end - length, (cell - length) / 2)), outer(line[1]), inwards)
            }
        }

        function column(slot, inwards) {
            const group = groups[slot]
            if (!group || group.usual) return
            const depth = cell * (groups[slot === Left ? Right : Left] ? 0.5 : 0.8)
            const out = overhang(group.items, item => item.width, horizontalRoom(slot))
            const outer = inwards > 0 ? -out : cell + out
            const reach = fit(group.items, true, cell, depth, 3).thickness
            const left = inwards > 0 ? outer : outer - reach
            let low = 0
            let high = cell
            for (const box of placed) {
                if (box.left >= left + reach || box.right <= left) continue
                if (box.top + box.bottom < cell) low = Math.max(low, box.bottom + Gap)
                else high = Math.min(high, box.top - Gap)
            }
            const fitted = fit(group.items, true, high - low, depth, 3)
            const at = Math.max(low, Math.min(high - fitted.length, (cell - fitted.length) / 2))
            putFitted(group, fitted, at, outer, inwards)
        }

        for (const group of all) {
            if (group.usual) putUsual(group)
        }
        row(TopLeft, 1)
        row(BottomLeft, -1)
        column(Left, 1)
        column(Right, -1)
        if (windows) boxes[Windows] = windowsAtEdge(cell, edge, windows, placed, states[Windows].shrink, tolerance)
        return boxes
    }
}

// The open windows at the screen edge: centred, or beside what is in the way.
function windowsAtEdge(cell, edge, item, placed, shrink, tolerance) {
    const sideDock = edge >= 2
    const depth = across(item, sideDock)
    const near = item.near(depth)
    const from = edge === 0 || edge === 2 ? -near - depth : cell + near
    const wanted = along(item, sideDock)
    const centre = centered(cell, wanted)
    let low = (cell - item.room) / 2
    let high = (cell + item.room) / 2
    // The neighbours, one step along the dock, may hang over the ends of this
    // icon, where nothing but a lifted indicator is.
    const all = !item.pitch ? placed : [].concat(...[-item.pitch, 0, item.pitch].map(step => placed.map(box => sideDock
        ? Object.assign({}, box, { top: box.top + step, bottom: box.bottom + step })
        : Object.assign({}, box, { left: box.left + step, right: box.right + step }))))
    const beside = all.map(box => sideDock ? [box.top, box.bottom, box.left, box.right] : [box.left, box.right, box.top, box.bottom])
        .filter(([start, end, top, bottom]) => Math.min(bottom, from + depth) - Math.max(top, from) > tolerance)
    if (beside.some(([start, end]) => Math.min(end, centre + wanted) - Math.max(start, centre) > (item.thin ? tolerance : 0))) {
        for (const [start, end] of beside) {
            if (start + end < cell) low = Math.max(low, end)
            else high = Math.min(high, start)
        }
        if (item.pitch) {
            // On the icon: within its length, at whole pixels.
            low = Math.ceil(Math.max(low, 0) - 0.001)
            high = Math.floor(Math.min(high, cell) + 0.001)
        }
    }
    const scale = Math.min(1, Math.max(1, high - low) / wanted)
    const length = wanted * scale
    const at = Math.max(low, Math.min(high - length, scale * shrink === 1 ? centered(cell, length) : (cell - length) / 2))
    const thickness = depth * scale
    const start = edge === 0 || edge === 2 ? -item.near(thickness) - thickness : cell + item.near(thickness)
    const box = sideDock ? { left: start, right: start + thickness, top: at, bottom: at + length }
        : { left: at, right: at + length, top: start, bottom: start + thickness }
    return Object.assign(box, { scale: scale * shrink, length: 0, usual: true, atEdge: true })
}

// Last resort for more than the slots can take: everything over the whole
// icon, in the order of the slots. Upright rows of dots and bars get a column
// each, the others share the lines next to them.
function stack(cell, slots, items, states) {
    const boxes = [null, null, null, null, null]
    const order = items.filter(item => item).sort((a, b) => slots[a.kind] - slots[b.kind])
    const put = (item, x, y, scale, length, width, height) => {
        const f = states[item.kind].shrink
        boxes[item.kind] = { left: x, top: y, right: x + width * scale, bottom: y + height * scale,
                             scale: scale * f, length: length / f, usual: false, atEdge: false }
    }
    let left = 0
    for (const item of order.filter(item => item.height > item.width * 1.5)) {
        const scale = Math.min(1, cell / item.height)
        put(item, left, (cell - item.height * scale) / 2, scale, item.height, item.width, item.height)
        left += item.width * scale + Gap
    }
    const rest = order.filter(item => item.height <= item.width * 1.5)
    if (rest.length === 0) return boxes
    const room = cell - left
    const fitted = fit(rest, false, room, cell, 5)
    const s = fitted.scale
    let y = (cell - fitted.thickness) / 2
    fitted.lines.forEach((line, row) => {
        const depth = lineDepth(line, false) * s
        const lengths = fitted.lengths[row]
        let x = left + (room - lengths.reduce((sum, length) => sum + length, (line.length - 1) * Gap) * s) / 2
        line.forEach((item, i) => {
            put(item, x, y + (depth - item.height * s) / 2, s, lengths[i], lengths[i], item.height)
            x += (lengths[i] + Gap) * s
        })
        y += depth + Gap * s
    })
    return boxes
}

/// Brings the arrangement back onto the surface at an end of the dock. All of
/// it moves together, so that nothing meets, but the speaker badge no farther
/// than to the end of its icon, which takes its clicks. What still hangs out
/// then draws in towards the icon with everything else.
///
/// bounds      arrange()'s
/// speaker     the place of the speaker badge, or null
/// start, end  part of the axis along the dock that is on the surface
///
/// Returns { shift, scale, x, y }: along the dock, and then around x, y; null if
/// everything is on the surface, or the icon itself is too far out.
function intoSurface(bounds, speaker, cell, edge, start, end) {
    const upright = edge >= 2
    const from = upright ? bounds.top : bounds.left
    const to = upright ? bounds.bottom : bounds.right
    if (from >= start && to <= end) return null
    const length = Math.min(to - from, cell * 0.6)
    const atStart = from < start
    if (atStart ? start > cell - length : end < length) return null
    let shift = atStart ? start - from : end - to
    let scale = 1
    let fixed = 0
    if (speaker) {
        const near = upright ? speaker.y : speaker.x
        const far = near + (upright ? speaker.height : speaker.width)
        if (atStart) {
            shift = Math.min(shift, Math.max(0, cell - far))
            fixed = Math.min(cell, to + shift)
            scale = Math.min(1, (fixed - start) / (fixed - from - shift))
        } else {
            shift = Math.max(shift, -Math.max(0, near))
            fixed = Math.max(0, from + shift)
            scale = Math.min(1, (end - fixed) / (to + shift - fixed))
        }
    }
    // Across the dock away from the indicators at the screen edge.
    const across = edge === 0 ? Math.min(cell, bounds.bottom) : edge === 1 ? Math.max(0, bounds.top)
        : edge === 2 ? Math.min(cell, bounds.right) : Math.max(0, bounds.left)
    return { shift: shift, scale: scale, x: upright ? across : fixed, y: upright ? fixed : across }
}

function luminance(color) {
    const linear = v => v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
    return 0.2126 * linear(color.r) + 0.7152 * linear(color.g) + 0.0722 * linear(color.b)
}

function contrast(a, b) {
    const levels = [luminance(a), luminance(b)]
    return (Math.max(...levels) + 0.05) / (Math.min(...levels) + 0.05)
}

/// The theme's own color for a text on `fill` where it can be read, else
/// black or white.
function themeInk(preferred, fill, light) {
    return contrast(preferred, fill) >= 3 ? preferred : ink(fill, light)
}

/// Black or white, readable on `fill`. `light` is Kirigami's verdict on the
/// fill, which stands unless the text would be hard to read.
function ink(fill, light) {
    const level = luminance(fill)
    const onBlack = (level + 0.05) / 0.05
    const onWhite = 1.05 / (level + 0.05)
    if (light) return onBlack >= 3 ? "#000000" : "#ffffff"
    return onWhite >= 3 ? "#ffffff" : "#000000"
}
