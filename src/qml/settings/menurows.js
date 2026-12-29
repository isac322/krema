// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// Places of the rows of a pictured menu (MenuLayout.picture()), counted in
// rows: the height of one entry is 1.

const PADDING = 0.2

function rowHeight(row) {
    return row.kind === "separator" ? 0.32 : row.kind === "title" ? 1.1 : 1
}

/// { y: by key, height, blocks: { group: { y, height } } }. A block goes from
/// the first to the last row of its group, without the separators around it.
function place(rows) {
    const result = { y: {}, blocks: {}, height: 0 }
    let y = PADDING
    for (const row of rows) {
        const height = rowHeight(row)
        result.y[row.key] = y
        if (row.group && row.kind !== "separator") {
            const start = result.blocks[row.group]?.y ?? y
            result.blocks[row.group] = { y: start, height: y + height - start }
        }
        y += height
    }
    result.height = y + PADDING
    return result
}

/// @p rows with at most @p alike of several rows alike, and without what only
/// recently closed apps have: the app in the picture has windows. Of the group
/// @p whole all rows stay.
function shortened(rows, alike, whole) {
    const seen = {}
    const left = rows.filter(row => {
        if (row.closedApp) return whole === "dock"
        if (!row.sample || row.group === whole || row.kind === "separator") return true
        seen[row.group] = (seen[row.group] ?? 0) + 1
        return seen[row.group] <= alike
    })
    // A separator among examples goes with the ones it was between.
    return left.filter((row, index) => row.kind !== "separator" || !row.sample
        || left[index - 1]?.group === row.group && left[index + 1]?.group === row.group && left[index + 1].kind !== "separator")
}

/// On the way from layout @p a to @p b. The menu stands on its lower end, so
/// rows are followed from there. A row that comes in is at its place at once.
function between(a, b, progress) {
    const mix = (from, to) => from + (to - from) * progress
    const height = mix(a.height, b.height)
    const follow = (from, to) => from === undefined ? to - b.height + height
                                                    : height - mix(a.height - from, b.height - to)
    const result = { y: {}, blocks: {}, height: height }
    for (const key in b.y) result.y[key] = follow(a.y[key], b.y[key])
    for (const group in b.blocks) {
        const from = a.blocks[group]
        const to = b.blocks[group]
        result.blocks[group] = { y: follow(from?.y, to.y), height: from ? mix(from.height, to.height) : to.height }
    }
    return result
}

function isSame(a, b) {
    return JSON.stringify(a) === JSON.stringify(b)
}

/// Index in @p all (ids) for @p id, so that it stands among @p shown, a new
/// order of some of them, where it is there. The others keep their places.
function indexAmong(all, shown, id) {
    const rest = all.filter(other => other !== id)
    const place = shown.indexOf(id)
    if (place > 0) return rest.indexOf(shown[place - 1]) + 1
    if (shown.length > 1) return rest.indexOf(shown[1])
    return all.indexOf(id)
}

/// @p list with @p item at @p index.
function movedTo(list, item, index) {
    const rest = list.filter(other => other !== item)
    rest.splice(index, 0, item)
    return rest
}
