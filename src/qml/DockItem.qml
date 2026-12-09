// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Effects
import org.kde.kirigami as Kirigami
import com.bhyoo.krema 1.0

/**
 * A single dock item (app icon + indicator).
 *
 * Handles parabolic zoom calculation and displays the application icon
 * with status indicators beneath.
 */
Item {
    id: dockItem

    // Properties set by the Repeater delegate
    required property int index
    required property var model

    readonly property var dockView: DockView
    readonly property bool isVertical: dockView.isVertical
    readonly property int dockEdge: dockView.edge
    readonly property var dockStack: typeof DockStack !== "undefined" ? DockStack : null

    // DockItems kind: 0 = task row; otherwise a trailing-section row
    // (folder, minimized window, Trash) drawn from its own icon and title.
    readonly property int itemKind: model.ItemKind ?? 0
    readonly property bool isSectionItem: itemKind !== 0
    // While its stack is open, a folder tile shows the macOS close button (a
    // grey rounded square with a down chevron) instead of its icon.
    readonly property bool stackOpen: itemKind === 1 && typeof DockStack !== "undefined"
        && dockItem.dockStack.visible && dockItem.dockStack.sectionRow === DockItems.sectionRow(index)
    // macOS, while a folder's stack is open: for a Fan or Grid the tile's
    // art leaves the slot at once (the open stack covers it) and the grey
    // chevron button appears about 110 ms later; closing drops the chevron at
    // once and the art returns when the stack has collapsed into the slot.
    // A List just dims the tile, like a context menu.
    readonly property bool stackListOpen: stackOpen && dockItem.dockStack.view === 3
    readonly property real _stackArtOpacity: stackOpen && !stackListOpen ? 0 : 1
    property bool _stackChevronDue: false
    readonly property bool _stackChevron: stackOpen && !stackListOpen && _stackChevronDue && !dockItem.dockStack.collapsing
    onStackOpenChanged: {
        _stackChevronDue = false
        if (stackOpen)
            stackChevronTimer.restart()
    }
    Timer {
        id: stackChevronTimer
        interval: 110
        onTriggered: dockItem._stackChevronDue = dockItem.stackOpen
    }
    /// The icon's visual, for placing an open stack (StackPopup) on it.
    readonly property Item iconVisual: iconImage
    // A folder displayed as a stack draws its first items instead of an icon.
    readonly property bool showsFolderStack: itemKind === 1
        && (model.SectionFolderDisplay ?? 0) === 0
        && (model.SectionStackIcons ?? []).length > 0

    // Display name for tooltip (readable by parent)
    readonly property string displayName: model.display || ""

    // Accessible description for screen readers (state summary)
    readonly property string accessibleDescription: {
        let parts = []
        if (DockItems.isTaskRow(index) && DockModel.isPinned(DockItems.taskRow(index))) parts.push(i18n("Pinned"))
        if (model.IsActive) parts.push(i18n("Active"))
        if (model.IsMinimized) parts.push(i18n("Minimized"))
        let count = model.ChildCount || 0
        if (count > 1) parts.push(i18n("%1 windows", count))
        if (launching) parts.push(i18n("Starting"))
        if (_isDemandingAttention) parts.push(i18n("Attention requested"))
        if (_badgeCount > 0) {
            parts.push(i18n("%1 notifications", _badgeCount))
        } else if (_chatUnreadState === 2) {
            parts.push(i18n("Mention notification"))
        } else if (_chatUnreadState === 1) {
            parts.push(i18n("Unread messages"))
        }
        if (_sniToolTipTitle.length > 0 && _sniToolTipTitle !== displayName)
            parts.push(_sniToolTipTitle)
        if (_sniToolTipSubTitle.length > 0)
            parts.push(_sniToolTipSubTitle)
        return parts.join(", ")
    }

    // Keyboard focus state (set by main.qml during keyboard navigation)
    property bool isKeyboardFocused: false
    // Whether the dock surface/panel is currently visible enough to keep GPU streams live
    property bool streamAllowed: true

    Accessible.role: Accessible.Button
    Accessible.name: displayName
    Accessible.description: accessibleDescription
    Accessible.focusable: true
    Accessible.focused: isKeyboardFocused
    Accessible.onPressAction: {
        if (DockItems.isTaskRow(index))
            DockActions.activate(DockItems.taskRow(index))
        else if (DockItems.isRecentRow(index))
            DockRecents.activate(DockItems.recentRow(index))
        else if (DockItems.isSectionRow(index))
            DockSections.activate(DockItems.sectionRow(index))
    }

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
        return DockItems.isTaskRow(index) ? DockModel.appId(DockItems.taskRow(index)) : ""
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
        return Math.max(DockItems.isTaskRow(index) ? DockModel.taskChatUnreadState(DockItems.taskRow(index)) : 0,
                        NotificationTracker.sniChatUnreadState(_appId))
    }
    readonly property int _chatMentionCount: {
        let _taskRev = DockModel.chatStateRevision
        let _sniRev = NotificationTracker.revision
        if (_appId.length === 0 || !NotificationTracker.badgesEnabled(_appId))
            return 0
        if (_isSlackApp)
            return NotificationTracker.sniChatMentionCount(_appId)
        return Math.max(DockItems.isTaskRow(index) ? DockModel.taskChatMentionCount(DockItems.taskRow(index)) : 0,
                        NotificationTracker.sniChatMentionCount(_appId))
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
    readonly property bool _showNumericOrCountBadge:
        _badgeCount > 0 && DockSettings.badgeDisplayMode !== 2
    readonly property bool _showChatStateDot:
        _badgeCount === 0
        && (_chatUnreadState === 2
            || (_chatUnreadState === 1 && DockSettings.badgeDisplayMode !== 2))
    readonly property bool _showAttentionDot:
        _isDemandingAttention && !_showNumericOrCountBadge
    readonly property bool _showBadge:
        _showNumericOrCountBadge || _showAttentionDot || _showChatStateDot
    readonly property bool _badgeIsDot:
        DockSettings.badgeDisplayMode === 1 || !_showNumericOrCountBadge


    readonly property bool _badgeOnLeft: DockSettings.badgePosition === 1
        || (DockSettings.badgePosition === 2 && dockItem.dockEdge === 2)
    readonly property color _badgeBgColor: {
        if (_chatUnreadState === 2 || (_isDiscordOrVesktopApp && _badgeCount > 0))
            return Kirigami.Theme.negativeTextColor
        if (_chatUnreadState === 1)
            return Kirigami.Theme.linkColor
        if (DockSettings.badgeUseAccentColor) {
            return Kirigami.Theme.highlightColor
        }
        let str = DockSettings.badgeCustomColor ? DockSettings.badgeCustomColor.trim() : ""
        if (/^#([0-9a-fA-F]{3}|[0-9a-fA-F]{6})$/.test(str)) {
            return Qt.color(str)
        }
        return Kirigami.Theme.highlightColor
    }
    readonly property color _badgeTextColor: {
        if (_chatUnreadState === 2 || _chatUnreadState === 1 || (_isDiscordOrVesktopApp && _badgeCount > 0))
            return Kirigami.ColorUtils.brightnessForColor(_badgeBgColor) === Kirigami.ColorUtils.Light
                ? "#000000" : "#ffffff"
        if (DockSettings.badgeUseAccentColor)
            return Kirigami.Theme.highlightedTextColor
        return Kirigami.ColorUtils.brightnessForColor(_badgeBgColor) === Kirigami.ColorUtils.Light
            ? "#000000" : "#ffffff"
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
    on_BlinkOpacityChanged: {
        if (_blinkOpacity !== 1.0)
            console.log("[ANIM-TRACE] _blinkOpacity=" + _blinkOpacity.toFixed(3)
                + " → iconOpacity=" + iconImage.opacity.toFixed(3)
                + " for '" + displayName + "'")
    }

    // Dot blink opacity (animated by type 5)
    property real _dotBlinkOpacity: 1.0

    // Launch animation state
    property bool manualLaunching: false
    readonly property bool launching:
        manualLaunching
        || (_isStartup && !_noOpOverride)
        || _waitingForWindow

    // Drag and drop visual feedback (driven from main.qml)
    property bool isDragSource: false
    property bool isExternalDropTarget: false

    // Smooth entrance animation for newly added items (enabled after initial dock load)
    property bool animateEntrance: false
    property real _entranceScale: 1.0
    property real _entranceOpacity: 1.0
    property real _entranceOffset: 0.0
    ParallelAnimation {
        id: entranceAnim
        NumberAnimation {
            target: dockItem
            property: "_entranceScale"
            from: 0.72
            to: 1.0
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
        NumberAnimation {
            target: dockItem
            property: "_entranceOpacity"
            from: 0.0
            to: 1.0
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
        NumberAnimation {
            target: dockItem
            property: "_entranceOffset"
            from: dockItem.iconSize * 0.3
            to: 0.0
            duration: Kirigami.Units.longDuration
            easing.type: Easing.InOutQuad
        }
    }

    // Configuration from DockView
    property real iconSize: 48
    property real maxZoomFactor: 1.6
    /// Pixel size icons are rendered at; the dock pins it to the largest size
    /// during a live resize so steps do not re-render every icon.
    property real iconSourceSize: Math.ceil(iconSize * maxZoomFactor)
    property int spacing: 4
    // Fixed separator-slot displacement for items in the second zone.
    property real restOffset: 0
    property bool restOffsetAnimationEnabled: false
    property bool _restOffsetReady: false
    Behavior on restOffset {
        enabled: dockItem._restOffsetReady && dockItem.restOffsetAnimationEnabled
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
    readonly property bool _canPublishDelegateGeometry: model.IsWindow || model.IsGroupParent || itemKind === 2 || false
    readonly property bool _isStartup: model.IsStartup ?? false
    readonly property bool _isActive: model.IsActive ?? false
    readonly property int _childCount: model.ChildCount || 0
    // Virtual desktop opacity: mode 1 (DimOtherDesktops) dims icons on other desktops
    // DockModel.currentDesktop is a reactive dependency — triggers re-evaluation on desktop switch
    readonly property bool _isOnCurrentDesktop: {
        let _dep = DockModel.currentDesktop
        return !DockItems.isTaskRow(index) || DockModel.isOnCurrentDesktop(DockItems.taskRow(index))
    }
    property bool suppressOpacityAnimation: false
    // A dragged item leaves its slot (the gap); a copy follows the pointer.
    opacity: isDragSource ? 0 : (DockModel.virtualDesktopMode === 1 && !_isOnCurrentDesktop) ? DockSettings.otherDesktopOpacity : 1.0
    Behavior on opacity { enabled: !dockItem.suppressOpacityAnimation; NumberAnimation { duration: 150 } }
    property int _prevChildCount: 0

    property bool _delegateGeometryReady: false
    // The bridge reads this item for its stable layout slot. Production
    // delegates replace the default with a nonvisual rest-slot proxy; keeping
    // the self default makes isolated DockItem fixtures representative.
    property Item delegateGeometryTarget: dockItem
    // Publish only the stable layout slot, never the transient zoom transform.
    // Deferring lets the Flow finish placing this delegate before libtaskmanager
    // extracts its geometry from the QQuickItem.
    function publishDelegateGeometry() {
        if (!_delegateGeometryReady || !_canPublishDelegateGeometry || !delegateGeometryTarget
                || delegateGeometryTarget.width <= 0 || delegateGeometryTarget.height <= 0)
            return
        // A minimized window's snapshot tile is where it minimized to and
        // restores from (KWin's minimize effects).
        if (itemKind === 2)
            DockSections.publishWindowGeometry(DockItems.sectionRow(index), delegateGeometryTarget)
        else if (DockItems.isTaskRow(index))
            DockModel.publishDelegateGeometry(DockItems.taskRow(index), delegateGeometryTarget)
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
    readonly property real currentScale: zoomScale
    readonly property real currentOffset: zoomOffset
    readonly property real primaryTranslate: currentOffset + restOffset

    Component.onCompleted: {
        _prevChildCount = _childCount
        _delegateGeometryReady = true
        scheduleDelegateGeometryPublication()
        if (animateEntrance) {
            _entranceScale = 0.72
            _entranceOpacity = 0.0
            _entranceOffset = iconSize * 0.3
            entranceAnim.start()
        }
        Qt.callLater(function() {
            _restOffsetReady = true
            if (dockItem._appId.length > 0)
                console.log("[NOTIF-TRACE] DockItem created: '" + dockItem.displayName + "' appId=" + dockItem._appId)
        })
    }

    // Fixed space reserved for indicator dots (max dot size + spacing).
    // Always reserve this space so icon position stays stable when dots appear/disappear.
    readonly property int _indicatorSpace: 4 + Kirigami.Units.smallSpacing

    // Size: base icon size + fixed indicator space (toward screen edge)
    width: dockItem.isVertical
        ? (iconSize + _indicatorSpace)
        : iconSize
    height: dockItem.isVertical
        ? iconSize
        : (iconSize + _indicatorSpace)

    // Scaled transform: grow away from the dock edge, then shift along the
    // primary axis to the zoomed centre. Transforms apply in list order, so the
    // translation happens after scaling and is not itself scaled.
    transform: [
        Scale {
            origin.x: {
                switch (dockItem.dockEdge) {
                case 2: return 0           // Left: grow right
                case 3: return width       // Right: grow left
                default: return width / 2
                }
            }
            origin.y: {
                switch (dockItem.dockEdge) {
                case 0: return 0           // Top: grow down
                case 1: return height      // Bottom: grow up
                default: return height / 2
                }
            }
            xScale: currentScale
            yScale: currentScale
        },
        Translate {
            x: dockItem.isVertical ? 0 : dockItem.primaryTranslate
            y: dockItem.isVertical ? dockItem.primaryTranslate : 0
        }
    ]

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

    Rectangle {
        id: stackCloseButton
        anchors.centerIn: iconImage
        width: iconImage.width * 0.84
        height: width
        radius: width * 0.22
        z: 1
        color: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor) === Kirigami.ColorUtils.Dark
            ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.16)
        opacity: dockItem._stackChevron ? 1 : 0
        visible: opacity > 0
        Kirigami.Icon {
            anchors.centerIn: parent
            width: parent.width * 0.45
            height: width
            source: "go-down-symbolic"
            isMask: true
            color: Kirigami.Theme.textColor
        }
    }

    // Folder stack (trailing section): the folder's first items, piled up.
    Loader {
        id: folderStackTile
        active: dockItem.showsFolderStack
        anchors.fill: iconImage
        opacity: dockItem._stackArtOpacity * (dockItem.stackListOpen ? 0.5 : 1)
        z: 1
        sourceComponent: FolderStackTile {
            icons: dockItem.model.SectionStackIcons || []
            previews: dockItem.model.SectionStackPreviews || []
            iconSourceSize: dockItem.iconSourceSize
            maxZoomFactor: dockItem.maxZoomFactor
        }
    }

    // Minimized window (trailing section): a live thumbnail in the icon box.
    Loader {
        id: minimizedWindowTile
        active: dockItem.itemKind === 2
        anchors.fill: iconImage
        z: 1
        sourceComponent: MinimizedWindowTile {
            windowId: dockItem.model.SectionWindowId || ""
            streamActive: dockItem.streamAllowed && (dockItem.model.SectionStreamActive ?? true)
            aspect: dockItem.model.SectionAspect || 0
            badgeIcon: dockItem.model.SectionBadgeIcon || ""
            maxZoomFactor: dockItem.maxZoomFactor
            zoomScale: dockItem.currentScale
            badgePercent: DockSettings.snapshotBadgeSize
        }
    }

    // Application icon
    Image {
        id: iconImage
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
            let iconCacheVersion = dockItem.dockView.iconCacheVersion
            if (dockItem.showsFolderStack)
                return ""
            let name = dockItem.isSectionItem
                ? (dockItem.model.SectionIcon || "")
                : (DockItems.isTaskRow(dockItem.index) ? DockModel.iconName(DockItems.taskRow(dockItem.index)) : "")
            if (name && name.length > 0) {
                return "image://icon/" + name + "?v=" + iconCacheVersion
            }
            return ""
        }
        sourceSize: Qt.size(dockItem.iconSourceSize, dockItem.iconSourceSize)
        smooth: true

        // Transforms: launch bounce + attention + entrance animations
        transform: [
            Translate { id: bounceTranslate; x: 0; y: 0 },
            Translate { id: attentionBounceT; x: 0; y: 0 },
            Translate {
                x: dockItem.isVertical ? 0 : dockItem._entranceOffset
                y: dockItem.isVertical ? dockItem._entranceOffset : 0
            },
            Rotation {
                id: attentionRotateT
                origin.x: iconSize / 2; origin.y: iconSize / 2
                angle: 0
            },
            Scale {
                id: attentionScaleT
                origin.x: iconSize / 2; origin.y: iconSize / 2
                xScale: 1.0; yScale: xScale
            },
            Scale {
                origin.x: iconSize / 2; origin.y: iconSize / 2
                xScale: dockItem._entranceScale; yScale: dockItem._entranceScale
            }
        ]

        // Highlight for active window / drag source dimming (× blink for type 6)
        opacity: {
            let base
            if (dockItem.model.IsActive) base = DockSettings.iconOpacityActive
            else if (dockItem.model.IsMinimized) base = DockSettings.iconOpacityMinimized
            else base = DockSettings.iconOpacityInactive
            return base * dockItem._blinkOpacity * dockItem._entranceOpacity * (dockItem.itemKind === 1 ? dockItem._stackArtOpacity : 1) * (dockItem.stackListOpen ? 0.5 : 1)
        }

        Behavior on opacity {
            // Disable during blink/entrance animation — rapid changes would restart
            // the Behavior every frame.
            enabled: !blinkAnim.running && !entranceAnim.running
            NumberAnimation { duration: Kirigami.Units.shortDuration }
        }

        // Fallback placeholder when icon is not available
        Rectangle {
            id: iconPlaceholder
            anchors.fill: parent
            radius: Kirigami.Units.largeSpacing
            color: Kirigami.Theme.highlightColor
            // A minimized-window tile draws its own content over the icon box.
            visible: iconImage.status !== Image.Ready && !minimizedWindowTile.active && !folderStackTile.active
                && !dockItem.stackOpen
            Accessible.ignored: true

            QQC2.Label {
                anchors.centerIn: parent
                text: {
                    let name = dockItem.model.display || ""
                    return name.length > 0 ? name[0].toUpperCase() : "?"
                }
                font.pixelSize: iconSize * 0.4
                font.bold: true
                color: Kirigami.Theme.highlightedTextColor
                Accessible.ignored: true
            }
        }

        states: [
            State {
                name: "bottom"
                when: dockItem.dockEdge === 1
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
                when: dockItem.dockEdge === 0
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
                when: dockItem.dockEdge === 2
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
                when: dockItem.dockEdge === 3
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

    // Badge overlay (LauncherEntry, chat mentions, and WatchedNotifications)
    Rectangle {
        id: badge
        objectName: "badge"
        z: 2
        visible: dockItem._showBadge
        x: {
            let nom = dockItem._badgeOnLeft
                ? iconImage.x - width * 0.2
                : iconImage.x + iconImage.width - width * 0.8
            let row = dockItem.parent
            let panel = row ? row.parent : null
            let surface = (panel && panel.restEdgePos !== undefined) ? panel.parent : null
            if (!surface || surface.width <= 0 || dockItem.currentScale <= 0) {
                return nom
            }
            let s = dockItem.currentScale
            let ox = (dockItem.dockEdge === 2) ? 0 : ((dockItem.dockEdge === 3) ? dockItem.width : dockItem.width / 2)
            let tx = dockItem.isVertical ? 0 : dockItem.primaryTranslate
            let base = panel.restX + row.x + dockItem.x + tx + ox
            let minX = ox - base / s
            let maxX = ox + (surface.width - base) / s - width
            if (nom >= minX && nom <= maxX) {
                return nom
            }
            if (nom < minX) {
                let limit = iconImage.x + iconImage.width - width
                return minX <= limit ? Math.max(nom, minX) : nom
            }
            let limit = iconImage.x
            return maxX >= limit ? Math.min(nom, maxX) : nom
        }
        y: {
            let nom = iconImage.y - height * 0.2
            let row = dockItem.parent
            let panel = row ? row.parent : null
            let surface = (panel && panel.restEdgePos !== undefined) ? panel.parent : null
            if (!surface || surface.height <= 0 || dockItem.currentScale <= 0) {
                return nom
            }
            let s = dockItem.currentScale
            let oy = (dockItem.dockEdge === 0) ? 0 : ((dockItem.dockEdge === 1) ? dockItem.height : dockItem.height / 2)
            let ty = dockItem.isVertical ? dockItem.primaryTranslate : 0
            let base = panel.restY + row.y + dockItem.y + ty + oy
            let minY = oy - base / s
            let maxY = oy + (surface.height - base) / s - height
            if (nom >= minY && nom <= maxY) {
                return nom
            }
            if (nom < minY) {
                let limit = iconImage.y + iconImage.height - height
                return minY <= limit ? Math.max(nom, minY) : nom
            }
            let limit = iconImage.y
            return maxY >= limit ? Math.min(nom, maxY) : nom
        }
        width: dockItem._badgeIsDot
            ? Math.round(iconSize * 0.18)
            : Math.round(iconSize * 0.38)
        height: width
        radius: width / 2
        color: dockItem._badgeBgColor
        Accessible.ignored: true
        readonly property bool isDot: dockItem._badgeIsDot

        layer.enabled: !badge.isDot
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Qt.alpha("black", 0.4)
            shadowBlur: 0.3
            shadowVerticalOffset: 1
        }

        QQC2.Label {
            id: badgeLabel
            objectName: "badgeLabel"
            visible: !badge.isDot && dockItem._showNumericOrCountBadge
            anchors.centerIn: parent
            text: dockItem._badgeCount > 99 ? "99+" : dockItem._badgeCount.toString()
            color: dockItem._badgeTextColor
            font.pixelSize: parent.height * 0.55
            font.bold: true
            fontSizeMode: Text.Fit
            minimumPixelSize: 5
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            width: parent.width - 2
            height: parent.height - 2
        }
    }
    Kirigami.Icon {
        id: sniBadgeIcon
        objectName: "sniBadgeIcon"
        z: 3
        visible: (dockItem._sniAttentionActive && dockItem._sniAttentionIconName.length > 0)
                 || (DockSettings.badgeDisplayMode !== 2 && dockItem._sniOverlayIconName.length > 0)
        source: (dockItem._sniAttentionActive && dockItem._sniAttentionIconName.length > 0)
                    ? dockItem._sniAttentionIconName : dockItem._sniOverlayIconName
        width: Math.max(8, Math.round(iconSize * 0.28))
        height: width
        x: iconImage.x + iconImage.width - width * 0.8
        y: iconImage.y + iconImage.height - height * 0.8
        Accessible.ignored: true
    }

    // Progress bar (LauncherEntry task progress)
    Rectangle {
        id: progressBar
        objectName: "progressBar"
        visible: dockItem._progressVisible
        anchors.bottom: iconImage.bottom
        anchors.horizontalCenter: iconImage.horizontalCenter
        anchors.bottomMargin: 2
        width: iconImage.width * 0.8
        height: 3
        radius: 1.5
        color: Qt.alpha(Kirigami.Theme.backgroundColor, 0.6)
        Accessible.ignored: true

        Rectangle {
            objectName: "progressFill"
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: parent.width * dockItem._progress / 100.0
            radius: parent.radius
            color: Kirigami.Theme.highlightColor

            Behavior on width {
                NumberAnimation { duration: Kirigami.Units.shortDuration }
            }
        }
    }

    // External drop target highlight (shown when dragging a file over this icon)
    Rectangle {
        anchors.fill: iconImage
        anchors.margins: -Kirigami.Units.smallSpacing
        radius: Kirigami.Units.largeSpacing + Kirigami.Units.smallSpacing / 2
        color: "transparent"
        border.color: Kirigami.Theme.highlightColor
        border.width: 2
        visible: dockItem.isExternalDropTarget
        opacity: 0.9
    }

    // Launch bounce animation — finishes current cycle gracefully when launching ends
    property bool _finishingBounce: false

    // Bounce property/value depends on edge direction
    readonly property string _bounceProp: dockItem.isVertical ? "x" : "y"
    readonly property real _bounceTarget: {
        switch (dockItem.dockEdge) {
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
        switch (dockItem.dockEdge) {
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
            to: 1.15; duration: 600; easing.type: Easing.InOutSine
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
        running: dockItem._showAttentionAnim && dockItem._attentionType === 5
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

    // Status indicator dots (toward screen edge)
    // Uses States + AnchorChanges for clean runtime edge switching.
    Flow {
        id: indicatorRow
        flow: dockItem.isVertical ? Flow.TopToBottom : Flow.LeftToRight
        spacing: Kirigami.Units.smallSpacing
        Accessible.ignored: true

        // Margin compensation for icon padding from iconScale
        property real _iconPaddingCompensation: iconImage.height * (1.0 - DockSettings.iconScale) / 2.0
        readonly property real _dotSecondaryMargin: Math.round((dockItem._indicatorSpace - (dockItem.model.IsActive ? 4 : 3)) / 2)

        states: [
            State {
                name: "bottom"
                when: dockItem.dockEdge === 1
                AnchorChanges {
                    target: indicatorRow
                    anchors.top: iconImage.bottom
                    anchors.bottom: undefined
                    anchors.left: undefined
                    anchors.right: undefined
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: undefined
                }
                PropertyChanges {
                    target: indicatorRow
                    anchors.topMargin: indicatorRow._dotSecondaryMargin - indicatorRow._iconPaddingCompensation
                }
            },
            State {
                name: "top"
                when: dockItem.dockEdge === 0
                AnchorChanges {
                    target: indicatorRow
                    anchors.top: undefined
                    anchors.bottom: iconImage.top
                    anchors.left: undefined
                    anchors.right: undefined
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.verticalCenter: undefined
                }
                PropertyChanges {
                    target: indicatorRow
                    anchors.bottomMargin: indicatorRow._dotSecondaryMargin - indicatorRow._iconPaddingCompensation
                }
            },
            State {
                name: "left"
                when: dockItem.dockEdge === 2
                AnchorChanges {
                    target: indicatorRow
                    anchors.top: undefined
                    anchors.bottom: undefined
                    anchors.left: undefined
                    anchors.right: iconImage.left
                    anchors.horizontalCenter: undefined
                    anchors.verticalCenter: parent.verticalCenter
                }
                PropertyChanges {
                    target: indicatorRow
                    anchors.rightMargin: indicatorRow._dotSecondaryMargin - indicatorRow._iconPaddingCompensation
                }
            },
            State {
                name: "right"
                when: dockItem.dockEdge === 3
                AnchorChanges {
                    target: indicatorRow
                    anchors.top: undefined
                    anchors.bottom: undefined
                    anchors.left: iconImage.right
                    anchors.right: undefined
                    anchors.horizontalCenter: undefined
                    anchors.verticalCenter: parent.verticalCenter
                }
                PropertyChanges {
                    target: indicatorRow
                    anchors.leftMargin: indicatorRow._dotSecondaryMargin - indicatorRow._iconPaddingCompensation
                }
            }
        ]

        Repeater {
            // One dot per window (max 3), or one per app as in macOS.
            model: {
                if (!dockItem.model.IsWindow) return 0
                if (DockSettings.singleRunningIndicator) return 1
                let count = dockItem.model.ChildCount || 1
                return Math.min(count, 3)
            }

            Rectangle {
                // macOS: one dot of fixed size (4 pt for 48 pt icons) and look for
                // every state: no active enlargement, no minimized dimming; black
                // on light docks, white at about 60% on dark ones.
                readonly property bool macStyle: DockSettings.singleRunningIndicator
                readonly property bool darkDock: Kirigami.ColorUtils.brightnessForColor(Kirigami.Theme.backgroundColor)
                    === Kirigami.ColorUtils.Dark
                width: macStyle ? Math.max(3, Math.round(dockItem.iconSize * 4 / 48))
                    : (dockItem.model.IsActive ? 4 : 3)
                height: width
                radius: width / 2
                color: (dockItem._showAttentionAnim && dockItem._attentionType === 5)
                       ? Kirigami.Theme.negativeTextColor
                       : Kirigami.Theme.textColor
                opacity: (dockItem._showAttentionAnim && dockItem._attentionType === 5)
                         ? dockItem._dotBlinkOpacity
                         : macStyle ? (darkDock ? 0.6 : 1.0)
                         : (dockItem.model.IsMinimized ? 0.4 : 0.8)

                Behavior on color {
                    ColorAnimation { duration: Kirigami.Units.longDuration }
                }
                Behavior on opacity {
                    enabled: !(dockItem._showAttentionAnim && dockItem._attentionType === 5)
                    NumberAnimation { duration: Kirigami.Units.shortDuration }
                }
            }
        }
    }

    // Click handling is done in main.qml's dockMouseArea using
    // hoveredIndex-based hit testing to match the zoomed icon geometry.
}
