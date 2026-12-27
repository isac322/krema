// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

function hasScheme(uri) {
    return /^[A-Za-z][A-Za-z0-9+.-]*:/.test(String(uri))
}

function parseUris(data) {
    return (data || "").split(/\r\n|\n|\r/).map(line => line.trim())
        .filter(hasScheme).map(uri => Qt.resolvedUrl(uri))
}

// The URLs of a drop. `awaitListed` returns the source's own list
// (DragFiles.awaitUrls()) and may block for a moment, so ask only if needed.
//
// Qt 6.12.0 and 6.12.1 give the document portal 10 ms to name the dragged files.
// Without an answer, drop.urls and "text/uri-list" hold the portal's transfer key
// instead of URLs. A key has no scheme. KIO would open it as a web address.
function normalizedUrls(drop, awaitListed) {
    const urls = drop.hasUrls ? Array.from(drop.urls || []) : []
    if (urls.length > 0 && urls.every(hasScheme))
        return urls
    const listed = awaitListed()
    if (listed.length > 0)
        return Array.from(listed)
    const mimeUrls = typeof drop.getDataAsString === "function"
        ? parseUris(drop.getDataAsString("text/uri-list")) : []
    return mimeUrls.length > 0 ? mimeUrls : parseUris(drop.text)
}

// Whether the user and the source agree to "copied", the only answer the dock
// gives (see DockView::keepDragCopyOnly()). Shift asks for a move by the source.
function hearsCopy(offer) {
    return offer.copy && !(offer.move && (offer.modifiers & Qt.ShiftModifier))
}

// What a drop would do: "reject", "trash", "open" (files with an app) or "pin".
// The one place that decides, while hovering and on release.
//
// offer: copy, move  - actions the source offers
//        files       - carries files, judged by its formats
//        modifiers   - keys held
//        urls        - number of URLs     (1 until they are read)
//        launcher    - a .desktop file    (true until they are read)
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
