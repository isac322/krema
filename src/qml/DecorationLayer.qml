// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0
import "decorationlayout.js" as Layout

// Everything drawn around a dock icon: open windows, notification badge, tray
// status icon, task progress and speaker badge, each in its slot. Covers a
// resting dock item (icon cell plus indicator area) and is scaled along with
// it, in the dock as well as in the miniatures of the settings.
//
// A decoration exists only while it has something to show.
Item {
    id: root

    /// The DecorationSet that is drawn.
    property var look: Decorations
    /// 0 Top, 1 Bottom, 2 Left, 3 Right.
    property int edge: 1
    property real iconSize: 48
    property real iconScale: 1.0
    property real spacing: 4
    property real maxZoom: 1.0
    /// The display scale is fractional, or not known.
    property bool fractionalScale: true
    /// Thickness of the indicator area between the icon cell and the edge.
    property real indicatorSpace: 4 + Kirigami.Units.smallSpacing

    /// Part of the indicator area, from its outer side, that the panel's border
    /// takes. An indicator that has no room left moves over the icon.
    property real borderReach: 0

    // --- What there is to show ---
    /// Open windows; 0 shows nothing.
    property int windows: 0
    property bool active: false
    property bool minimized: false
    /// "Dot color" attention animation on the open windows.
    property bool attention: false
    property real blinkOpacity: 1.0

    property int badgeCount: 0
    /// 0 none, 1 unread messages, 2 mention.
    property int chatState: 0
    /// The application calls for attention.
    property bool urgent: false
    /// The count itself is a mention.
    property bool mention: false

    property string statusIcon
    /// The status icon is a call for attention.
    property bool statusUrgent: false

    property bool progressVisible: false
    property int progress: 0

    /// 0 none, 1 playing, 2 muted.
    property int audio: 0
    property string audioName
    /// The speaker badge is a button, not a picture of one.
    property bool audioInteractive: false
    signal audioPressed()

    // --- Room on the screen ---
    /// How far something may hang over the icon at the highest zoom: towards the
    /// screen edge, and away from it.
    property real edgeRoom: Infinity
    property real awayRoom: Infinity
    /// Part of the layer inside the surface along the dock, in layer
    /// coordinates.
    property real visibleStart: -Infinity
    property real visibleEnd: Infinity
    /// Distance between neighbouring window indicators at the current zoom; one
    /// that is longer shrinks. Moves only: `_arrangement` must not follow the
    /// zoom.
    property real pitch: Infinity
    /// Scale of the open windows at the screen edge, measured from the icon:
    /// they fill no more than the indicator area under a strongly zoomed icon.
    property real indicatorScale: 1
    /// Shift of an animated icon, which everything but the open windows at the
    /// screen edge follows.
    property real liftX: 0
    property real liftY: 0
    /// Something may have to move to stay inside the visible part.
    readonly property bool overhanging: _arrangement.overhangs

    /// Longest a row of dots along the dock may get.
    property real dotRoom: Infinity

    // --- Miniatures only ---
    /// Pixels drawn per unit, where the layer is shown enlarged.
    property real detail: 1
    property color dotInk: Kirigami.Theme.textColor
    property real dotOpacity: minimized ? 0.4 : 0.8
    property real minimumDot: 0
    property color dotHalo: "transparent"

    readonly property bool vertical: edge >= 2
    readonly property real cellX: edge === 2 ? indicatorSpace : 0
    readonly property real cellY: edge === 0 ? indicatorSpace : 0

    // What the notification badge shows.
    readonly property bool _countShown: badgeCount > 0 && look.badge.style !== Decoration.Urgent
    readonly property bool _badgeShown: look.badge.shown && (_countShown || urgent
        || (badgeCount === 0 && (chatState === 2 || (chatState === 1 && look.badge.style !== Decoration.Urgent))))
    readonly property bool badgeIsDot: look.badge.style === Decoration.Dot || !_countShown
    readonly property color badgeFill: {
        if (chatState === 2 || mention) return Kirigami.Theme.negativeTextColor
        if (chatState === 1) return Kirigami.Theme.linkColor
        return look.badge.backgroundColor.length > 0 ? look.badge.backgroundColor : Kirigami.Theme.highlightColor
    }
    readonly property bool _badgeIsAccent: chatState === 0 && !mention && look.badge.backgroundColor.length === 0

    /// The loaded decoration of a kind, or null.
    function decorationItem(kind) {
        const loader = _loader(kind)
        return loader.visible ? loader.item : null
    }
    /// Its bounds in layer coordinates, or null.
    function decorationRect(kind) {
        const loader = _loader(kind)
        // mapFromItem() alone is not observable.
        const moves = [loader.x, loader.y, loader.width, loader.height, loader.scale, indicatorScale, _fitScale, _fitX, _fitY, liftX, liftY]
        return loader.visible && loader.item ? mapFromItem(loader, 0, 0, loader.width, loader.height) : null
    }
    /// Whether @p point is on the speaker badge.
    function audioAt(point) {
        // Also while it fades out: a click must not reach the application then.
        return audioLoader.visible && audioLoader.contains(audioLoader.mapFromItem(root, point.x, point.y))
    }

    function _loader(kind) {
        if (kind === Decoration.Windows && windowsLoader.place.simple) return simpleWindows
        if (kind === Decoration.Progress && progressLoader.place.simple) return simpleProgress
        return [windowsLoader, badgeLoader, statusLoader, progressLoader, audioLoader][kind]
    }

    // --- Slots ---
    readonly property var _slots: {
        const badge = look.badge.slot
        return [look.windows, look.badge, look.status, look.progress, look.audio].map((decoration, kind) =>
            Layout.resolveSlot(kind, decoration.slot, edge, badge))
    }
    // Slots any icon of the dock may use: neighbours share the gap.
    readonly property var _usedSlots: {
        const used = new Array(9).fill(false)
        const decorations = [look.windows, look.badge, look.status, look.progress, look.audio]
        decorations.forEach((decoration, kind) => { if (decoration.shown) used[_slots[kind]] = true })
        return used
    }
    readonly property bool _windowsAtEdge: _slots[Decoration.Windows] === Layout.edgeSlot(edge)
    function _upright(kind) {
        return Layout.isUpright(_slots[kind])
    }

    // Simpler forms for when there is no room for a readable number.
    readonly property var _simpleWindows: ({ size: 1, background: Decoration.NoBackground, backgroundColor: "",
                                             contentColor: look.windows.contentColor })
    readonly property var _simpleProgress: ({ size: 1, background: Decoration.Pill, backgroundColor: "",
                                              contentColor: look.progress.backgroundColor })
    readonly property real _simpleBadgeSize: Math.round(iconSize * 0.18)

    // Distance between the icon and an indicator of this depth at the edge.
    function _dotsNear(depth) {
        return Math.min(_restNear(depth), _borderNear(depth))
    }
    function _restNear(depth) {
        // Follows the visible icon when the icon scale leaves padding inside
        // its cell.
        return Math.round((indicatorSpace - depth) / 2) - iconSize * (1.0 - iconScale) / 2.0
    }
    // Inside the border and the indicator area.
    function _borderNear(depth) {
        return indicatorSpace - borderReach - depth
    }
    // The border pushes the dots towards the icon.
    readonly property bool _dotsLifted: {
        if (borderReach <= 0 || !_windowsAtEdge) return false
        const depth = windowsLoader.item?.row?.across ?? 0
        return _borderNear(depth) < _restNear(depth)
    }

    // How far something may reach out of the cell along the dock: not over the
    // neighbour's edge, nor to its middle where it does not make room for the
    // largest zoom. The same for every zoom style and dock length, so that the
    // arrangement stays while the dock zooms.
    readonly property real _sideRoom: {
        const zoom = Math.max(1, maxZoom)
        return Math.max(0, Math.min(spacing / zoom, (iconSize + spacing) / zoom - iconSize / 2 - 1))
    }

    readonly property var _arrangement: {
        const items = [null, null, null, null, null]
        // What the loaders hold, which lags behind a change of style. Reading
        // anything that depends on the arrangement would be a loop.
        const windowsItem = windowsLoader.item
        const smallest = (share, least) => Math.max(least, iconSize * share * 0.6)
        if (windowsItem) {
            const upright = _upright(Decoration.Windows)
            // Past double size, indicators move closer to the icon.
            const reach = maxZoom > 2 ? 0 : 1
            const dots = (row, bare) => ({ width: upright ? row.across : row.along, height: upright ? row.along : row.across,
                                           least: Layout.leastScale(row.dot, 2.5), thin: bare })
            const simple = dots(Layout.dotRow(Math.min(windows, 3), Math.max(minimumDot, active ? 4 : 3),
                                              Kirigami.Units.smallSpacing, false, _windowsAtEdge ? dotRoom : Infinity), true)
            if (windowsItem.naturalWidth !== undefined) {
                const margin = windowsItem.edgeMargin
                const space = indicatorSpace
                items[0] = { width: windowsItem.naturalWidth, height: windowsItem.implicitHeight,
                             least: Layout.leastScale(windowsItem.implicitHeight, 11), simple: simple,
                             near: depth => Math.min(space - margin - depth, _borderNear(depth)), room: iconSize + spacing - 1, reach: reach }
            } else {
                const bare = look.windows.background === Decoration.NoBackground
                items[0] = Object.assign(dots(windowsItem.row, bare), { near: _dotsNear, room: Infinity, reach: reach,
                                                             pitch: _dotsLifted ? iconSize + spacing : 0 })
                if (!bare || look.windows.size > 1) items[0].simple = simple
            }
        }
        const badge = badgeLoader.item
        if (badge) {
            items[1] = { width: badge.naturalWidth, height: badge.naturalHeight,
                         least: Layout.leastScale(badge.naturalHeight, badgeIsDot ? smallest(0.18, 3.5) : smallest(0.38, 11)) }
            if (!badgeIsDot) items[1].simple = { width: _simpleBadgeSize, height: _simpleBadgeSize, least: Layout.leastScale(_simpleBadgeSize, 3.5) }
        }
        const status = statusLoader.item
        if (status) items[2] = { width: status.width, height: status.height, least: Layout.leastScale(status.width, smallest(0.28, 7)) }
        const progress = progressLoader.item
        if (progress) {
            const upright = _upright(Decoration.Progress)
            const bar = thickness => ({ width: upright ? thickness : iconSize * 0.8, height: upright ? iconSize * 0.8 : thickness,
                                        least: Layout.leastScale(thickness, 2), shortest: Math.max(6, iconSize * 0.25), still: true })
            items[3] = progress.thickness !== undefined ? bar(progress.thickness)
                : { width: progress.naturalWidth, height: progress.naturalHeight,
                    least: Layout.leastScale(progress.naturalHeight, smallest(0.3, 11)), simple: bar(3) }
        }
        const audioItem = audioLoader.item
        if (audioItem) {
            items[4] = { width: audioItem.width, height: audioItem.height,
                         least: Layout.leastScale(audioItem.width, smallest(0.38, 7)), still: true }
        }
        return Layout.arrange(iconSize, edge, _slots, items, _usedSlots, _sideRoom, Math.max(1, maxZoom), edgeRoom, awayRoom)
    }
    readonly property var _nowhere: ({ x: 0, y: 0, width: 0, height: 0, scale: 1, length: 0, simple: false, atEdge: false })
    function _place(kind) {
        return _arrangement.places[kind] ?? _nowhere
    }

    // At an end of the dock, what would leave the surface comes back inside.
    readonly property var _fit: overhanging && _arrangement.bounds
        ? Layout.intoSurface(_arrangement.bounds, _arrangement.places[Decoration.Audio], iconSize, edge, visibleStart, visibleEnd) : null
    readonly property real _shiftX: vertical ? 0 : _fit?.shift ?? 0
    readonly property real _shiftY: vertical ? _fit?.shift ?? 0 : 0
    readonly property real _fitScale: _fit?.scale ?? 1
    // What stays in place when everything draws in.
    readonly property real _fitX: cellX + (_fit?.x ?? 0)
    readonly property real _fitY: cellY + (_fit?.y ?? 0)

    component DecorationLoader: Loader {
        required property int kind
        readonly property var place: root._place(kind)
        property real pivotX: root._fitX
        property real pivotY: root._fitY
        property real pivotScale: root._fitScale

        visible: active
        transformOrigin: Item.TopLeft
        scale: place.scale
        // A derived component's list would come on top of this one.
        transform: [
            Scale {
                origin.x: pivotX - x
                origin.y: pivotY - y
                xScale: pivotScale
                yScale: pivotScale
            },
            Translate {
                x: place.atEdge ? 0 : root.liftX
                y: place.atEdge ? 0 : root.liftY
            }
        ]
        x: root.cellX + place.x + root._shiftX
        y: root.cellY + place.y + root._shiftY
    }

    // The open windows. At the screen edge they stay there, and shrink where
    // zoomed neighbours do not make room.
    component WindowsLoader: DecorationLoader {
        kind: Decoration.Windows
        z: 1

        readonly property real _squeeze: !place.atEdge ? 1
            : Math.min(1, root.pitch / Math.max(1, root.vertical ? place.height : place.width))
        readonly property real _freeX: (1 - _squeeze) * place.width
        readonly property real _freeY: (1 - _squeeze) * place.height

        scale: place.scale * _squeeze
        x: root.cellX + place.x + (root.vertical && place.atEdge ? (root.edge === 3 ? _freeX : 0) : _freeX / 2 + root._shiftX)
        y: root.cellY + place.y + (!root.vertical && place.atEdge ? (root.edge === 1 ? _freeY : 0) : _freeY / 2 + root._shiftY)
        // At the edge: the middle of the indicator, on the icon's side.
        pivotX: !place.atEdge ? root._fitX : root.vertical ? (root.edge === 2 ? root.cellX : root.iconSize)
            : root.cellX + place.x + place.width / 2
        pivotY: !place.atEdge ? root._fitY : root.vertical ? root.cellY + place.y + place.height / 2
            : root.edge === 0 ? root.cellY : root.iconSize
        pivotScale: place.atEdge ? root.indicatorScale : root._fitScale
    }

    DecorationLoader {
        id: progressLoader
        kind: Decoration.Progress
        active: root.progressVisible && root.look.progress.shown
        visible: active && !place.simple
        sourceComponent: root.look.progress.style === Decoration.Bar ? progressBar : progressNumber
    }
    DecorationLoader {
        id: simpleProgress
        kind: Decoration.Progress
        active: progressLoader.active && place.simple
        sourceComponent: ProgressIndicator {
            objectName: "progressBar"
            look: root._simpleProgress
            progress: root.progress
            upright: root._upright(Decoration.Progress)
            length: root._place(Decoration.Progress).length
        }
    }
    Component {
        id: progressBar
        ProgressIndicator {
            objectName: "progressBar"
            look: root.look.progress
            progress: root.progress
            upright: root._upright(Decoration.Progress)
            length: root._place(Decoration.Progress).length
        }
    }
    Component {
        id: progressNumber
        CountBadge {
            objectName: "progressNumber"
            look: root.look.progress
            baseSize: root.iconSize * 0.3
            detail: root.detail
            maxZoom: root.maxZoom
            fieldText: root.fractionalScale
            text: i18nc("@label task progress in percent", "%1%", root.progress)
            fill: look.backgroundColor.length > 0 ? look.backgroundColor : Kirigami.Theme.highlightColor
            ink: {
                const light = Kirigami.ColorUtils.brightnessForColor(fill) === Kirigami.ColorUtils.Light
                return look.backgroundColor.length > 0 ? Layout.ink(fill, light)
                    : Layout.themeInk(Kirigami.Theme.highlightedTextColor, fill, light)
            }
        }
    }

    WindowsLoader {
        id: windowsLoader
        objectName: "windows"
        active: root.windows > 0 && root.look.windows.shown
        visible: active && !place.simple
        sourceComponent: root.look.windows.style === Decoration.Number ? windowCount : windowDots
    }
    WindowsLoader {
        id: simpleWindows
        active: windowsLoader.active && place.simple
        sourceComponent: WindowDots {
            look: root._simpleWindows
            count: Math.min(root.windows, 3)
            upright: root._upright(Decoration.Windows)
            active: root.active
            minimized: root.minimized
            attention: root.attention
            blinkOpacity: root.blinkOpacity
            outlined: !root._place(Decoration.Windows).atEdge || root._dotsLifted
            ink: root.dotInk
            restingOpacity: root.dotOpacity
            minimumDot: root.minimumDot
            halo: root.dotHalo
            room: root._windowsAtEdge ? root.dotRoom : Infinity
        }
    }
    Component {
        id: windowDots

        WindowDots {
            look: root.look.windows
            count: Math.min(root.windows, 3)
            upright: root._upright(Decoration.Windows)
            active: root.active
            minimized: root.minimized
            attention: root.attention
            blinkOpacity: root.blinkOpacity
            outlined: (!root._place(Decoration.Windows).atEdge || root._dotsLifted) && look.background === Decoration.NoBackground
            ink: root.dotInk
            restingOpacity: root.dotOpacity
            minimumDot: root.minimumDot
            halo: root.dotHalo
            room: root._windowsAtEdge ? root.dotRoom : Infinity
        }
    }

    Component {
        id: windowCount

        WindowCount {
            objectName: "windowCount"
            look: root.look.windows
            count: root.windows
            active: root.active
            minimized: root.minimized
            attention: root.attention
            blinkOpacity: root.blinkOpacity
            iconSize: root.iconSize
            iconScale: root.iconScale
            indicatorSpace: root.indicatorSpace
        }
    }

    DecorationLoader {
        id: badgeLoader

        kind: Decoration.Badge
        z: 2
        active: root._badgeShown
        sourceComponent: CountBadge {
            objectName: "badge"
            look: root.look.badge
            baseSize: root.iconSize * (isDot ? 0.18 : 0.38)
            isDot: root.badgeIsDot
            simpleSize: root._place(Decoration.Badge).simple ? root._simpleBadgeSize : 0
            detail: root.detail
            maxZoom: root.maxZoom
            fieldText: root.fractionalScale
            text: root.badgeCount > 99 ? "99+" : root.badgeCount
            fill: root.badgeFill
            ink: root._badgeIsAccent ? Kirigami.Theme.highlightedTextColor
                : Layout.ink(fill, Kirigami.ColorUtils.brightnessForColor(fill) === Kirigami.ColorUtils.Light)
        }
    }

    DecorationLoader {
        id: statusLoader

        kind: Decoration.Status
        z: 3
        active: root.statusIcon.length > 0 && root.look.status.shown
            && (root.statusUrgent || root.look.status.style !== Decoration.Urgent)
        sourceComponent: StatusIcon {
            objectName: "sniBadgeIcon"
            look: root.look.status
            cell: root.iconSize
            maxScale: Math.max(root.maxZoom, root.detail)
            source: root.statusIcon
        }
    }

    // --- Speaker badge: the only part that knows about audio ---
    DecorationLoader {
        id: audioLoader

        // It keeps its last look while it fades out.
        property int shownAudio: 0
        readonly property int audio: root.audio
        onAudioChanged: if (audio !== 0) shownAudio = audio
        Component.onCompleted: shownAudio = audio

        objectName: "audioBadge"
        kind: Decoration.Audio
        z: 2
        active: root.look.audio.shown && (audio !== 0 || opacity > 0)
        opacity: 0
        visible: active && opacity > 0

        states: State {
            name: "shown"
            when: audioLoader.audio !== 0
            PropertyChanges { audioLoader.opacity: 1 }
        }
        transitions: [
            Transition {
                to: "shown"
                NumberAnimation { property: "opacity"; duration: Kirigami.Units.shortDuration }
            },
            Transition {
                from: "shown"
                SequentialAnimation {
                    // Players drop their stream between tracks: do not blink.
                    PauseAnimation { duration: 800 }
                    NumberAnimation { property: "opacity"; duration: Kirigami.Units.shortDuration }
                }
            }
        ]

        sourceComponent: SpeakerBadge {
            look: root.look.audio
            iconWidth: root.iconSize
            maxScale: Math.max(root.maxZoom, root.detail)
            muted: audioLoader.shownAudio === 2
            Accessible.ignored: !root.audioInteractive
            Accessible.role: Accessible.Button
            Accessible.name: root.audio === 2 ? i18nc("@action:button sound of an app", "Unmute %1", root.audioName) : i18nc("@action:button sound of an app", "Mute %1", root.audioName)
            Accessible.onPressAction: root.audioPressed()
        }
    }
}
