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

const portalFormat = "application/vnd.portal.filetransfer"

// Every list a source can send, for harmless uses. Not for the Trash: these
// can name other files than the ones being dragged.
//
// unknownKey: the portal did not know the source's transfer key. Qt then
// returns the key itself as a URL, so only the source's own text is left.
function normalizedUrls(drop, unknownKey) {
    let textUrls = typeof drop.text === "string" ? parseUris(drop.text) : []
    if (unknownKey) {
        return textUrls.filter(isLocalFile)
    }
    let mimeUrls = typeof drop.getDataAsString === "function"
        ? parseUris(drop.getDataAsString("text/uri-list")) : []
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

// What a drop would do: "reject", "trash", "open" (files with an app) or "pin".
// The one place that decides, both while hovering and on release.
//
// offer: copyOnly   - the source can only be told "copied", never "moved"
//        urls       - number of URLs
//        launcher   - the first one is a .desktop file
//        trashable  - all are local files that the source gives away, as
//                     vouched for by the file transfer portal and the source
//        copies     - the user asks for a copy (Ctrl)
// dock:  settled    - fully shown; nothing lands on icons still sliding in
//        target     - under the pointer now: "trash", "app", "panel" or "" (outside)
//        highlighted - on release: that target is the one the user was shown
function decide(offer, dock) {
    if (!offer.copyOnly || offer.urls === 0 || !dock.settled || dock.target === "" || !dock.highlighted)
        return "reject"
    if (dock.target === "trash")
        return offer.trashable && !offer.copies ? "trash" : "reject"
    if (offer.launcher)
        return "pin"
    return dock.target === "app" ? "open" : "reject"
}
