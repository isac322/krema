// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

function parseUris(data) {
    if (!data) {
        return []
    }

    let urls = []
    let lines = data.split(/\r\n|\n|\r/)
    for (let i = 0; i < lines.length; i++) {
        let uri = lines[i].trim()
        if (!uri || uri[0] === "#"
                || !/^[A-Za-z][A-Za-z0-9+.-]*:/.test(uri)) {
            continue
        }
        urls.push(Qt.resolvedUrl(uri))
    }
    return urls
}

function isLocalFile(url) {
    return String(url).toLowerCase().indexOf("file:") === 0
}

function isPortalTransferToken(url) {
    // Qt's portal transfer key is exposed as an HTTP URL with an opaque,
    // dotless host containing an underscore (the exact prefix is not stable
    // across desktop environments).
    return /^https?:\/\/[A-Za-z0-9-]+_[A-Za-z0-9_-]+(?:[/?#].*)?$/.test(String(url))
}

function normalizedUrls(drop) {
    let mimeUrls = typeof drop.getDataAsString === "function"
        ? parseUris(drop.getDataAsString("text/uri-list")) : []
    let textUrls = typeof drop.text === "string" ? parseUris(drop.text) : []
    let mimeTokensOnly = mimeUrls.length > 0 && mimeUrls.every(isPortalTransferToken)
    let fallback = mimeUrls.length > 0 ? mimeUrls : textUrls
    if (mimeTokensOnly && textUrls.some(isLocalFile)) {
        fallback = textUrls
    }
    if (!drop.hasUrls || !drop.urls || drop.urls.length === 0) {
        return fallback
    }

    let urls = []
    for (let i = 0; i < drop.urls.length; i++) {
        urls.push(drop.urls[i])
    }

    // Qt's Wayland portal can replace a local file URL with a synthetic HTTP
    // transfer URL when portal access fails. Its independent text payload can
    // still carry the original local file URI in that case.
    let hasLocalFallback = fallback.some(isLocalFile)
    let portalTokensOnly = urls.length > 0 && urls.every(isPortalTransferToken)
    if (hasLocalFallback && portalTokensOnly) {
        return fallback
    }
    return urls
}

// Whether the source is certain to hear "copied". A source that hears "moved"
// may delete its files, and the compositor picks Move when nothing else is
// offered or Shift is held.
function hearsCopy(offer) {
    return offer.copy && !(offer.move && (offer.modifiers & Qt.ShiftModifier))
}

// What a drop would do: "reject", "trash", "open" (files with an app) or "pin".
// The one place that decides, while hovering and on release.
//
// offer: copy, move  - actions the source offers
//        files       - carries files, judged by its formats
//        modifiers   - keys held
//        urls        - number of URLs     (hovering: 1, nothing is read yet)
//        launcher    - a .desktop file    (hovering: true, it could be one)
// dock:  settled     - fully shown; nothing lands on icons still sliding in
//        target      - under the pointer now: "trash", "app", "panel" or "" (outside)
//        highlighted - on release: that target is the one the user was shown
function decide(offer, dock) {
    if (!hearsCopy(offer) || offer.urls === 0 || !dock.settled || dock.target === "" || !dock.highlighted)
        return "reject"
    if (dock.target === "trash") {
        // Ctrl asks for a copy, Alt for a link, and without Move the source
        // does not give its files away.
        const keeps = offer.modifiers & (Qt.ControlModifier | Qt.AltModifier)
        return offer.files && offer.move && !keeps ? "trash" : "reject"
    }
    if (offer.launcher)
        return "pin"
    return dock.target === "app" ? "open" : "reject"
}

// The source's own list of what is dragged, "" if it sends none. Only to check
// the text/uri-list against, never to act on.
function originalList(drop) {
    const format = ["application/x-kde4-urilist", "text/plain;charset=utf-8", "text/plain"]
        .find(name => drop.formats.some(format => format === name))
    return format ? drop.getDataAsString(format) : ""
}
