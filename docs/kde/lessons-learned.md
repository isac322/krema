# 교훈 (Lessons Learned)

## Context menu scope and test geometry (2026-10-20)

Moving global actions out of task menus must preserve a separate keyboard
route on populated docks. Test both scopes, with and without tasks, rather
than checking only the pointer path. For pointer QA, clear hover outside the
whole dock surface and observe settled delegate geometry before approaching
inner padding from the desktop side. Resting primary-axis padding alone is
not safe: InPlace zoom can cover it, while wide icon spacing extends the
primary hit slot beyond the panel. Check the secondary hit span too.
Compile-only Python checks do not catch undefined names: execute default
configuration paths and run an undefined-name check as well.

## DockShell teardown ordering (2026-10-27)

`DockShell` owns the dock QML root and a `PreviewController` that uses the
same QML engine. During a manager rebuild, the root must be destroyed before
the controller so teardown callbacks cannot evaluate QML after its context
property has been cleared.

**해결책:**
- Clear the dock view's QML source in `DockShell::~DockShell()` before member
  teardown.
- Keep a real KWin fixture regression assertion for root-before-controller
  destruction, no QML errors, and no leaked top-level surfaces.

**핵심 교훈:**
- Destroy the QML root before controllers that can still invoke callbacks
  through its engine; establish the lifetime order explicitly.
- A direct `destroyed` ordering check catches lifetime regressions that an
  error-count check alone can miss.

## 1. QML 애니메이션 좌표가 C++ 로직에 영향을 주는 문제 (2026-02)

**증상:** 데스크탑 전환 시 독이 번갈아가며 보이고 숨겨짐 (D1: 숨김 → D2: 보임 → D3: 숨김 → ...)

**근본 원인:**
- QML에서 독의 `y` 좌표는 가시성에 따라 애니메이션됨 (보임: 화면 안, 숨김: 화면 밖)
- `onYChanged` → `setPanelRect()` → C++ `m_panelY` 업데이트
- `dockScreenRect()`가 `m_panelY`를 사용해 겹침 판정
- 독이 숨겨진 상태에서 `m_panelY`가 화면 밖 → 겹침 없음 → 독 보임 → 무한 루프

**해결책:**
- `m_panelRefY` 멤버 추가: 독이 **보이는 상태**일 때만 갱신
- `dockScreenRect()`에서 `m_panelY` 대신 `m_panelRefY` 사용
- 숨김 애니메이션 중에도 "독이 보인다면 어디에 있을까"를 정확히 판단

**한계:**
- 이 수정은 Y 좌표에 한정된 우회책 (`m_panelRefY`)
- 더 근본적인 방법: `dockScreenRect()`를 QML 좌표에 의존하지 않고 C++ 측에서 독의 논리적 위치를 독립적으로 계산

**핵심 교훈:**
- QML 애니메이션 값이 C++ 비즈니스 로직에 사용될 때, 애니메이션 중간 상태가 로직을 오염시킬 수 있음
- 번갈아가며 토글되는 패턴은 **상태 피드백 루프**의 전형적 증상
- 근본 원인 파악 시 "어떤 값이 어디서 갱신되고 어디서 읽히는지" 데이터 흐름을 추적해야 함

## 2. PipeWire ScreencastingRequest + KWin 프로토콜 권한 (2026-02)

**증상:** ScreencastingRequest.nodeId가 항상 0, PipeWire 스트림이 Paused에서 멈춤

**근본 원인 (2개):**
1. KWin `fetchProcessServiceField()`는 desktop file의 Exec 경로와
   실행 중인 바이너리 경로를 **정확히** 비교 (canonicalFilePath).
   개발 빌드 경로 불일치 → 프로토콜 권한 거부 → nodeId=0
2. PipeWireSourceItem의 `visible` 속성에 `ready`를 바인딩하면 순환 의존:
   ready=false → visible=false → setActive(false) → Paused → ready 영원히 false

**해결책:**
1. justfile에 dev-desktop 레시피: 빌드 경로 + X-KDE-Wayland-Interfaces 포함
2. visible 바인딩에서 ready 제거, 부모 컨테이너가 visibility 관리

**핵심 교훈:**
- KWin의 Wayland 프로토콜 권한 메커니즘은 헤더를 읽어야만 알 수 있음
- KPipeWire의 itemChange(ItemVisibleHasChanged) 동작은 소스 확인 필수
- Phase 1 전문가 자문을 스킵하면 디버깅 비용이 구현 비용의 3-5배로 증가

## 3. QML Repeater + JS Array Model = delegate 전체 파괴/재생성 (2026-02)

**증상:**
1. 프리뷰 열린 상태에서 새 인스턴스 띄우면 프리뷰에 반영 안 됨
2. 마우스 휠로 앱 간 전환 시 모든 썸네일이 아이콘으로 fallback 후 복구 (깜빡임)

**근본 원인:**
- `Repeater.model`에 JS 배열을 할당하면, 배열 교체 시 Repeater가 기존 delegate를 **전부 파괴**하고 새로 생성
- PipeWire `ScreencastingRequest`가 파괴 → 새로 생성 → nodeId 재요청 → ~100-200ms 대기
- 이 사이 `pipeWireItem.ready=false` → fallback 아이콘 표시 → 깜빡임
- 추가로 `WinIdList`와 `childCount()`의 비동기 불일치: `childCount=3`이지만 `WinIdList`가 아직 2개인 타이밍 → `allWinIds[2] = undefined` → 프리뷰 누락

**해결책:**
- `childWindowModel`을 `ListModel`로 전환
- `rebuildChildModel()`을 `set()`/`append()`/`remove()` 기반 incremental update로 변경
- `count = Math.min(childCount, allWinIds.length)`로 WinIdList 길이를 상한으로 사용
- `childCount > winIdCount`일 때 50ms 후 retry하는 Timer 추가
- `onParentIndexChanged`에서만 `clear()` (다른 앱 = 다른 PipeWire 스트림)

**핵심 교훈:**
- Repeater + JS 배열 교체 = delegate 전량 파괴/재생성 → GPU 리소스 손실
- GPU 리소스(PipeWire 스트림)를 가진 delegate에는 반드시 ListModel + incremental update 사용
- TasksModel의 WinIdList와 childCount()는 비동기적으로 갱신될 수 있음 → 불일치 대응 필요
- "에러 로그 없음 = 문제 없음"은 잘못된 가정 → 기능적 시나리오 재현 검증 필수

## 4. Qt 6 Required Properties와 Repeater model 컨텍스트 (2026-02)

**증상:** Repeater delegate 내에서 `model.title`, `model.isMinimized` 등이 `ReferenceError: model is not defined`

**근본 원인:**
- Qt 6에서 Repeater delegate에 `required property` 하나라도 선언하면 "required properties mode" 활성화
- 이 모드에서는 `model`, `index`, `modelData` 등 기존 context property가 비활성화됨
- Repeater가 required property만 설정하고 나머지는 사용 불가

**해결책:**
- `required property int index` 제거
- 암시적 `index`와 `model` context property 사용

**핵심 교훈:**
- Qt 6에서 required property는 "all or nothing" — 하나라도 쓰면 context property 전체가 비활성화
- Repeater delegate에서 `model.*`에 접근해야 하면 required property 사용 금지

## 5. HoverHandler vs MouseArea.containsMouse in z-ordered layouts (2026-02)

**증상:** 썸네일 위에 마우스를 올려도 닫기 버튼이 안정적으로 표시되지 않음

**근본 원인:**
- 닫기 ToolButton(z:10)이 MouseArea 위에 보이면, MouseArea.containsMouse가 false
- Qt Quick의 마우스 이벤트 전달: 최상위 visible 아이템이 hover를 가로챔
- `visible: mouseArea.containsMouse` → ToolButton 보임 → containsMouse=false → ToolButton 사라짐 → 깜빡임

**해결책:**
- `HoverHandler`를 thumbnailContainer에 추가
- HoverHandler는 passive grab 사용 → ToolButton의 z-order에 영향받지 않음
- 닫기 버튼 / hover highlight: `mouseArea.containsMouse` → `hoverHandler.hovered`

**핵심 교훈:**
- z-order가 있는 레이아웃에서 hover 감지에는 HoverHandler 사용 (MouseArea.containsMouse 아님)
- HoverHandler는 passive → 자식 아이템의 이벤트 처리에 간섭하지 않음
- 같은 패턴: surface-level hover도 MouseArea 대신 HoverHandler로 해결됨

## 5. Layer-shell 서피스 간 키보드 포커스 전환 불가 (2026-02)

**증상:** 독에서 Down 키로 프리뷰 팝업을 열고 `requestKeyboardFocus()` 호출 → 프리뷰 QML의 `forceActiveFocus()`가 실패 (`activeFocus: false`), 키보드 이벤트가 프리뷰에 전달되지 않음.

**근본 원인:**
- Layer-shell `setKeyboardInteractivity()` + `requestActivate()`는 Wayland 비동기 프로토콜
- `invokeMethod("startKeyboardNavigation")`가 동기적으로 실행되어 `forceActiveFocus()` 시점에 윈도우가 아직 active가 아님
- `KeyboardInteractivityExclusive`를 사용해도 즉시 반영되지 않음 (compositor round-trip 필요)
- 두 서피스가 동시에 `Exclusive`를 설정하면 충돌

**해결:**
- 프리뷰 키보드 네비게이션을 독 서피스에서 처리 (단일 서피스가 항상 키보드 보유)
- PreviewController에 C++ 프로퍼티 (`previewKeyboardActive`, `focusedThumbnailIndex`) 추가
- 독의 `Keys.onPressed`에서 `PreviewController.previewKeyboardActive` 여부로 분기
- 프리뷰 QML은 C++ 프로퍼티 바인딩만 (포커스 링, 접근성)

**핵심 교훈:**
- Layer-shell 서피스 간 키보드 포커스 전환은 신뢰할 수 없음 — 항상 단일 서피스에서 키보드 처리
- `QWindow::activeChanged` 시그널 + 재시도 패턴은 안전장치로만 사용 (주 로직에 의존 금지)
- 멀티 서피스 앱에서는 키보드 이벤트를 하나의 "컨트롤러" 서피스에 집중시킬 것

---

## N. NotificationManager::Notifications가 외부 앱에서 항상 0행 (2026-02)

**증상:** `NotificationManager::Notifications` C++ 인스턴스 생성 후 `notify-send`를 보내도
`rowCount()` = 0, `rowsInserted` 시그널 미발생.

**근본 원인** (바이너리 분석으로 확인):
- `Notifications::componentComplete()` → `createNotificationsModel()` → 싱글톤 `NotificationsModel` 생성
- `NotificationsModel` 생성자에서 `connect(Server::self().notificationAdded, ...)` 연결
- `Server::self()`는 **프로세스 내** 서버 싱글톤 — `Server::init()` 없이는 알림 수신 불가
- 실제 `notify-send`는 plasmashell의 `Server`로 전달 → 크레마 프로세스의 `Server::self()`는 공백

**오해:** `classBegin()` + `componentComplete()` 수동 호출로 해결된다고 생각했으나 무관.
**진짜 문제:** 소스 모델 타입이 잘못됨 (`NotificationsModel` vs `WatchedNotificationsModel`).

- **방법 1 (권장)**: 커스텀 D-Bus 감시자 직접 구현
  - `/NotificationWatcher` 경로에 `org.kde.NotificationWatcher` 객체 등록
    (`ExportScriptableSlots`)
  - `org.kde.NotificationManager.RegisterWatcher()` 호출
  - plasmashell이 `Notify()`와 `CloseNotification()` 슬롯을 호출
  - `NotificationClosed`는 Freedesktop 서비스의 broadcast signal로 구독
- **방법 2**: QML 엔진에서 `WatchedNotificationsModel` 인스턴스 생성

**상세 분석:** `docs/kde/notification-badges.md` 섹션 "CRITICAL BUG" 참조

**핵심 교훈:**
- KDE 라이브러리의 "proxy model" 클래스가 반드시 올바른 소스를 사용하는지 바이너리 수준에서 검증 필요
- `QQmlParserStatus::componentComplete()` 수동 호출 = 소스 모델 생성 트리거이지만, 어떤 소스인지는 별개 문제
- 외부 D-Bus 서비스의 알림을 수신하려면 D-Bus 감시자(watcher) 프로토콜 직접 구현이 가장 안전

## 7. Layer-shell 출력 고정: QWindow::setScreen 불충분 + Plasma primary ≠ Qt primary (2026-09, issue #18)

**증상:** 듀얼 출력 kwin --virtual에서 (a) "All Screens" 모드의 두 번째 독/프리뷰가 Virtual-1이 아닌 Virtual-0에 붙고, (b) PrimaryOnly 독이 Plasma primary가 아닌 첫 번째 wl_output에 생성됨.

**근본 원인 (2개):**
1. `QWindow::setScreen()`은 layer-shell surface에 무시됨 — QtWayland에서 surface가 map될 때 platform window가 primary `wl_output`을 다시 유도함. WAYLAND_DEBUG로 `get_layer_surface`가 `setScreen(Virtual-1)` 후에도 `wl_output#23`(Virtual-0)을 바인딩함을 확인. 올바른 핀은 `LayerShellQt::Window::setScreen()` — `QWaylandLayerSurface` 생성자가 `m_interface->screen()`(LSQt-level)을 먼저 읽고, 그 다음 `window->screen()`을 fallback으로 읽기 때문 (qwaylandlayersurface.cpp:29-46).
2. `QGuiApplication::primaryScreen()`은 registry가 최초로 알린 `wl_output`일 뿐이며, QtWayland에서 `primaryScreenChanged`는 발생하지 않음. KWin의 per-user 우선순위(=System Settings display page가 `kde_output_device_v2`로 편집하는 것)는 **`kde_output_order_v1`** 프로토콜로만 publish됨 — plasmashell도 panel 배치에 이것을 사용. upstream은 프로토콜을 "DE implementation detail"로 취급해 XML을 설치하지 않으므로 vendoring이 필요 (src/protocols/kde-output-order-v1.xml, MIT-CMU).

**해결책:**
- `DockPlatform::setScreen(QScreen*)` 추가 → `WaylandDockPlatform`에서 `window->setScreen()`(pre-show geometry용)과 `layerWindow->setScreen()`(surface pin)을 모두 호출. `DockView::initialize`에서 show() 전에 호출.
- `OutputOrderMonitor` 싱글턴으로 kde_output_order_v1을 소비하고 모든 `primaryScreen()` 사용처를 대체. order 변경 시 shell 재생성 (layer surface는 생성 시에만 출력 바인딩). 프로토콜 없으면 primaryScreen() 폴백.
- 모니터를 의도적으로 leak: Qt Wayland platform teardown 후에 wl_proxy destroy 시 크래시 방지.

**핵심 교훈:**
- 헤더/문서만으로 API 정확성을 판단하면 안 됨 — `setScreen`이 "존재"하더라도 wire-level 바인딩을 WAYLAND_DEBUG로 검증해야 함.
- "Plasma primary"는 Qt 개념이 아니라 compositor published 상태; kde_output_order_v1을 쓰는 게 Plasma-first 원칙에도 부합.

## 8. A QML handler must not destroy its own engine: app-wide UI owned by a per-screen object (2026-09, issue #16)

**Symptom:** Choosing another "Monitor mode" in Settings aborted Krema (SIGABRT, `Object ... destroyed while one of its QML signal handlers is in progress`, BehaviorPage.qml:102). Issue #16.

**Root cause:**
- `BehaviorPage.qml` `onActivated` writes `DockSettings.monitorMode`; `MonitorModeChanged` is connected directly to `MultiDockManager::setMonitorMode()`, which destroys every `DockShell` synchronously.
- Each `DockShell` owned a `SettingsWindow` (and its `QQmlApplicationEngine`), so the engine running the handler was deleted from inside the handler; Qt calls `qFatal()` in `QQmlData::destroyed()`.
- Same teardown: `PreviewController` never deleted its preview `QQuickView` (one leaked `krema-preview` surface per rebuilt shell), and it outlived `DockView`, so `PreviewPopup.qml` bindings re-ran against a null `DockView` (`Cannot read property 'edge' of null`).
- Second mechanism on the same flow: `createShellForScreen()` called `setScreen()` on a view left at (0,0). `QWindowPrivate::create()` re-derives the screen from the geometry, so every non-primary dock moved to the primary screen and emitted `screenChanged` while its platform window was being created; `DockView::handleScreenChanged()` then ran `hide()`+`show()`, re-entering `QWindow::create()`. The first `QWaylandWindow` leaked with a dangling `QWindow` pointer, and its next layer-surface configure crashed Krema (typically when Settings was opened after switching back from "All monitors").

**Fix:** One `SettingsWindow` owned by `MultiDockManager` (declared before `m_shells`), shells hold a non-owning pointer and take the interaction lock when created while the dialog is open. Settings QML calls the stateless `SettingsWindow.isStyleAvailable()` instead of a per-dock `DockView`. `DockShell` owns `PreviewController` (which owns its view) and destroys it before `DockView`.
Each view is also positioned on its target screen before creation, and `handleScreenChanged()` does nothing while no platform window exists.

**Rejected:** Queued connection / `deleteLater` for the rebuild: no abort, but the open dialog still disappears with the shell that owned it.

**Key lessons:**
- Application-wide UI (dialogs, their QML engines) must be owned at application scope, never by objects that settings changes recreate.
- Objects created while a ref-counted lock holder is already active must take the lock themselves; a transition signal will not arrive for them.
- Windows that share another view's QML engine must be destroyed before that view.
- `QWindow::setScreen()` alone does not pin a not-yet-created top-level window: move it into the screen's geometry too. Never recreate a surface (`hide()`/`show()`) from a `screenChanged` emitted during creation.
- Regression: `tests/integration/test_settings_lifecycle.cpp` (runs under `kwin_wayland --virtual`, see `tests/run-with-kwin.sh`).

## 9. LayerShellQt < 6.6: no `Window::setScreen`, and `Window::get()` already creates the platform window (2026-09)

**Symptom:** After #23, master no longer compiled on Debian 13 / Ubuntu 25.04 (LayerShellQt 6.3.4: `'class LayerShellQt::Window' has no member named 'setScreen'`). A compile-only fix still put every dock and preview on the first output (WAYLAND_DEBUG: `get_layer_surface(..., wl_output#20, 2, "krema-dock")`, where `wl_output#20` is Virtual-0, while Virtual-1 was the Plasma primary; "All monitors" stacked both docks on Virtual-0).

**Verified API history (layer-shell-qt tags):** `Window::setScreen`/`screen` since v6.6.0 (commit 430ad36); `setDesiredSize` since 6.4; `ScreenConfiguration` deprecated in 6.6. In 6.3–6.5 `QWaylandLayerSurface` binds `QWindow::screen()` (ScreenFromQWindow, the default) when the surface is created on show, and `Window::Window()` calls `window->create()`.

**Root causes (compat path, `KREMA_COMPAT_NO_LAYERSHELL_SCREEN`):**
1. `Window::get()` creates the platform window, and QtWayland re-derives `QWindow::screen()` from the still-empty geometry, so `DockView` read back the primary screen before pinning it.
2. On a created QtWayland toplevel, `QWindow::setPosition()` runs `screenForGeometry()` from the stale origin and moved the preview back to the old screen (QtWayland pins a created toplevel to its screen origin anyway, `fixedToplevelPositions`).

**Fix:** capture the assigned screen before `setupWindow()`, set `QWindow::screen` plus `ScreenFromQWindow`, and position only windows without a platform window.

**Key lessons:**
- A compile-only compat branch is not a fix: check the wire-level `get_layer_surface` output against the old library too.
- `-D_HAVE_LAYERSHELLQT_SET_SCREEN=OFF` exercises the compat code on a new distro, but only a real old LayerShellQt (Debian 13) reproduces the `create()` in `Window::get()`.

## 10. Destroy JavaScript-owned windows before their QML engine (2026-09, issue #27)

**Symptom:** On Debian 13 (Qt 6.8.2, KF 6.13), Krema segfaulted in `QQmlComponent::~QQmlComponent()` when it quit while the Settings window was still being built or was open. With the real binary, quitting 0 ms after opening Settings crashed 3 out of 3 times, 50 ms 2/3, 300 ms 1/3, and 3 s 0/3. Fedora 44 (Qt 6.11) never crashed, including with kirigami-addons 1.7.0 built from source.

**Cause:** `ConfigurationView.open()` creates `ConfigWindow` with `component.createObject(...)`. On every kirigami-addons version (1.7–1.13) the window has no QObject parent and has `QQmlEngine::JavaScriptOwnership`. Passing `root.window` in 1.12+ only sets `transientParent`. `~SettingsWindow` deleted the engine with the window alive, so the engine's teardown sweep (`QV4::QObjectWrapper::destroyObject`) destroyed the window tree, which crashes on the Debian 13 stack.

**Rule:** An owner of a `QQmlEngine` destroys every top-level window created in that engine, including JS-owned windows it did not construct, before deleting the engine. Keep `QPointer`s to them (closed windows with a pending `deleteLater()`/`destroy()` included), `disconnect()` them from the owner first so no close handling runs from the destructor, then `delete`. Deleting cancels pending deferred deletions, and `QtObject` properties such as `configViewItem` become null.

**Not fixed here:** Kirigami's `ScrollablePage` (`src/controls/ScrollablePage.qml:276-277` on master) logs `TypeError: Cannot read property 'flickable' of null` whenever a page is destroyed. This already happens on every normal Settings close. It is upstream.

## 11. The layer-shell namespace is the window type in KWin (2026-09, issue #16)

**Symptom:** Show Desktop (Meta+D) hid the Krema dock, while Plasma panels stayed.

**Cause:** The dock used the namespace `"krema-dock"`. KWin derives a layer surface's window type only from its namespace (`layershellv1window.cpp` `scopeToType`); anything outside its short list (`dock`, `desktop`, `notification`, `tooltip`, ...) becomes `WindowType::Normal`. `Workspace::setShowingDesktop()` hides every window whose `breaksShowingDesktop()` is true, which includes every normal window. Observed in KWin `--virtual`: `dock=false hiddenByShowDesktop=true` with `"krema-dock"`, `dock=true hiddenByShowDesktop=false` with `"dock"`.

**Fix:** The dock surface uses the namespace `"dock"`. `krema_showdesktop_tests` (tests/kwin) toggles Show Desktop over D-Bus and reads KWin's verdict through a test-only scripted effect.

**Key lessons:**
- The namespace is not a free-form label on KWin: pick it from KWin's type table for the surface's role.
- Scripted KWin effects only load when `animationsSupported()`; the software-rendered virtual backend needs `KWIN_EFFECTS_FORCE_ANIMATIONS=1`.

## 12. The overflow reserve must fit what opens on that side, per orientation (2026-09, found auditing PR #15)

**Symptom:** On left/right docks the launcher tooltip was cut off after ~28px. KWin `--virtual`, left dock: surface 108x768, tooltip at x=80 with width 171 ("System Settings Launcher a"), so 80..251 lay mostly outside the surface.

**Cause:** `surfaceHeight()` reserves `max(zoomOverflow, tooltipReserve)` in the axis perpendicular to the dock edge. `tooltipReserve` was 36px, enough for the tooltip's height above/below a horizontal panel, but vertical docks open the tooltip beside the panel, where its width (not height) must fit. The compositor clips everything outside the layer surface.

**Fix:** QML publishes `DockView.sideTooltipReserve` (gap + a font-derived max tooltip width of 15 gridUnits; longer names elide). Vertical docks use it as the tooltip reserve; horizontal docks keep 36px. The input region still follows the panel rect, so the wider transparent surface does not take clicks from windows beside the dock. `krema_tooltip_tests` (tests/kwin) checks the tooltip lies inside the surface on all four edges.

**Key lessons:**
- A perpendicular reserve sized for one orientation is wrong for the other: size it from what actually opens on that side.
- Growing the surface is safe only because the input region is set from the panel rect, never from the surface size.

## 13. A private Plasma QML module disappeared; Qt.createComponent failed silently (2026-09)

**Symptom:** On Fedora 44 (Plasma 6.7.5) app badges and progress bars sent over the Unity LauncherEntry API never showed on dock icons.

**Cause:** `DockItem.qml` created `SmartLauncherItem` with `Qt.createComponent("org.kde.plasma.private.taskmanager", "SmartLauncherItem")`. plasma-desktop 6.6 (commit `4bff79ad`, "Port to plasma_add_applet") compiled that module into the task manager applet plugin, so `qt6/qml/org/kde/plasma/private/taskmanager` no longer exists. The component was never Ready, and the `status` check skipped creation without a log line.

**Fix:** `LauncherEntryTracker` (C++) receives `com.canonical.Unity.LauncherEntry.Update` itself, following the upstream backend semantics; see [notification-badges.md](notification-badges.md). `krema_launcher_entry_tests` sends real D-Bus signals and checks the dock item's badge and progress bar.

**Key lessons:**
- A private module is not a dependency Krema can keep: when the protocol underneath is public (here a D-Bus signal), implement the protocol.
- A silent fallback (`if (comp.status === Component.Ready)`) hides a missing feature. Cover each feature with a test that observes the visible result.

## 14. Running KWin + AT-SPI E2E in an unprivileged container (2026-09, tests/appium)

Verified while building the `tests/appium` harness (KWin 6.7.5, Qt 6.10, KF 6.30, Fedora 43 image):

- **`setcap -r kwin_wayland`**: Fedora's `kwin_wayland` ships `cap_sys_nice=ep`. An unprivileged container's bounding set lacks CAP_SYS_NICE, so `execve()` fails with EPERM before `main()` — drop the file capability in the image instead of running with `--cap-add`/`--privileged`.
- **KWin 6.7 needs a DRM device for OpenGL**: the virtual backend opens a DRM device via libdrm (vgem through its primary node is the exception); without `/dev/dri` it falls back to QPainter, and then ScreenShot2 answers every request with `Error.Cancelled` and `zkde_screencast` (KPipeWire thumbnails) is disabled — `ScreencastManager` requires `OpenGLCompositing`. Host fix: `modprobe vgem` (or the out-of-tree `tests/appium/setup-vgem.sh`) so `--virtual` gets a render node. A KMS-only card (vkms) driven by KWin's DRM backend also composites with OpenGL, but without logind/seatd in the container KWin opens devices through its noop session, which only works since KWin 6.5 — so the harness dropped that path and uses vgem + `--virtual` on every KWin version. Docker-on-VM setups (OrbStack, Docker Desktop) have no vgem; use a generic-kernel VM (Lima).
- **ScreenShot2 PNGs have alpha**: the dock surface's empty areas are alpha-0, so luminance/pixel comparisons must alpha-composite over a known background (the harness uses white) before diffing.
- **inputsynth press/release must be one W3C action chain**: selenium-webdriver-at-spi spawns a fresh `inputsynth` per `/actions` call and interpolates pointer moves from (0,0), so a press in one call and the release in the next loses the held button and teleports the pointer. `drag()` issues press→hold→move→release in a single chain; the chain must start by moving to the last known pointer position.
- **`Qt::Popup` windows (QMenu) are never in AT-SPI**: `QAccessibleApplication` builds children from `topLevelWindows()` and skips popups. Drive the menu via its KWin window (screen geometry) plus keyboard navigation over the known enabled-entry order (`krema_e2e.context_menu_entries`).
- **Meta+F5 collides with a KWin default**: KWin's `MoveMouseToFocus` ("Move Mouse to Focus") owns Meta+F5 in stock KWin, so a `focus-dock` bound to it never receives the real key press, and kglobalacceld < 6.7 drops the contested key from the second component entirely. Krema's default was therefore moved to Meta+Alt+D, which no stock Plasma 6 component claims. Before choosing a global shortcut default, check it against KWin's and plasmashell's defaults; `invokeShortcut("focus-dock")` over D-Bus works regardless of the key.

## 14. Running the AT-SPI suite on older distro stacks (2026-09, tests/distro)

Verified while building Tier 3 (`tests/distro`, `tests/appium` run on 12 distros' own KWin/Qt/KF):

- **vgem is a faux device since kernel 6.15**: KWin < 6.5 (debian-13, ubuntu-25.04/25.10, opensuse-leap-16.0) recognises vgem only on the platform bus — libdrm < 2.4.126 cannot enumerate faux devices at all, and KWin < 6.5 opens a faux vgem's render node where dumb-buffer allocation fails. Both end in QPainter compositing (no ScreenShot2, no screencast). Fix: build vgem out-of-tree registered as a platform device (`tests/appium/setup-vgem.sh`); a packaged `modprobe vgem` on kernel >= 6.15 is not enough.
- **The edge barrier holds back injected motion up to KWin 6.5**: KWin makes the pointer push 100 px against the border between two outputs (`kwinrc` `[EdgeBarrier]`). Until 6.5 `PointerInputRedirection::applyEdgeBarrier()` counts absolute motion too, so a fake-input move to the other output stops short of its target, while 6.6 and later only hold back relative motion. `test_set008_*` failed on debian-13 and opensuse-leap-16.0 with two outputs: the pointer had stayed on the first one. `tests/appium/entrypoint.sh` turns the barrier off.
- **KWin permission checks are also xdg-activation gating**: with `KWIN_WAYLAND_NO_PERMISSION_CHECKS=1` KWin never reads `X-KDE-Wayland-Interfaces`, so no client is privileged. On KWin < 6.5 a non-privileged client can obtain an xdg-activation token only while it owns the active surface — a packaged dock could not raise its own Settings window from its context menu (`test_set001` failed on debian-13/ubuntu-25.04/25.10). Tier 3 therefore runs with checks on (`tools/run-permission-checks.patch`, `KWIN_WAYLAND_NO_PERMISSION_CHECKS=0`): the installed `com.bhyoo.krema.desktop` declares the interfaces, so krema is privileged — which doubles as a packaging-contract test. A source-tree krema has no matching desktop file and must keep the bypass.
- **TasksModel windows come only from `org_kde_plasma_window_management`**: `WaylandTasksModel` uses no D-Bus for the window list. If KWin denies the bind (interface missing from `X-KDE-Wayland-Interfaces` with checks on) or never advertises the global, the model stays empty (launchers only, no `IsWindow` rows) and libtaskmanager logs only "The PlasmaWindowManagement protocol hasn't activated in time". Check KWin's log for "not in X-KDE-Wayland-Interfaces of".
- **Qt < 6.9 reports AT-SPI rects that ignore Item scale**: a zoomed DockItem's rect has the scaled top-left corner but the untransformed size, so `Rect.of(item).width` never changes under zoom. `painted_rect()` recovers the zoom factor from how far the corner rose (`EXTENTS_IGNORE_SCALE`); Qt >= 6.9 returns the scaled rect. Never compare scaled widths through the raw AT-SPI rect.
- **Qt 6.11 changed AT-SPI roles**: `QQuickPage` moved from PageTab (`page_tab`) to Pane (`panel`), and since every `QQuickControl` is accessible, `ApplicationWindow`'s content adds a `filler` level above the PageRow — and the page stack's own role still differs across distro Qt/Kirigami (`panel`, `layered_pane`). Match structure by children, not by role (`PAGE_ROLE`, `SETTINGS_STACK_XPATH` in `krema_e2e/krema.py`).
- **`XDG_MENU_PREFIX=plasma-` is required for KService on Debian**: KService resolves desktop files (dock item names, icons) through `${XDG_MENU_PREFIX}applications.menu`; startplasma exports it, but the harness's bare session does not, and Debian/Ubuntu ship only `plasma-applications.menu` (Fedora also has redhat-menus' `applications.menu`, which masked the issue there). The Tier 3 image exports it like a real Plasma session (`tests/distro/image/Dockerfile`).

## 15. A visible preview can still have a pending Wayland input region (2026-10, issue #55)

**Symptom:** A pointer entering the preview soon after AT-SPI reported it
visible could rest inside the popup while the 200 ms hide timer closed it.
The baseline regression entered after 33 ms and failed during a 500 ms hold.

**Cause:** QtWayland's `setMask()` sent `wl_surface.set_input_region`
without a commit. The compositor applied the new region only with the
first rendered frame, previously observed 100–190 ms later. Waiting for
painted pixels in the screenshot tests avoided that interval and hid the bug.

**Fix:** Commit each changed preview mask on the existing native Wayland
surface, including the hidden 1x1 mask. Cache the mask to avoid redundant
commits, and leave the initial pre-show mask to Qt's configure sequence.
See [the verified API and build dependencies](wayland-layer-shell.md#publishing-a-changed-preview-mask).

**Key lessons:**
- AT-SPI visibility, committed input state, and painted pixels are separate observations.
- Keep fast-entry regression coverage separate from layout/paint waits needed for precise thumbnail and close-button clicks.
- A 500 ms visible hold tests pointer acceptance beyond the existing hide delay; it does not prove stationary-pointer recovery or every possible timing race.

## 16. Keep Qt event dispatch alive while waiting for a compositor helper (2026-10, native virtual-output stress)

**Symptom:** In the configured 30-repeat combined virtual-output batch, 18 repetitions passed; the 19th repetition timed out in `runKscreenDoctor` at the existing 15-second deadline (seed `2418441708`).

**Verified Qt API (Qt 6.10.3):**
- A fresh `QProcess` enters `Starting` before `start()` returns; startup failure ends in `NotRunning` with `QProcess::FailedToStart`, distinct from a normally started process that exits nonzero. Verified for Qt 6.10.3 with `/usr/include/qt6/QtCore/qprocess.h` and the native process contract probe.
- `QTest::qWaitFor(predicate, timeout)` dispatches `QEventLoop::AllEvents` and sends posted `QEvent::DeferredDelete` events while checking the predicate. Verified in `/usr/include/qt6/QtCore/qtestsupport_core.h`.

**Wait-path defect:** A blocking `QProcess::waitForFinished()` does not dispatch queued Qt GUI work while the compositor command runs. The observed timeout demonstrates the wait failure; the exact KWin backend cause remains unproven.

**Required fix:** After starting the process, wait once for `QProcess::NotRunning` with `QTest::qWaitFor` and the existing 15-second deadline. Reject `FailedToStart`, then preserve the existing normal-exit and nonzero-exit diagnostics.

**Key lesson:** Keep the Qt GUI responsive during external compositor commands; do not infer a specific child semantic dependency from a blocked wait.

## 17. Own deferred geometry work in the QML tree (2026-10, issue #14)

**Symptom:** Changing monitor mode with Settings open destroyed a dock while
its deferred geometry callbacks were still pending. The callbacks reported
`DockVisibility is not defined` or an invalid function context.

**Fix:** Replace the geometry path's `Qt.callLater()` callbacks with an
item-owned zero-interval timer and a dock-owned 50 ms relayout debounce.
Restart them only on relevant layout or model changes; owner teardown cancels
pending work. Keep the geometry proxy owned by its delegate even though its
visual parent is the dock root.

**Key lesson:** Deferring work until layout settles does not make that work
safe across engine teardown. Give callbacks the same lifetime as the items
they read. A single-shot debounce is not polling and must not be restarted by
hover-animation frames.

## 18. Size the preview surface from the popup's laid-out extent (2026-10, vertical grouped preview)

**Symptom:** A grouped preview on a left or right dock could lay out a thumbnail row wider than the native preview surface. The compositor clipped the last thumbnail, and a click at that location could reach the window underneath.

**Cause:** The native surface used a fixed 400px perpendicular extent while QML sized the popup from the actual thumbnail row.

**Fix:** Keep 400px as the minimum transition size, then grow the native perpendicular extent from the QML-reported popup size, limited by the output extent available after the dock-side anchor margin and reserved panel bar. The input region remains the exact visible popup rectangle. The existing unbounded row can still exceed the available output; wrapping or scrolling is outside this fix.

**Key lessons:**
- A layer surface must follow the content it hosts; a fixed reserve is only a safe minimum.
- Anchor margins reduce the available output extent and must be included when constraining a surface.
- Growing a transparent surface is safe only when the input region remains limited to visible content.

## 19. Preserve a positive layer-surface size before changing orientation (2026-10, PR #73)

**Symptom:** CI reported a fatal layer-shell protocol error: a zero-width surface
without both left and right anchors. KWin terminated the client's Wayland
connection.

**Cause:** [INFERENCE] The source changes anchors before replacing the old
zero-axis desired size. During a horizontal-to-vertical transition, zero width
can therefore coexist with left, top, and bottom anchors, which is invalid if
committed. The failing run did not capture the exact commit timing.

**Fix:** Before applying new anchors, pass the current positive `QWindow::size()`
through the existing `setSize()` path. Skip the step while either dimension is
zero, including the initial `0x0` window. The compositor can then process the
anchor transition with a valid intermediate size; normal `DockView` sizing
restores the final zero-axis stretch afterward.

**Key lesson:** A layer-shell zero size is a compositor instruction only after
the matching double anchor exists. During live anchor replacement, preserve a
positive current size instead of inventing a fallback size or adding a new API.

## 20. A per-point Wayland roundtrip can dominate recorded input time (2026-10, tests/appium)

**Symptom:** In the fast preview-entry measurement the recorded input
phase took 206.109 ms of a 209.820 ms elapsed run (CI run 37183970965)
while valid geometry arrived in under 4 ms after first visibility. A
strict 190 ms fresh-entry case failed.

**Cause:** Upstream inputsynth roundtrips the Wayland connection after
every `pointer_motion_absolute`, so a hover path's zero-duration steps
each paid a server roundtrip. The recorded cost was dominated by
`move_path` transport rather than popup geometry or state polling (that
readiness was already under 4 ms); the compositor's per-roundtrip
processing cost was not separately measured. Reducing redundant
per-motion synchronization was supported by the before/after runs.

**Fix (test tooling only; `src/` unchanged):** `tools/inputsynth-fixes.patch`
flushes each zero-duration mouse move immediately, in request order, and
marks it pending on the chain's worker thread; one end-of-chain roundtrip
(or a later action's own barrier) confirms all pending motion before the
chain is answered. The pending flag is thread-local, so a concurrent
chain's barrier cannot clear it, and a failed flush falls back to the
previous per-point roundtrip. Positive-duration moves, pen, touch, key,
button, wheel and pause behaviour are unchanged. The same Leap control
then passed 201 tests (13 skipped, 0 failed), including all three strict
fresh-entry cases at 150.789/67.095/69.204 ms and all six previously
failed cases (run 37190253025). Oracles unchanged: 190 ms max elapsed, 3
fresh opens, 500 ms hold, 2 motion points, 5 ms step.

**Key lessons:**
- A roundtrip acknowledgement proves only that the server processed the
  request — it is not proof Qt consumed the event or that the
  client-visible effect landed.
- These latencies are per-run measurements, not guarantees: the patch
  removes roundtrips, it does not promise a deterministic sub-15 ms or a
  fixed 5 ms server/Qt dwell.
- Batching to the chain barrier preserves request ordering without paying
  a blocking roundtrip per point.

## 21. Move a reservation between layer surfaces in one re-arrange (2026-10, issue #90)

**Symptom:** With the gap measured from panels, switching "Measure gap
from" or restarting Krema left an already-maximized window at the wrong
size while KWin's MaximizeArea was already correct again: full output
height under the dock ([0,0,1024,768] against a 696 px work area), or
shrunk by a doubled reservation (604 against 686). Distro E2E, KWin
6.3-6.7, several distros per run.

**Cause:** The Always visible reservation moves between the dock surface
and the probe surface (see [the probe](kwin-scripting.md#probe-surface-for-reserved-space)).
Done in two steps (the dock's next frame after the probe's commit, or the
probe destroyed before the dock committed), KWin re-arranged twice in
quick succession, and the maximized window kept the intermediate size.

**Fix:** Change both surfaces in one flush: set both zones and commit the
two mapped surfaces back to back, or commit the dock surface and destroy
the probe together. A dock surface that is not mapped yet never gets a
reservation while the probe carries it, so startup has only one step.

**Key lessons:**
- A maximized window converging after one work-area change does not mean
  it converges after two quick ones.
- A probe report can be stale across an edge change; give the probe a
  shape that says which edge it measures instead of trusting its position
  along the edge (KWin centres it in the space left by perpendicular panels).

## 22. Preserve logical launcher slots through startup task replacement (2026-10, related to issue #105)

**Symptom:** Opening a pinned app changed the visible order from `[A, B]`
to `[B, A]` when its first window replaced a startup notification.
No change to the launcher configuration on disk was observed; the
incorrect order persisted in the in-memory history.

**Cause:** A real startup task occupied A's correct slot with `IsStartup=true`,
`IsLauncher=false`, and an empty `WinIdList`. Plasma 6.8's
[`WaylandStartupTasksModel`](https://invent.kde.org/plasma/plasma-workspace/-/blob/Plasma/6.8/libtaskmanager/waylandstartuptasksmodel.cpp)
sets `IsStartup` and delegates the other roles to
[`AbstractTasksModel`](https://invent.kde.org/plasma/plasma-workspace/-/blob/Plasma/6.8/libtaskmanager/abstracttasksmodel.cpp),
whose defaults are `IsLauncher=false` and an empty window-ID list.
Startup removal, the cold launcher's return, window insertion, and the
cold launcher's hiding coalesced into one queued reconciliation pass.
The settled snapshot still had A's valid launcher URL and slot, but the
repair accepted only cold launcher rows (`IsLauncher=true`). It excluded
the startup row, saved `[B, A]` as settled history, and used that history
to restore the wrong order in the next pass.

**Fix:** Restore each pinned URL's settled slot regardless of whether its
previous row was a cold launcher, startup task, window, or group. Use the
earliest representative when rows share a launcher slot. Preserve settled
history when a setter receives the same normalized launcher list. When
the list changes, seed its new pinned order without moving unpinned
anchors. Keep manual ordering instead of sorting every row by configuration
order.

**Key lesson:** A task's row type changes during launch; its pinned URL
retains its logical slot. Regression QA must observe an actual startup
task in slot 0 with no window, then hold parent GUI event dispatch while
startup completion and window creation arrive. After one coalesced repair,
the required order is `[W0, L1, L2]`; launching B must produce
`[W0, W1, L2]` with the launcher list unchanged. Failure to observe the
startup task is a fixture failure, not a passing test. Ordinary window
insertion alone does not exercise this transition.

## 23. Deliver native pointer input before requesting a launch (2026-10, native launch-order fixture)

**Symptom:** Scratch traces showed the test layer remaining inactive for
15 seconds before `requestNewInstance()`. A protocol trace of the late-device
probe showed KWin processing the injected press and release before Qt's first
`wl_seat.get_pointer`. Qt received neither button event, and no launch was
requested. Creating the same persistent device before `QApplication` let Qt
bind its pointer before the gesture and receive the paired events. This
identifies the probe's input loss; the historical CI job's exact failure
branch remains unknown.

**Cause:** The fixture created its first fake pointer after Qt initialized a
keyboard-only seat. The injector's `wl_display_roundtrip()` acknowledged
requests on its own connection; it did not wait for Qt to receive the new seat
capability, bind `wl_pointer`, or dispatch input. The fixture also coupled an
ordinary mouse launch to `QWindow::isActive()`. Krema's dock uses
`KeyboardInteractivityNone` for this action. On the traced Qt/KIO stack, the
native pointer press supplies the seat and serial needed for a launch token
without keyboard focus.

**Fixture change:** Create one persistent fake pointer before the parent's
`QApplication`, and configure the layer as `KeyboardInteractivityNone` before
showing it. Arm one launcher position and an input deadline before injecting
the gesture. Request the launch only from the target window's actual
spontaneous left-button release after a matching press inside its input
rectangle, rejecting cancelled or dragged gestures. Resolve the model index
at delivery and start the launch clock immediately before
`requestNewInstance()`. Keep child IPC waits outside the input callback.
Missing input or a missing launcher index fails the fixture without a direct
or delayed fallback. The existing 15-second deadline and 5-second
startup-feedback lifetime remain unchanged.

**Regression setup ordering:** `IsActive` can already be true when
`requestActivate()` queues its Wayland request. After activating the foreign
task, enqueue a nonblocking `wl_display_sync` on Qt's connection and let Qt
dispatch its callback. Require that acknowledgement and the existing focus
predicates before the gesture. Keep the foreign task's active-role snapshot
before releasing the startup child; it does not assert continuous seat focus
after the child maps.

**Key lesson:** Observe input delivery in the receiving client and trigger the
action from that event. An injector acknowledgement or cached keyboard-focus
state does not establish that Qt received a mouse click.

## 24. Bound QTimer arms and observe direct D-Bus owner replacement (2026-10, PR #128)

**Symptoms:** On Qt 6.8.2, a 30-day DND deadline left the expiry timer inactive
after a negative-interval warning. Direct notification-server replacement
did not register Krema with the new server. Direct StatusNotifierWatcher
replacement left old attention state visible and missed the new snapshot.
Both handover regressions also failed on Qt 6.10.3; its long-DND control passed.

**Causes:** A chrono duration did not remove QTimer's int-millisecond limit
on older Qt. The tracker passed a value above `INT_MAX` without bounding it.
The lifecycle callbacks watched only appearance and disappearance; a
nonempty-to-nonempty owner change crossed neither boundary. Tests covered a
short deadline and service stop/start, not these two boundary conditions.
Some SNI loss checks already started false, so they could pass without a reset.

**Fix:** Clamp every existing DND expiry arm to `[1, INT_MAX]` milliseconds.
Keep the absolute Until deadline authoritative: a timeout rereads it and
rearms when necessary. Use one `serviceOwnerChanged` handler per watched
notification/SNI-watcher service, invalidating pending generations before
registering or querying the new owner. Clear the old SNI snapshot on every
owner change without changing active unread notification state.

**Regression oracles:** Require an active `INT_MAX` arm for a 30-day deadline;
an early emitted timeout must keep DND active without advancing the clock.
A short rewritten deadline must expire on the real clock, and cancellation
must stop its arm. Prove handovers with different, nonempty old/new unique
bus names; require exactly one new notification registration and an observable
new notification, plus replacement of old SNI attention by the new snapshot.
For ordinary SNI owner loss, establish true before loss and observe false
before restarting the watcher.

**Timer oracle detail:** Qt 6.8's Unix dispatcher rounds long coarse timers to
seconds. A valid `INT_MAX` arm can therefore have slightly more than `INT_MAX`
milliseconds remaining. Its legacy `QTimer::remainingTime()` result can overflow;
`remainingTimeAsDuration()` wraps that same narrowed result. The native Qt 6.8.2
probe reported an active timer with 2147484190 ms remaining in the dispatcher
but -2147483105 through the legacy getter. Use the public chrono overload
`QAbstractEventDispatcher::remainingTime(timer->id())` to assert the actual
scheduled duration is positive, alongside the active and exact-interval checks.
Its `Qt::TimerId` overload was verified in the installed Qt 6.8 header and
Qt 6.8.2 source; do not change production timing to accommodate an int getter.

**Key lesson:** Test the platform boundary that failed, not a nearby healthy
case. A timeout signal does not advance time, a stop/start is not a gapless
handover, and false-to-false cannot prove that owner loss cleared state.


## 25. Keep requested gap, render reserve, and window reservation separate (2026-10, issue #90)

**Evidence:** With an 18 px requested gap, the old implementation produced 32 px of inward render reserve and a 27 px window reservation; the new implementation kept the effective gap at 18 px.

**Key lesson:** Treat the requested gap, the inward render reserve needed to contain shadows, and the window-system reservation as separate quantities. Shadow containment must not silently change either the visible gap or the reserved work area.

## 26. Settle panel-motion reservations from the displayed property (2026-10, panel motion)

**Root cause:** Qt documents that `stopped` and `finished` are emitted for standalone animations, not animations used inside a `Behavior` or `Transition`. A reservation release wired to a `Behavior` animation handler therefore never runs.

**Key lesson:** Settle lifecycle state when the displayed property commits its current target in C++, rather than inferring completion from a QML animation callback. See [Qt Quick Animation::stopped](https://doc.qt.io/qt-6/qml-qtquick-animation.html#stopped-signal).

## 27. Validate the final launcher URL before every pin addition (2026-10, PRs #137/#155)

**Cause:** An ID derived from `TaskManager::appDataFromUrl()` does not prove
that the final local URL resolves to an installed service. A plausible
`.desktop` name, including a repeated suffix, can still identify an unknown
local file.

**Fix:** Resolve local entries through their canonical installed desktop file,
require a nonempty `menuId`, and validate the exact resulting
`applications:<menuId>` service. Route every pin-add caller through the same
validator so external drops and task context-menu pinning share the rule.

**Regression lesson:** Assert the task's exact `LauncherUrlWithoutIcon`;
the `AppId` suffix varies across Qt/KDE versions. The two DND-007 Appium
functions in `tests/appium/test_05_external_drop.py`
(`test_dnd007_unknown_local_task_pin_is_rejected` and
`test_dnd007_external_launcher_and_document_drops`) exercise a real KWin
Wayland context menu and an external Qt `QDrag` with real pointer input and
`text/uri-list`. This path passed for #137/#155, including installed/symlink
acceptance, unknown/repeated-suffix rejection, document receipt through the
installed `Exec`, duplicate suppression, and restart persistence. The original
reported SIGSEGV was not reproduced; paint, cursor appearance, screenshots,
and video were not verified.
The native cases `Rejecting unresolved desktop drops preserves launcher state`
and `Accepted desktop drops resolve to the installed launcher` in
`tests/kwin/test_grouped_activation.cpp` (`krema_grouped_activation_tests`)
cover the action layer only; DND-007 supplies the real MIME and menu flow.

## 28. Never commit a surface that a Qt Quick window renders to (2026-12, explicit sync)

**Symptom:** Krema vanished about once a day during a dock animation (slide
in, width change). The journal showed
`wp_linux_drm_syncobj_surface_v1#74: error 5: explicit sync is used, but no
release point is set`, then `The Wayland connection experienced a fatal
error`, exit 255. NVIDIA driver 620 with egl-wayland2, Qt 6.12, KWin 6.8.

**Cause:** `setInputRegion()` called `setMask()` and then a raw
`wl_surface_commit()` on the GUI thread, once per animation frame. The scene
graph's render thread was swapping at the same time, and the driver sends
`set_acquire_point`, `set_release_point`, `attach`, `commit` without a lock.
A GUI commit between the first two is a commit with an acquire point and no
release point, which KWin rejects by disconnecting the client. A standalone
QQuickView reproduced it within 3 s of spaced GUI-thread commits; with
`update()` instead of the commit, it ran 90 s without an error.

**Fix:** Publish pending surface state through a frame
(`publishSurfaceState()`, see
[wayland-layer-shell.md](wayland-layer-shell.md#publishing-a-changed-input-mask-or-layer-surface-state)).
State that cannot wait for a frame (the preview input region, the
probe/dock reservation handoff) is committed while the render thread is held
between frames (`RenderPause`). A first version used frames for those too;
Distro E2E then failed the preview fast-entry test (#55) on every target and
the reservation handoff (lesson 21) on several.

**Key lessons:**
- The race window is a few microseconds per frame, so a commit that looks
  harmless in tests can fail once in thousands of animations. Reproduce such
  races in a minimal client that spaces its commits by a few microseconds: a
  tight commit loop ran 54 million commits without hitting it.
- A commit from the render thread between frames avoids the race but still
  breaks the driver's rule: any commit outside `eglSwapBuffers` can upset
  fifo/presentation throttling.

## 29. llvmpipe with a worker thread can freeze or crash any Qt Quick window (2026-12, Mesa)

**Symptom:** One Distro E2E test on Ubuntu 25.04 (Mesa 25.0.7) stopped at a
Settings page that stayed empty. AT-SPI calls got no reply for 10 s and
Krema's log ended without an error.

**Cause:** A use-after-free in Mesa's software renderer, not in Krema.
`lp_fence_signal()` increments the fence counter, then wakes the waiters.
`lp_fence_signalled()` reads that counter without the fence's mutex, so a
render thread can see the fence as done and free it while the llvmpipe worker
is still inside `lp_fence_signal()`. The worker then waits on freed memory,
the render thread waits in `lp_fence_wait()` for the worker, and the GUI
thread waits for the render thread. Several windows share one worker, which
makes it easier to hit. GPU drivers do not use this code.

**Fix:** The E2E session sets `LP_NUM_THREADS=0`: llvmpipe then rasterizes on
the calling thread and has no worker to race with.

**Key lessons:**
- Attaching gdb interrupts the futex wait and lets the process continue. Take
  every thread's backtrace in the first attach; a second one shows an idle
  process.
- Plain repetition (over 600 runs) did not reproduce it. Random short sleeps
  around the pthread calls (an `LD_PRELOAD` shim) did.
- Mesa 26.3 still has the race. AROS carries a
  [fix](https://github.com/aros-development-team/AROS/commit/9c9444a6cfd79135bbadf0d63723d82b1a63f28f):
  lock and unlock the fence's mutex before destroying it.

## 30. Hiding a Qt Quick window can lose a buffer (2026-12, app menu)

**Symptom:** After the app menu was opened and closed many times, the dock
stopped drawing and answered no D-Bus call. The menu's render thread waited in
Mesa for a free buffer, and the GUI thread waited for the render thread.

**Cause:** `QWindow::hide()` attaches no buffer and commits on the GUI thread
without waiting for the render thread. Between that thread's `attach` and
`commit`, the frame's buffer is replaced before the compositor has seen it, so
it is never released. The `wl_surface` outlives `hide()`, so the losses add up;
Mesa has four buffers per surface. An ordinary close lost one about once in 50
times, because it hides the menu while its closing animation ends. The dock in
"Follow active display" lost them too, with the gap measured from the screen
edge, and so did the drag layer, which froze the dock within 6 to 13 drags out
of it. Measured from panels, the reservation probe's `RenderPause` in
`visibleChanged` happens to wait for the frame.

**Fix:** `WindowHider` (`src/shell/windowhider.h`) hides the window when a
render job reports that no frame is in flight.

**Key lessons:**
- Do not wait for the render thread on the GUI thread: it can itself wait for
  the compositor. Hold back `UpdateRequest` events meanwhile, or a window that
  animates with slow frames is never hidden.
- Count buffers that are attached but not committed (`WAYLAND_DEBUG=client`).
  The losses are far easier to catch than the freeze they lead to.

## 31. Reading vgem memory is uncached (2026-12, E2E run time)

**Symptom:** The E2E suite took up to twice as long on some distros. All of
them ran KWin < 6.8, and KWin itself used up to 29 times the CPU time it used
on the others, while Krema's stayed the same everywhere.

**Cause:** vgem maps its buffers write-combined. KWin's virtual backend renders
into them, and llvmpipe reads the target to blend, so each read bypassed the
cache: a 1024x768 screenshot took 0.5 s. KWin 6.8 allocates from udmabuf
instead.

**Fix:** `tests/appium/setup-vgem.sh` builds vgem with cached mappings
(0.5 s -> 30 ms). Only CPUs touch the buffers, so they stay coherent.

**Key lessons:**
- Compare CPU time per process between a fast and a slow target before
  changing the tests. Test times rose evenly, which looked like slow runners.
- A session that composites on a real GPU does not show this. Measure on the
  renderer CI uses.

## 32. llvmpipe can crash on KWin's screencast buffers (2026-12, Mesa)

**Symptom:** Krema crashed now and then in CI while it drew the Acrylic panel
(#315) or an open window preview (#353). The top of the stack is a compiled
shader, below it `lp_rast_shade_quads_mask_sample`.

**Cause:** KWin's buffers are read-only. Mesa's software renderer maps such a
dmabuf again for every draw from it, leaves some of these mappings behind, and
can read one that it has just unmapped. GPU drivers do not use this code.

**Fix:** Only with llvmpipe, no draw samples KWin's buffer. The panel reads each
picture once into a texture of its own (`copyPicture()` in
`materialrenderer.cpp`). Previews and the pictures of minimized windows get
theirs through ordinary memory: `allowDmaBuf: DockView.importsDmaBufs`.

**Key lessons:**
- The crash is rare, the mappings are not. Count the lines with `dmabuf` in
  `/proc/<pid>/maps` while a preview is open; there must be none with llvmpipe.
- `QQuickWindow::rhi()` is still null in `sceneGraphInitialized`. Ask
  `rendererInterface()->getResource()` for the `RhiResource` instead.
