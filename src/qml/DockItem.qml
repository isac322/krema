// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * A single dock item (app icon + indicator).
 *
 * Handles parabolic zoom calculation and displays the application icon
 * with status indicators beneath.
 */
DockCell {
    id: dockItem

    // Properties set by the Repeater delegate
    required property int index
    required property var model
    /// DockItemSource.kind() of an item that is neither a task nor Trash, else empty.
    readonly property string extraKind: model.ExtraKind ?? ""
    /// A closed app: stands anywhere among the running ones.
    readonly property bool isRecent: extraKind === "recent"
    readonly property bool movable: extraKind === "" || (model.CanReorder ?? false)
    /// Drawn in place of the icon, see DockIcon.face.
    readonly property url face: model.Face ?? ""
    readonly property bool isTrash: model.IsTrash ?? false
    /// One of the user's folders, which opens and takes files.
    readonly property bool isFolder: model.IsFolder ?? false

    // Display name for tooltip (readable by parent)
    readonly property string displayName: model.display || ""

    // Accessible description for screen readers (state summary)
    readonly property string accessibleDescription: {
        let parts = []
        if (isTrash) parts.push(DockModel.trash.empty ? i18nc("@info trash state", "Empty") : i18nc("@info trash state", "Contains items"))
        if (extraKind === "stack") parts.push(isFolder ? i18nc("@info kind of dock item", "Folder") : i18nc("@info kind of dock item", "File"))
        if (DockModel.isPinned(index)) parts.push(i18nc("@info state of an app in the dock", "Pinned"))
        if (isRecent) parts.push(i18nc("@info state of an app in the dock", "Recently closed"))
        if (model.IsActive) parts.push(i18nc("@info state of an app in the dock", "Active"))
        if (model.IsMinimized || extraKind === "window") parts.push(i18nc("@info state of an app in the dock", "Minimized"))
        // A lone window is announced only where the dock shows its count.
        if (_windowCount > (_countsWindows ? 0 : 1))
            parts.push(i18np("%1 window", "%1 windows", _windowCount))
        if (launching) parts.push(i18nc("@info state of an app in the dock", "Starting"))
        if (_isDemandingAttention) parts.push(i18nc("@info state of an app in the dock", "Attention requested"))
        if (_badgeCount > 0) {
            parts.push(i18np("%1 notification", "%1 notifications", _badgeCount))
        } else if (_chatUnreadState === 2) {
            parts.push(i18nc("@info state of an app in the dock", "Mention notification"))
        } else if (_chatUnreadState === 1) {
            parts.push(i18nc("@info state of an app in the dock", "Unread messages"))
        }
        if (_sniToolTipTitle.length > 0 && _sniToolTipTitle !== displayName)
            parts.push(_sniToolTipTitle)
        if (_sniToolTipSubTitle.length > 0)
            parts.push(_sniToolTipSubTitle)
        if (_audioState !== 0)
            parts.push(_audioState === 2 ? i18nc("@info state of an app in the dock", "Audio muted") : i18nc("@info state of an app in the dock", "Playing audio"))
        return parts.join(", ")
    }

    // Keyboard focus state (set by main.qml during keyboard navigation)
    property bool isKeyboardFocused: false

    Accessible.role: Accessible.Button
    // Only the empty place of a window that is open again.
    readonly property bool leaving: model.Leaving ?? false
    Accessible.ignored: leaving
    Accessible.name: displayName
    Accessible.description: accessibleDescription
    Accessible.focusable: true
    Accessible.focused: isKeyboardFocused
    Accessible.onPressAction: DockActions.activate(index)

    // Launcher URL of this item's app, the key for LauncherEntryTracker (Unity API)
    readonly property url _launcherUrl: model.LauncherUrlWithoutIcon ?? ""

    // Unity LauncherEntry state (count, progress, urgent) sent by the app over D-Bus
    readonly property bool _launcherCountVisible: {
        let _rev = LauncherEntryTracker.revision  // reactive dependency
        return LauncherEntryTracker.countVisible(_launcherUrl)
    }
    readonly property int _launcherCount: {
        let _rev = LauncherEntryTracker.revision  // reactive dependency
        return LauncherEntryTracker.count(_launcherUrl)
    }
    readonly property bool _launcherUrgent: {
        let _rev = LauncherEntryTracker.revision  // reactive dependency
        return LauncherEntryTracker.urgent(_launcherUrl)
    }
    readonly property bool _progressVisible: {
        let _rev = LauncherEntryTracker.revision  // reactive dependency
        return LauncherEntryTracker.progressVisible(_launcherUrl)
    }
    readonly property int _progress: {
        let _rev = LauncherEntryTracker.revision  // reactive dependency
        return LauncherEntryTracker.progress(_launcherUrl)
    }

    // Desktop entry name for notification and chat lookup (e.g. "slack").
    readonly property string _appId: {
        let _dep = model.display  // reactive dependency on model data
        return DockModel.appId(index)
    }
    readonly property bool _sniAttentionActive: {
        let _rev = NotificationTracker.revision
        return _appId.length > 0 && NotificationTracker.sniNeedsAttention(_appId)
    }
    readonly property string _sniAttentionIconName: {
        let _rev = NotificationTracker.revision
        return _appId.length > 0 ? NotificationTracker.sniAttentionIconName(_appId) : ""
    }
    readonly property string _sniOverlayIconName: {
        let _rev = NotificationTracker.revision
        return _appId.length > 0 ? NotificationTracker.sniOverlayIconName(_appId) : ""
    }
    readonly property string _sniToolTipTitle: {
        let _rev = NotificationTracker.revision
        return _appId.length > 0 ? NotificationTracker.sniToolTipTitle(_appId) : ""
    }
    readonly property string _sniToolTipSubTitle: {
        let _rev = NotificationTracker.revision
        return _appId.length > 0 ? NotificationTracker.sniToolTipSubTitle(_appId) : ""
    }

    readonly property bool _isSlackApp: {
        let _id = _appId.trim().toLowerCase()
        if (_id.endsWith(".desktop"))
            _id = _id.slice(0, -8)
        return _id === "slack" || _id === "com.slack.slack" || _id === "com.slack"
    }
    readonly property bool _isDiscordOrVesktopApp: {
        let _id = _appId.trim().toLowerCase()
        if (_id.endsWith(".desktop"))
            _id = _id.slice(0, -8)
        return _id === "discord" || _id === "com.discordapp.discord" || _id === "com.discord.app"
            || _id === "vesktop" || _id === "dev.vencord.vesktop" || _id === "dev.vencord"
    }
    // Chat state is supplied by both grouped task data and SNI adapters.
    // Slack uses its SNI tray item (IconPixmap + ToolTip) as its sole authority.
    // Adapter state is read only while Plasma allows application badges.
    readonly property int _chatUnreadState: {
        let _taskRev = DockModel.chatStateRevision
        let _sniRev = NotificationTracker.revision
        if (_appId.length === 0 || !NotificationTracker.badgesEnabled(_appId))
            return 0
        if (_isSlackApp)
            return NotificationTracker.sniChatUnreadState(_appId)
        return Math.max(DockModel.taskChatUnreadState(index),
                        NotificationTracker.sniChatUnreadState(_appId))
    }
    readonly property int _chatMentionCount: {
        let _taskRev = DockModel.chatStateRevision
        let _sniRev = NotificationTracker.revision
        if (_appId.length === 0 || !NotificationTracker.badgesEnabled(_appId))
            return 0
        if (_isSlackApp)
            return NotificationTracker.sniChatMentionCount(_appId)
        return Math.max(DockModel.taskChatMentionCount(index),
                        NotificationTracker.sniChatMentionCount(_appId))
    }

    // Speaker badge (AppMedia.AudioIndicator): 0=none, 1=playing, 2=muted
    readonly property int _audioState: {
        const revision = DockModel.media.revision // re-evaluates the calls below
        return Decorations.audio.shown
            ? DockModel.media.audioIndicator(DockModel.windowIds(index), DockModel.launcherUrl(index)) : 0
    }

    /// Whether @p point (of this item, see pointAt()) is on the speaker badge,
    /// also while it fades out: a click must not reach the application then.
    /// main.qml routes clicks; the badge itself takes no input.
    function badgeAt(point) {
        return decorations.audioAt(point)
    }

    /// Mute or unmute the application. False when there is nothing to mute.
    function toggleMute() {
        if (_audioState === 0) return false
        const message = _audioState === 2 ? i18n("Audio unmuted") : i18nc("@info state of an app in the dock", "Audio muted")
        DockModel.media.toggleMute(DockModel.windowIds(index), DockModel.launcherUrl(index))
        Accessible.announce(message, Accessible.Polite)
        return true
    }

    // === Persistent notification and chat badge ===
    // Sources: Slack SNI tooltip count (sole authority for Slack), LauncherEntry count, chat mention count, fd.o unread count.
    readonly property int _badgeCount: {
        let _rev = NotificationTracker.revision  // reactive dependency
        // 1st: LauncherEntry (Unity API) — exact count from the app
        if (_launcherCountVisible)
            return _launcherCount
        // 2nd: Chat adapter — positive mention count from the app (sole fallback for Slack)
        if (_chatMentionCount > 0 || _isSlackApp)
            return _chatMentionCount
        // 3rd: WatchedNotifications — unread notification count
        if (_appId.length > 0 && NotificationTracker.badgesEnabled(_appId)) {
            let n = NotificationTracker.unreadCount(_appId)
            if (n > 0) return n
        }
        return 0
    }
    // === Notification (transient attention) ===
    // Sources: Window.IsDemandingAttention, LauncherEntry urgent, SNI NeedsAttention, badgeCount increase

    // → _triggerAttention() → auto-stops after attentionAnimationDuration. Suppressed by DND.
    //
    // API support matrix:
    //   fd.o RegisterWatcher: notification(badge↑→animation) + badge count + clear(focus/menu/SNI)
    //   Portal: transparent (routed to fd.o)
    //   SNI: notification(NeedsAttention→animation) + clear(→Active clears fd.o)
    //   LauncherEntry: count→badge (app-managed) + notification(urgent→animation) + progress bar
    //   Window: notification(IsDemandingAttention→animation)
    //   DND: suppresses notification animation (badge persists)
    // Attention condition (Plasma-compatible: IsDemandingAttention OR LauncherEntry urgent OR SNI NeedsAttention)
    readonly property bool _isDemandingAttention: {
        let _rev = NotificationTracker.revision  // reactive dependency
        return (model.IsDemandingAttention ?? false)
            || _launcherUrgent
            || (_appId.length > 0 && NotificationTracker.sniNeedsAttention(_appId))
    }

    // Timed attention animation state — triggers on new attention events, auto-clears after duration
    property bool _animationActive: false
    property int _prevBadgeCount: 0

    function _triggerAttention() {
        if (NotificationTracker.dndActive) return
        _animationActive = true
        let dur = DockSettings.attentionAnimationDuration
        if (dur > 0) {
            attentionTimer.interval = dur * 1000
            attentionTimer.restart()
        }
    }

    Timer {
        id: attentionTimer
        onTriggered: dockItem._animationActive = false
    }

    // The dock is shown for this app. Usually its animation is playing already;
    // after Do Not Disturb this is what starts it.
    readonly property bool _revealedForThis: {
        let _apps = DockVisibility.attentionApps // reactive dependency
        return DockVisibility.isAttentionPending(_launcherUrl, _appId)
    }
    on_RevealedForThisChanged: if (_revealedForThis) _triggerAttention()

    // Attention waits for the final launch bounce cycle as well as launching.
    readonly property bool _showAttentionAnim:
        _animationActive && !launching && !bounceAnim.running && DockSettings.attentionAnimation > 0
        && !NotificationTracker.dndActive

    readonly property int _attentionType: DockSettings.attentionAnimation

    // --- Notification → animation debug logging ---
    on_BadgeCountChanged: {
        console.log("[NOTIF-TRACE] '" + displayName + "' appId=" + _appId
                    + " badgeCount=" + _badgeCount)
        if (_badgeCount > _prevBadgeCount) {
            _triggerAttention()
        }
        _prevBadgeCount = _badgeCount
    }
    on_IsDemandingAttentionChanged: {
        console.log("[NOTIF-TRACE] '" + displayName + "' appId=" + _appId
                    + " isDemandingAttention=" + _isDemandingAttention
                    + " | model.IsDemandingAttention=" + (model.IsDemandingAttention ?? false)
                    + " | launcherEntry.urgent=" + _launcherUrgent
                    + " | sniNeedsAttention=" + (_appId.length > 0 ? NotificationTracker.sniNeedsAttention(_appId) : false)
                    + " | badgeCount=" + _badgeCount)
        if (_isDemandingAttention) {
            _triggerAttention()
        }
    }

    // Blink opacity multiplier (animated by type 6)
    property real _blinkOpacity: 1.0

    // Dot blink opacity (animated by type 5)
    property real _dotBlinkOpacity: 1.0

    // Launch animation state
    property bool manualLaunching: false
    readonly property bool launching:
        manualLaunching
        || (_isStartup && !_noOpOverride)
        || _waitingForWindow

    // Drag and drop visual feedback (driven from main.qml)
    property bool isPressed: false
    /// Picked up: its slot is empty while DragGhost shows the icon.
    property bool isDragSource: false
    /// Primary-axis shift that opens and closes the gap for a dragged icon.
    property real dragShift: 0
    property bool dragShiftAnimationEnabled: false
    Behavior on dragShift {
        enabled: dockItem.dragShiftAnimationEnabled
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.OutCubic
        }
    }
    /// What is left of the way to this slot after a drop changed the order.
    property real settleShift: 0
    NumberAnimation {
        id: settleAnimation
        target: dockItem
        property: "settleShift"
        to: 0
        duration: Kirigami.Units.longDuration
        easing.type: Easing.OutCubic
    }
    function settleFrom(distance) {
        settleAnimation.stop()
        settleShift = distance
        if (Math.abs(distance) > 0.01) settleAnimation.start()
    }

    // What DragGhost needs to take over the icon without a visible step
    readonly property alias iconSource: iconImage.source
    readonly property alias iconDarkness: iconImage.darkness
    readonly property real iconOpacity: _desktopOpacity * iconImage.opacity
    readonly property point iconCentre: Qt.point(iconImage.x + iconImage.width / 2,
                                                 iconImage.y + iconImage.height / 2)
    property bool isExternalDropTarget: false

    // Configuration from DockView
    property int spacing: 4
    // Fixed separator-slot displacement for items in the second zone.
    property real restOffset: 0
    property bool restOffsetAnimationEnabled: false
    Behavior on restOffset {
        enabled: dockItem.restOffsetAnimationEnabled
        NumberAnimation {
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
    }
    // Rest centre on the primary axis in dockPanel coordinates (never moves with zoom)
    property real itemCenterX: 0
    // Hover-zoom inputs computed by DockView.zoomLayout() in main.qml:
    // zoomScale is this item's magnification, zoomOffset the primary-axis
    // shift of the icon centre from its rest centre (always 0 for InPlace).
    property real zoomScale: 1.0
    property real zoomOffset: 0.0
    /// Longest an open-windows indicator may be, in its own scale, without
    /// meeting the neighbour's at the current zoom.
    property real indicatorPitch: iconSize + spacing - 1

    // --- KDE state-driven launch tracking ---
    //
    // Launch animation lifecycle:
    //   1. manualLaunching: click → IsStartup handoff bridge (500ms)
    //   2. _isStartup: KDE startup notification drives bounce (until window or timeout)
    //   3. _waitingForWindow: keeps bounce alive until the new window maps, after
    //      KDE's 5s startup timeout for slow apps, or when no startup task ever
    //      arrives. The latter is the norm for a new instance of a running app:
    //      TasksModel filters out startup tasks of apps that already have a
    //      window, and KWin creates no activation feedback for the active app.
    //
    // Bounce stops when any of:
    //   - ChildCount increases (new window created)
    //   - IsActive changes (single-instance app raised its existing window)
    //   - noOpDetectionTimer fires (already-active app, no new window in 5s → no-op)
    //   - maxLaunchTimer fires (30s absolute safety net)

    readonly property bool _isWindow: model.IsWindow ?? false
    readonly property bool _canPublishDelegateGeometry: model.IsWindow || model.IsGroupParent || extraKind === "window"
    readonly property bool _isStartup: model.IsStartup ?? false
    readonly property bool _isActive: model.IsActive ?? false
    readonly property int _childCount: model.ChildCount || 0
    // Open windows behind this item (0 for launchers and startup tasks).
    // ChildCount is 0 for a task that is not a group.
    readonly property int _windowCount: _isWindow ? (_childCount || 1) : _childCount
    readonly property bool _countsWindows: Decorations.windows.shown && Decorations.windows.style === Decoration.Number
    // Virtual desktop opacity: mode 1 (DimOtherDesktops) dims icons on other desktops
    // Reactive dependencies: the current desktop, and those of the window.
    readonly property bool _isOnCurrentDesktop: {
        const inputs = [DockModel.currentDesktop, model.VirtualDesktops, model.IsOnAllVirtualDesktops]
        return DockModel.isOnCurrentDesktop(index)

    }
    property real _desktopOpacity: (DockModel.virtualDesktopMode === 1 && !_isOnCurrentDesktop) ? DockSettings.otherDesktopOpacity : 1.0
    Behavior on _desktopOpacity { NumberAnimation { duration: 150 } }
    opacity: isDragSource ? 0 : _desktopOpacity
    property int _prevChildCount: 0

    property bool _delegateGeometryReady: false
    // The bridge reads this item for its stable layout slot. Production
    // delegates replace the default with a nonvisual rest-slot proxy; keeping
    // the self default makes isolated DockItem fixtures representative.
    property Item delegateGeometryTarget: dockItem
    // Icon square of the place minimized windows of this item go to, when they
    // have items of their own; empty otherwise. In coordinates of the parent
    // of tileTarget, the item to publish it with.
    property rect tileSlot
    property Item tileTarget: null
    // Publish only the stable layout slot, never the transient zoom transform.
    // Deferring lets the Flow finish placing this delegate before libtaskmanager
    // extracts its geometry from the QQuickItem.
    function publishDelegateGeometry() {
        if (!_delegateGeometryReady || !_canPublishDelegateGeometry || !delegateGeometryTarget
                || delegateGeometryTarget.width <= 0 || delegateGeometryTarget.height <= 0)
            return
        if (tileTarget && tileSlot.width > 0)
            DockModel.publishTileGeometry(index, tileTarget, tileSlot)
        else
            DockModel.publishDelegateGeometry(index, delegateGeometryTarget)
    }

    function scheduleDelegateGeometryPublication() {
        if (_delegateGeometryReady)
            delegateGeometryTimer.restart()
    }

    // An item-owned debounce is cancelled on teardown, unlike Qt.callLater
    // callbacks which can outlive the dock's QML context during a mode change.
    Timer {
        id: delegateGeometryTimer
        interval: 0
        onTriggered: dockItem.publishDelegateGeometry()
    }
    signal delegateGeometryChanged()

    // Position changes may be animated by the Flow. Let the dock debounce
    // those changes before refreshing all settled delegate slots.
    onIndexChanged: scheduleDelegateGeometryPublication()
    onXChanged: delegateGeometryChanged()
    onYChanged: delegateGeometryChanged()
    onRestOffsetChanged: {
        delegateGeometryChanged()
        scheduleDelegateGeometryPublication()
    }
    onWidthChanged: scheduleDelegateGeometryPublication()
    onHeightChanged: scheduleDelegateGeometryPublication()

    property bool _noOpOverride: false
    property bool _waitingForWindow: false
    property int _childCountAtLaunch: 0

    // --- State change handlers ---

    on_IsWindowChanged: scheduleDelegateGeometryPublication()

    on_IsStartupChanged: {
        if (_isStartup) {
            // KDE acknowledged the launch → release manualLaunching bridge
            if (manualLaunching) manualLaunching = false
        } else {
            // IsStartup went false (window matched, cancelled, or KDE timeout).
            // If no new window appeared and not already active → slow app,
            // keep bouncing via _waitingForWindow.
            if (!_noOpOverride
                    && _childCount === _childCountAtLaunch
                    && !_isActive) {
                _waitingForWindow = true
                maxLaunchTimer.restart()
            }
        }
    }

    on_IsActiveChanged: {
        if (_isActive && manualLaunching) manualLaunching = false
        if (_isActive && _waitingForWindow) {
            _waitingForWindow = false
            maxLaunchTimer.stop()
        }
        // Clear fd.o watcher badges when window gains focus.
        // LauncherEntry count is app-managed (separate source), so always clear fd.o unconditionally.
        if (_isActive && _appId.length > 0) {
            NotificationTracker.clearUnreadNotifications(_appId)
        }
    }

    on_ChildCountChanged: {
        if (_childCount > _prevChildCount) {
            if (manualLaunching) manualLaunching = false
            _noOpOverride = false
            _waitingForWindow = false
            noOpDetectionTimer.stop()
            maxLaunchTimer.stop()
        }
        _prevChildCount = _childCount
        scheduleDelegateGeometryPublication()
    }

    // --- Timers ---

    // 500ms: no startup task took over the launch. Keep the feedback until the
    // new window maps (_waitingForWindow, bounded by maxLaunchTimer). This is
    // the regular path for a new instance of a running app, which never gets
    // a startup task (see the lifecycle notes above). _waitingForWindow is set
    // before manualLaunching is cleared so `launching` never drops in between.
    Timer {
        id: launchSafetyTimer
        interval: 500
        onTriggered: {
            if (!dockItem.manualLaunching) return
            if (dockItem._childCount === dockItem._childCountAtLaunch && !dockItem._noOpOverride) {
                dockItem._waitingForWindow = true
                maxLaunchTimer.restart()
            }
            dockItem.manualLaunching = false
        }
    }

    // 5s: detects no-op for already-active apps (e.g. a single-instance app
    // that ignores the new-instance request). Neither a startup task nor an
    // activation change can signal the outcome, so stop the feedback if no new
    // window appeared within KDE's default launch feedback timeout
    // (klaunchrc [TaskbarButtonSettings] Timeout=5). Shorter would cut the
    // feedback of a slow app that does open a new window.
    Timer {
        id: noOpDetectionTimer
        interval: 5000
        onTriggered: {
            if (dockItem._childCount === dockItem._childCountAtLaunch) {
                dockItem._noOpOverride = true
                dockItem._waitingForWindow = false
                maxLaunchTimer.stop()
            }
        }
    }

    // 30s: absolute safety net for _waitingForWindow mode
    // (handles app crash/failure where window never appears)
    Timer {
        id: maxLaunchTimer
        interval: 30000
        onTriggered: {
            dockItem._waitingForWindow = false
        }
    }

    onManualLaunchingChanged: {
        if (manualLaunching) {
            _childCountAtLaunch = _childCount
            _noOpOverride = false
            _waitingForWindow = false
            launchSafetyTimer.restart()
            maxLaunchTimer.stop()

            // Start no-op detection only if app is already active
            if (_isActive) {
                noOpDetectionTimer.restart()
            }
        } else {
            launchSafetyTimer.stop()
        }
    }

    // Rendered zoom state: a direct function of the zoom layout. Both zoom
    // styles ease in/out through main.qml's global zoomAmount, so nothing here
    // animates or retargets per mouse move.
    currentScale: zoomScale * dropScale
    // Trash rises towards files about to be dropped on it.
    property real dropScale: (isTrash || isFolder) && isExternalDropTarget ? 1.25 : 1.0
    Behavior on dropScale {
        NumberAnimation { duration: Kirigami.Units.shortDuration; easing.type: Easing.OutCubic }
    }
    readonly property real currentOffset: zoomOffset
    primaryTranslate: currentOffset + restOffset + dragShift + settleShift

    shadowedIcon: iconImage
    // Without a shadow these must not follow the animations.
    shadowOpacity: shadowLayer ? opacity * iconImage.opacity * iconImage.solidity : 1
    iconShiftX: shadowLayer ? bounceTranslate.x + attentionBounceT.x : 0
    iconShiftY: shadowLayer ? bounceTranslate.y + attentionBounceT.y : 0
    iconSwell: shadowLayer ? attentionScaleT.xScale : 1
    iconAngle: shadowLayer ? attentionRotateT.angle : 0

    Component.onCompleted: {
        _prevChildCount = _childCount
        _delegateGeometryReady = true
        scheduleDelegateGeometryPublication()
    }

    readonly property bool _bouncing: launching || bounceAnim.running
    readonly property bool _pulsing: _showAttentionAnim && _attentionType === 3
    readonly property real _pulseScale: 1.15
    animationReach: _bouncing ? Math.abs(_bounceTarget)
        : _showAttentionAnim && _attentionType === 1 ? Math.abs(_attentionBounceTarget)
        : _pulsing ? iconSize * (_pulseScale - 1) / 2
        : 0
    // These run with every frame of the animation.
    drawnSwell: _pulsing ? iconSize * (attentionScaleT.xScale - 1) / 2 : 0
    drawnReach: animationReach <= 0 ? 0
        : drawnSwell + Math.abs(DockView.isVertical ? bounceTranslate.x + attentionBounceT.x
                                                    : bounceTranslate.y + attentionBounceT.y)

    // Keyboard focus ring
    Rectangle {
        id: focusRing
        anchors.centerIn: iconImage
        width: iconImage.width + Kirigami.Units.smallSpacing * 2
        height: width
        radius: width / 2
        color: "transparent"
        border.color: Kirigami.Theme.focusColor
        border.width: 2
        visible: dockItem.isKeyboardFocused
        Accessible.ignored: true
    }

    // Application icon
    DockIcon {
        id: iconImage
        name: dockItem.displayName
        face: dockItem.face
        faceOwner: dockItem
        darkness: dockItem.isPressed ? 0.4 : 0
        Behavior on darkness { NumberAnimation { duration: Kirigami.Units.shortDuration } }
        // Anchors set via states below (iconAnchorStates)
        width: iconSize
        height: iconSize
        source: {
            // IMPORTANT: Read model.display to create a reactive dependency on
            // model data. After model reordering (move), the Repeater may update
            // delegate model data without changing index (position unchanged).
            // Without this, the binding only tracks dockItem.index and won't
            // re-evaluate when different data appears at the same position.
            let _dep = model.display
            // Also depend on model.decoration: LibTaskManager resolves a
            // window's icon asynchronously after the row is first inserted
            // (title/appId can already be known before the icon is). Without
            // this, a window opened while the dock is already running keeps
            // whatever (possibly empty) icon name was computed at creation,
            // even after the real icon becomes available moments later.
            let _dep2 = model.decoration
            let iconCacheVersion = DockView.iconCacheVersion
            let name = DockModel.iconName(dockItem.index)
            if (name && name.length > 0) {
                return "image://icon/" + name + "?v=" + iconCacheVersion
            }
            return ""
        }
        pixels: dockItem.iconPixels

        // Transforms: launch bounce + attention animations
        transform: [
            Translate { id: bounceTranslate; x: 0; y: 0 },
            Translate { id: attentionBounceT; x: 0; y: 0 },
            Rotation {
                id: attentionRotateT
                origin.x: iconSize / 2; origin.y: iconSize / 2
                angle: 0
            },
            Scale {
                id: attentionScaleT
                origin.x: iconSize / 2; origin.y: iconSize / 2
                xScale: 1.0; yScale: xScale
            }
        ]

        // Highlight for active window (× blink for type 6)
        opacity: dockItem.opaqueWhenLarge(stateOpacity) * dockItem._blinkOpacity
        property real stateOpacity: dockItem.extraKind === "window" ? 1
            : dockItem.model.IsActive ? DockSettings.iconOpacityActive
            : dockItem.model.IsMinimized ? DockSettings.iconOpacityMinimized
            : DockSettings.iconOpacityInactive
        Behavior on stateOpacity {
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }

        states: [
            State {
                name: "bottom"
                when: DockView.edge === 1
                AnchorChanges {
                    target: iconImage
                    anchors.top: parent.top
                    anchors.bottom: undefined
                    anchors.left: undefined
                    anchors.right: undefined
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: undefined
                }
            },
            State {
                name: "top"
                when: DockView.edge === 0
                AnchorChanges {
                    target: iconImage
                    anchors.top: undefined
                    anchors.bottom: parent.bottom
                    anchors.left: undefined
                    anchors.right: undefined
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: undefined
                }
            },
            State {
                name: "left"
                when: DockView.edge === 2
                AnchorChanges {
                    target: iconImage
                    anchors.top: undefined
                    anchors.bottom: undefined
                    anchors.left: undefined
                    anchors.right: parent.right
                    anchors.horizontalCenter: undefined
                    anchors.verticalCenter: parent.verticalCenter
                }
            },
            State {
                name: "right"
                when: DockView.edge === 3
                AnchorChanges {
                    target: iconImage
                    anchors.top: undefined
                    anchors.bottom: undefined
                    anchors.left: parent.left
                    anchors.right: undefined
                    anchors.horizontalCenter: undefined
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
        ]
    }

    // Attention glow effect (type 4) — MultiEffect shadow pulse on iconImage
    MultiEffect {
        id: attentionGlow
        source: iconImage
        anchors.fill: iconImage
        paddingRect: Qt.rect(16, 16, 16, 16)
        visible: dockItem._showAttentionAnim && dockItem._attentionType === 4
        shadowEnabled: true
        shadowColor: Kirigami.Theme.highlightColor
        shadowBlur: 0.7
        shadowScale: 1.12
        shadowHorizontalOffset: 0
        shadowVerticalOffset: 0
        shadowOpacity: 0
        Accessible.ignored: true

        SequentialAnimation on shadowOpacity {
            running: attentionGlow.visible
            loops: Animation.Infinite
            NumberAnimation { to: 0.85; duration: 800; easing.type: Easing.InOutSine }
            NumberAnimation { to: 0.15; duration: 800; easing.type: Easing.InOutSine }
        }
    }

    // External drop target highlight (shown when dragging a file over this icon)
    Rectangle {
        anchors.fill: iconImage
        anchors.margins: -Kirigami.Units.smallSpacing
        radius: Kirigami.Units.largeSpacing + Kirigami.Units.smallSpacing / 2
        // Behind the icon. focusColor keeps its strength in the never-focused dock.
        z: -1
        color: dockItem.isTrash ? Qt.alpha(Kirigami.Theme.focusColor, 0.35) : "transparent"
        border.color: Kirigami.Theme.focusColor
        border.width: 2
        visible: dockItem.isExternalDropTarget
        opacity: 0.9
    }

    // Launch bounce animation — finishes current cycle gracefully when launching ends
    property bool _finishingBounce: false

    // Bounce property/value depends on edge direction
    readonly property string _bounceProp: DockView.isVertical ? "x" : "y"
    readonly property real _bounceTarget: {
        switch (DockView.edge) {
        case 0: return 8    // Top: bounce down
        case 1: return -8   // Bottom: bounce up
        case 2: return 8    // Left: bounce right
        case 3: return -8   // Right: bounce left
        }
        return -8
    }

    SequentialAnimation {
        id: bounceAnim
        loops: 1

        NumberAnimation {
            target: bounceTranslate; property: dockItem._bounceProp
            to: dockItem._bounceTarget
            duration: dockItem._finishingBounce
                ? Kirigami.Units.longDuration * 0.85
                : Kirigami.Units.longDuration
            easing.type: Easing.OutQuad
        }
        NumberAnimation {
            target: bounceTranslate; property: dockItem._bounceProp
            to: 0
            duration: dockItem._finishingBounce
                ? Kirigami.Units.longDuration * 0.85
                : Kirigami.Units.longDuration
            easing.type: Easing.InQuad
        }

        onFinished: {
            if (dockItem._finishingBounce) {
                dockItem._finishingBounce = false
                bounceTranslate.x = 0
                bounceTranslate.y = 0
            } else if (dockItem.launching) {
                bounceAnim.start()
            } else {
                bounceTranslate.x = 0
                bounceTranslate.y = 0
            }
        }
    }

    onLaunchingChanged: {
        if (launching) {
            _finishingBounce = false
            bounceAnim.start()
        } else if (bounceAnim.running) {
            // Let the current cycle finish at faster speed
            _finishingBounce = true
        }
    }

    // --- Attention animations (6 types) ---

    // Attention bounce target (bigger than launch bounce)
    readonly property real _attentionBounceTarget: {
        switch (DockView.edge) {
        case 0: return 14   // Top: down
        case 1: return -14  // Bottom: up
        case 2: return 14   // Left: right
        case 3: return -14  // Right: left
        }
        return -14
    }

    // Type 1: Bounce
    SequentialAnimation {
        running: dockItem._showAttentionAnim && dockItem._attentionType === 1
        onRunningChanged: console.log("[ANIM-TRACE] bounceAttentionAnim.running=" + running
            + " for '" + dockItem.displayName + "'"
            + " | _attentionType=" + dockItem._attentionType)
        loops: Animation.Infinite
        NumberAnimation {
            target: attentionBounceT; property: dockItem._bounceProp
            to: dockItem._attentionBounceTarget; duration: 300; easing.type: Easing.OutQuad
        }
        NumberAnimation {
            target: attentionBounceT; property: dockItem._bounceProp
            to: 0; duration: 300; easing.type: Easing.InBounce
        }
        PauseAnimation { duration: 800 }
    }

    // Type 2: Wiggle
    SequentialAnimation {
        running: dockItem._showAttentionAnim && dockItem._attentionType === 2
        loops: Animation.Infinite
        NumberAnimation { target: attentionRotateT; property: "angle"; to: 5; duration: 80; easing.type: Easing.InOutSine }
        NumberAnimation { target: attentionRotateT; property: "angle"; to: -5; duration: 160; easing.type: Easing.InOutSine }
        NumberAnimation { target: attentionRotateT; property: "angle"; to: 3; duration: 120; easing.type: Easing.InOutSine }
        NumberAnimation { target: attentionRotateT; property: "angle"; to: -3; duration: 120; easing.type: Easing.InOutSine }
        NumberAnimation { target: attentionRotateT; property: "angle"; to: 1; duration: 100; easing.type: Easing.InOutSine }
        NumberAnimation { target: attentionRotateT; property: "angle"; to: -1; duration: 100; easing.type: Easing.InOutSine }
        NumberAnimation { target: attentionRotateT; property: "angle"; to: 0; duration: 80; easing.type: Easing.InOutSine }
        PauseAnimation { duration: 2000 }
    }

    // Type 3: Pulse
    SequentialAnimation {
        running: dockItem._showAttentionAnim && dockItem._attentionType === 3
        loops: Animation.Infinite
        NumberAnimation {
            target: attentionScaleT; property: "xScale"
            to: dockItem._pulseScale; duration: 600; easing.type: Easing.InOutSine
        }
        NumberAnimation {
            target: attentionScaleT; property: "xScale"
            to: 1.0; duration: 600; easing.type: Easing.InOutSine
        }
        PauseAnimation { duration: 400 }
    }

    // Type 4: Glow — animation is on MultiEffect (attentionGlow) above

    // Type 5: DotColor — animation on _dotBlinkOpacity
    SequentialAnimation {
        running: decorations.dotAttention
        loops: Animation.Infinite
        NumberAnimation {
            target: dockItem; property: "_dotBlinkOpacity"
            to: 0.3; duration: 500; easing.type: Easing.InOutSine
        }
        NumberAnimation {
            target: dockItem; property: "_dotBlinkOpacity"
            to: 1.0; duration: 500; easing.type: Easing.InOutSine
        }
    }

    // Type 6: Blink — animation on _blinkOpacity
    SequentialAnimation {
        id: blinkAnim
        running: dockItem._showAttentionAnim && dockItem._attentionType === 6
        loops: Animation.Infinite
        onRunningChanged: console.log("[ANIM-TRACE] blinkAnim.running=" + running
            + " for '" + dockItem.displayName + "'"
            + " | _showAttentionAnim=" + dockItem._showAttentionAnim
            + " | _attentionType=" + dockItem._attentionType
            + " (type: " + typeof dockItem._attentionType + ")")
        NumberAnimation {
            target: dockItem; property: "_blinkOpacity"
            to: 0.2; duration: 400; easing.type: Easing.InOutSine
        }
        NumberAnimation {
            target: dockItem; property: "_blinkOpacity"
            to: 1.0; duration: 400; easing.type: Easing.InOutSine
        }
    }

    // Reset attention properties when animation stops
    on_ShowAttentionAnimChanged: {
        console.log("[NOTIF-TRACE] '" + displayName + "' appId=" + _appId
                    + " showAttentionAnim=" + _showAttentionAnim
                    + " | isDemandingAttention=" + _isDemandingAttention
                    + " | launching=" + launching
                    + " | attentionSetting=" + DockSettings.attentionAnimation)
        if (!_showAttentionAnim) {
            attentionBounceT.x = 0
            attentionBounceT.y = 0
            attentionRotateT.angle = 0
            attentionScaleT.xScale = 1.0
            attentionGlow.shadowOpacity = 0
            _blinkOpacity = 1.0
            _dotBlinkOpacity = 1.0
        }
    }

    // Badges, running indicator and progress, each in the slot the user gave it.
    DecorationLayer {
        id: decorations

        // Nothing to blink where the open windows are hidden or there are none.
        readonly property bool dotAttention: dockItem._showAttentionAnim && dockItem._attentionType === 5
            && windows > 0 && Decorations.windows.shown

        readonly property Item _row: dockItem.parent
        readonly property Item _panel: _row?.parent?.restEdgePos !== undefined ? _row.parent : null
        readonly property Item _surface: _panel && _panel.parent.width > 0 && _panel.parent.height > 0 ? _panel.parent : null

        // Across the dock, the arrangement itself keeps to the surface, at any
        // zoom: from rest geometry only.
        readonly property real _behindRest: !_surface ? 0
            : DockView.edge === 0 ? _panel.restY + _row.y + dockItem.y
            : DockView.edge === 1 ? _surface.height - _panel.restY - _row.y - dockItem.y - dockItem.height
            : DockView.edge === 2 ? _panel.restX + _row.x + dockItem.x
            : _surface.width - _panel.restX - _row.x - dockItem.x - dockItem.width
        edgeRoom: !_surface ? Infinity
            : Math.max(0, _behindRest + dockItem.secondaryExtent(maxZoom) - iconSize * maxZoom) / maxZoom
        // They bounce along with the icon and are scaled like it. A launch
        // counts only while it lasts, so that it costs no room at rest.
        readonly property real _travel: Math.max(dockItem._attentionType === 1 ? Math.abs(dockItem._attentionBounceTarget) : 0,
                                                 dockItem._bouncing ? Math.abs(dockItem._bounceTarget) : 0)
        awayRoom: !_surface ? Infinity
            : Math.max(0, ((DockView.isVertical ? _surface.width : _surface.height)
                           - _behindRest - dockItem.secondaryExtent(maxZoom)) / maxZoom - _travel)

        // Along the dock it moves to stay inside. Following the zoom costs a
        // few evaluations per frame, so only icons with something that hangs
        // over an end do.
        readonly property bool _follows: overhanging && _surface !== null && dockItem.currentScale > 0
        readonly property real _base: !_follows ? 0
            : (DockView.isVertical ? _panel.restY + _row.y + dockItem.y + dockItem._originY
                                   : _panel.restX + _row.x + dockItem.x + dockItem._originX) + dockItem.primaryTranslate
        readonly property real _origin: DockView.isVertical ? dockItem._originY : dockItem._originX

        z: 1
        anchors.fill: parent
        visibleStart: _follows ? _origin - _base / dockItem.currentScale : -Infinity
        visibleEnd: _follows ? _origin + ((DockView.isVertical ? _surface.height : _surface.width) - _base) / dockItem.currentScale
                             : Infinity
        pitch: dockItem.indicatorPitch
        indicatorScale: dockItem.indicatorScale
        // What stands around the icon moves with it; the indicator at the
        // screen edge stays.
        liftX: bounceTranslate.x + attentionBounceT.x
        liftY: bounceTranslate.y + attentionBounceT.y

        dotRoom: dockItem.iconSize + dockItem.spacing - Kirigami.Units.smallSpacing

        edge: DockView.edge
        iconSize: dockItem.iconSize
        iconScale: DockSettings.iconScale
        spacing: dockItem.spacing
        maxZoom: dockItem.maxZoomFactor
        fractionalScale: DockView.displayScale % 1 !== 0
        indicatorSpace: dockItem._indicatorSpace
        // The border, and 1 px clear of it.
        borderReach: DockSettings.borderEnabled && DockView.backgroundStyleType !== 4 ? DockSettings.borderWidth + 1 : 0

        windows: dockItem._isWindow ? dockItem._windowCount : 0
        active: dockItem._isActive
        minimized: dockItem.model.IsMinimized ?? false
        attention: dotAttention
        blinkOpacity: dotAttention ? dockItem._dotBlinkOpacity : 1.0

        badgeCount: dockItem._badgeCount
        chatState: dockItem._chatUnreadState
        urgent: dockItem._isDemandingAttention
        mention: dockItem._isDiscordOrVesktopApp && dockItem._badgeCount > 0

        statusUrgent: dockItem._sniAttentionActive && dockItem._sniAttentionIconName.length > 0
        statusIcon: statusUrgent ? dockItem._sniAttentionIconName : dockItem._sniOverlayIconName

        progressVisible: dockItem._progressVisible
        progress: dockItem._progress

        audio: dockItem._audioState
        audioName: dockItem.displayName
        audioInteractive: true
        onAudioPressed: dockItem.toggleMute()
    }

    // Click handling is done in main.qml's dockMouseArea using
    // hoveredIndex-based hit testing to match the zoomed icon geometry.
}
