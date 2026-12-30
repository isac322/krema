// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockshell.h"

#include "appmenucontroller.h"
#include "config/screensettings.h"
#include "dockview.h"
#include "dockvisibilitycontroller.h"
#include "krema.h"
#include "models/dockactions.h"
#include "models/dockcontextmenu.h"
#include "models/dockmodel.h"
#include "models/folderstacks.h"
#include "models/taskiconprovider.h"
#include "platform/waylanddockplatform.h"
#include "previewcontroller.h"
#include "settingswindow.h"
#include "stackpopupcontroller.h"
#include "utils/qmlenginesingleton.h"

#include <QQuickItem>
#include <QtQml>

namespace krema
{

DockShell::DockShell(KremaSettings *globalSettings,
                     ScreenSettings *screenSettings,
                     DockModel *model,
                     NotificationTracker *tracker,
                     SettingsWindow *settingsWindow,
                     std::unique_ptr<DockPlatform> platform,
                     QObject *parent)
    : QObject(parent)
    , m_settings(globalSettings)
    , m_screenSettings(screenSettings)
    , m_model(model)
    , m_settingsWindow(settingsWindow)
    , m_view(std::make_unique<DockView>(std::move(platform), globalSettings))
    , m_actions(std::make_unique<DockActions>(model, this))
    , m_contextMenu(std::make_unique<DockContextMenu>(model, m_actions.get(), tracker, MenuLayout::of(globalSettings), this))
    , m_previewController(std::make_unique<PreviewController>(model, m_view.get(), globalSettings))
    , m_appMenu(std::make_unique<AppMenuController>(m_view.get(), m_contextMenu.get()))
    , m_stackPopup(std::make_unique<StackPopupController>(m_view.get(), model, m_contextMenu.get()))
{
}

DockShell::~DockShell()
{
    // Shell-owned context properties must outlive the QML root; PreviewController
    // remains before DockView in destruction order because its preview shares the engine.
    m_view->setSource(QUrl{});
}

void DockShell::initialize(DockPlatform::Edge edge, DockPlatform::VisibilityMode visibilityMode)
{
    // Pass per-screen settings to DockView for correct surface sizing
    m_view->setScreenSettings(m_screenSettings);

    // Expose the shell-owned objects (must be before QML loading). They are
    // per engine, so every DockShell (one per monitor) has its own.
    auto *engine = m_view->engine();
    setEngineSingleton(engine, "DockView", m_view.get());
    setEngineSingleton(engine, "DockActions", m_actions.get());
    setEngineSingleton(engine, "DockContextMenu", m_contextMenu.get());
    setEngineSingleton(engine, "PreviewController", m_previewController.get());
    setEngineSingleton(engine, "AppMenu", m_appMenu.get());
    // Not "StackPopup", which is a QML file next to those that use it.
    setEngineSingleton(engine, "DockStack", m_stackPopup.get());

    engine->addImageProvider(QStringLiteral("window"), new WindowPictureProvider(m_model->minimizedWindows()));

    // Initialize dock view (creates DockVisibility, registers it, loads QML, shows window)
    m_view->initialize(m_model->tasksModel(), m_model->virtualDesktopInfo(), m_model->activityInfo(), edge, visibilityMode);
    // Not before the dock is there: a saved folder can be on a mount that does not answer.
    connect(m_view.get(),
            &QQuickWindow::frameSwapped,
            m_model->stacks(),
            &FolderStacks::lookUpIcons,
            Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));

    // Configure and initialize preview surface (needs dock height for margins)
    m_previewController->setHideDelay(m_settings->previewHideDelay());
    m_previewController->initialize();

    // Apply initial delay settings to visibility controller
    m_view->visibilityController()->setShowDelay(m_settings->showDelay());
    m_view->visibilityController()->setHideDelay(m_settings->hideDelay());
    m_view->visibilityController()->setDodgeActiveOnly(m_settings->dodgeActiveOnly());
    m_view->visibilityController()->setRevealTriggerLocation(m_settings->revealTriggerLocation());
    m_view->visibilityController()->updateEdgeTriggerStrip();

    // Connect all signals
    connectSettingsSignals();
    connectMenuSignals();

    // The panel rect was reported by QML while the view loaded, before
    // panelRectChanged was connected above, so apply the blur region now.
    m_view->applyBackgroundStyle();
}

DockView *DockShell::view() const
{
    return m_view.get();
}

DockActions *DockShell::actions() const
{
    return m_actions.get();
}

DockContextMenu *DockShell::contextMenu() const
{
    return m_contextMenu.get();
}

PreviewController *DockShell::previewController() const
{
    return m_previewController.get();
}

void DockShell::toggleAppMenu()
{
    // QML knows where the button is.
    if (auto *rootObj = m_view->rootObject()) {
        QMetaObject::invokeMethod(rootObj, "toggleAppMenu");
    }
}

void DockShell::focusDock()
{
    // One surface asks for the keyboard at a time.
    m_appMenu->close();
    m_stackPopup->close();

    // Enable layer-shell keyboard interactivity so key events reach the surface
    m_view->platform()->setKeyboardInteractivity(true);

    // Ensure dock is visible and request keyboard focus on the QQuickView
    m_view->visibilityController()->setKeyboardActive(true);
    m_view->requestActivate();

    // Call QML startKeyboardNavigation() via the root object
    auto *rootObj = m_view->rootObject();
    if (rootObj) {
        QMetaObject::invokeMethod(rootObj, "startKeyboardNavigation", Qt::AutoConnection);
    }
    // An empty dock has no icon focus/zoom change to schedule a frame. Commit
    // the layer-shell keyboard-interactivity change even in that case.
    m_view->update();
}

void DockShell::connectSettingsSignals()
{
    auto *s = m_settings;
    auto *ss = m_screenSettings;

    // Per-screen overrideable: iconSize, maxZoomFactor, floating → use ScreenSettings signals
    connect(ss, &ScreenSettings::iconSizeChanged, m_view.get(), &DockView::wantedIconSizeChanged);
    connect(ss, &ScreenSettings::iconSizeChanged, m_view.get(), &DockView::scheduleFit);
    connect(s, &KremaSettings::ShrinkToFitChanged, m_view.get(), &DockView::scheduleFit);
    connect(m_model, &DockModel::rowsSettledChanged, m_view.get(), [this] {
        m_view->holdFit(!m_model->rowsSettled());
    });
    m_view->holdFit(!m_model->rowsSettled());
    connect(ss, &ScreenSettings::maxZoomFactorChanged, m_view.get(), &DockView::updateSize);
    connect(m_view.get(), &DockView::iconSizeChanged, m_previewController.get(), &PreviewController::updateEdge);
    connect(m_view.get(), &DockView::maxZoomFactorChanged, m_previewController.get(), &PreviewController::updateEdge);
    // The preview shares the displayed dock depth, not only its target inset.
    connect(m_view.get(), &DockView::displayedEdgeDistanceChanged, m_previewController.get(), [this]() {
        if (m_previewController->isVisible()) {
            m_previewController->updateEdge();
        }
    });
    connect(m_view.get(), &DockView::floatingPaddingChanged, m_previewController.get(), &PreviewController::updateEdge);
    connect(ss, &ScreenSettings::floatingChanged, m_view.get(), &DockView::refreshFloatingPadding);
    // Floating margin is global-only; it resizes the gap exactly like toggling floating.
    connect(s, &KremaSettings::FloatingMarginChanged, m_view.get(), &DockView::refreshFloatingPadding);
    connect(s, &KremaSettings::FloatingMarginReferenceChanged, m_view.get(), &DockView::applyMarginReference);

    // Screen-space reservation is global; reflow both the dock and open preview.
    connect(s, &KremaSettings::ReserveScreenSpaceChanged, this, [this]() {
        m_view->updateSize();
        // Exclusive-zone state is double-buffered; publish it when the dock is idle.
        m_view->update();
        m_previewController->updateEdge();
    });

    // Shadow overflow is part of the surface's interior reserve so low light
    // heights do not clip the projected shadow at the QQuickWindow boundary.
    // Keep these updateSize connections: they recompute the surface geometry
    // and publish the shadowOverflow property after resizing.
    connect(s, &KremaSettings::ShadowEnabledChanged, m_view.get(), &DockView::updateSize);
    connect(s, &KremaSettings::ShadowLightXChanged, m_view.get(), &DockView::updateSize);
    connect(s, &KremaSettings::ShadowLightYChanged, m_view.get(), &DockView::updateSize);
    connect(s, &KremaSettings::ShadowLightZChanged, m_view.get(), &DockView::updateSize);
    connect(s, &KremaSettings::ShadowLightRadiusChanged, m_view.get(), &DockView::updateSize);
    connect(s, &KremaSettings::ShadowElevationChanged, m_view.get(), &DockView::updateSize);
    connect(s, &KremaSettings::ShadowIconElevationChanged, m_view.get(), &DockView::updateSize);
    // Only from or to no shadow at all, not at every step of the slider.
    connect(s, &KremaSettings::ShadowIntensityChanged, m_view.get(), &DockView::updateIconShadowRoom);

    // Background style changes — per-screen overrideable: backgroundOpacity, backgroundStyle, cornerRadius
    connect(ss, &ScreenSettings::backgroundOpacityChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(ss, &ScreenSettings::backgroundStyleChanged, m_view.get(), &DockView::applyBackgroundStyle);
    // Transparent casts no panel shadow, which needs less room.
    connect(ss, &ScreenSettings::backgroundStyleChanged, m_view.get(), &DockView::updateSize);
    // Tint/accent/system colors are global-only (not per-screen overrideable)
    connect(s, &KremaSettings::TintColorChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(s, &KremaSettings::UseAccentColorChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(s, &KremaSettings::UseSystemColorChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(s, &KremaSettings::AcrylicBlurChanged, m_view.get(), &DockView::updateMaterial);
    connect(s, &KremaSettings::GlassDiffusionChanged, m_view.get(), &DockView::updateMaterial);
    connect(s, &KremaSettings::ZoomStyleChanged, m_view.get(), &DockView::updateMaterialPlace);
    connect(s, &KremaSettings::ZoomSpreadFactorChanged, m_view.get(), &DockView::updateMaterialPlace);
    connect(s, &KremaSettings::ZoomShapeChanged, m_view.get(), &DockView::updateMaterialPlace);
    connect(s, &KremaSettings::ZoomCurveChanged, m_view.get(), &DockView::updateMaterialPlace);

    // The blur region is the panel, or with a border the fill inside it and with
    // Liquid Glass or smooth corners the panel as drawn, which
    // DockView::setFillRect() follows
    connect(s, &KremaSettings::BorderEnabledChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(s, &KremaSettings::CornerShapeChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(s, &KremaSettings::GlassCornerShapeChanged, m_view.get(), &DockView::applyBackgroundStyle);
    connect(s, &KremaSettings::BorderColorSourceChanged, m_view.get(), &DockView::borderColorChanged);
    connect(s, &KremaSettings::BorderColorChanged, m_view.get(), &DockView::borderColorChanged);

    // Re-apply blur region when panel geometry or corner radius changes
    connect(m_view->visibilityController(), &DockVisibilityController::panelRectChanged, m_view.get(), &DockView::updateBackgroundRegion);
    connect(ss, &ScreenSettings::cornerRadiusChanged, m_view.get(), &DockView::applyBackgroundStyle);

    // Platform-level changes — per-screen overrideable: edge, visibilityMode
    connect(ss, &ScreenSettings::edgeChanged, this, [this]() {
        auto edge = static_cast<DockPlatform::Edge>(m_screenSettings->edge());
        m_view->platform()->setEdge(edge);
        m_view->setEdge(edge);
        m_previewController->updateEdge();
        m_view->visibilityController()->updateEdgeTriggerStrip();
    });
    connect(ss, &ScreenSettings::visibilityModeChanged, this, [this]() {
        m_view->visibilityController()->setMode(static_cast<DockPlatform::VisibilityMode>(m_screenSettings->visibilityMode()));
        m_view->scheduleFit();
        // Publish the double-buffered zone while interaction keeps the dock visible.
        m_view->update();
    });
    connect(s, &KremaSettings::DodgeActiveOnlyChanged, this, [this]() {
        m_view->visibilityController()->setDodgeActiveOnly(m_settings->dodgeActiveOnly());
    });

    // Icon normalization toggle
    connect(s, &KremaSettings::IconNormalizationChanged, this, [this]() {
        m_view->iconProvider()->setNormalizationEnabled(m_settings->iconNormalization());
        m_view->iconProvider()->clearCache();
        m_view->bumpIconCacheVersion();
    });

    // Icon scale
    connect(s, &KremaSettings::IconScaleChanged, this, [this]() {
        m_view->iconProvider()->setIconScale(m_settings->iconScale());
        m_view->iconProvider()->clearCache();
        m_view->bumpIconCacheVersion();
    });

    // Delay settings
    connect(s, &KremaSettings::ShowDelayChanged, this, [this]() {
        m_view->visibilityController()->setShowDelay(m_settings->showDelay());
    });
    connect(s, &KremaSettings::HideDelayChanged, this, [this]() {
        m_view->visibilityController()->setHideDelay(m_settings->hideDelay());
    });
    connect(s, &KremaSettings::RevealTriggerLocationChanged, this, [this]() {
        m_view->visibilityController()->setRevealTriggerLocation(m_settings->revealTriggerLocation());
    });
    connect(s, &KremaSettings::PreviewHideDelayChanged, this, [this]() {
        m_previewController->setHideDelay(m_settings->previewHideDelay());
    });
}

void DockShell::connectMenuSignals()
{
    // Menu interaction lock: dock stays visible while the context menu or a
    // popup is open, and the preview (an Overlay surface above popups) stays
    // hidden.
    const auto follow = [this](const auto *menu) {
        connect(menu, &std::remove_pointer_t<decltype(menu)>::openChanged, this, [this, menu]() {
            m_view->visibilityController()->setInteracting(menu->isOpen());
            m_previewController->setHeld(m_contextMenu->isOpen() || m_appMenu->isOpen() || m_stackPopup->isOpen());
        });
    };
    follow(m_contextMenu.get());
    follow(static_cast<const DockPopup *>(m_appMenu.get()));
    follow(static_cast<const DockPopup *>(m_stackPopup.get()));
    connect(m_contextMenu.get(), &DockContextMenu::openChanged, this, [this]() {
        if (!m_contextMenu->isOpen()) {
            // Queued: the action of the menu runs first and can end keyboard
            // navigation. KWin gives the keyboard back after that.
            QMetaObject::invokeMethod(
                this,
                [this]() {
                    afterCompositorCaughtUp(this, [this]() {
                        if (m_view->visibilityController()->isKeyboardActive()) {
                            restoreLostFocus(m_view.get());
                        }
                    });
                },
                Qt::QueuedConnection);
        }
    });
    connect(m_view->visibilityController(), &DockVisibilityController::dockVisibleChanged, this, [this]() {
        if (!m_view->visibilityController()->isDockVisible()) {
            m_appMenu->close();
            m_stackPopup->close();
        }
    });
    // Follow Active moved the dock to another screen.
    connect(m_view.get(), &DockView::shownChanged, m_contextMenu.get(), [this]() {
        if (!m_view->isShown()) {
            m_contextMenu->cancelPending();
        }
    });
    connect(m_settings, &KremaSettings::AppMenuEnabledChanged, m_appMenu.get(), &AppMenuController::close);

    // Keyboard navigation may still be on: its end must not raise the previous
    // window over Settings before the task model reports Settings as active.
    connect(m_contextMenu.get(), &DockContextMenu::settingsRequested, this, [this]() {
        m_view->visibilityController()->forgetReturnWindow();
        m_settingsWindow->show();
    });
    connect(m_contextMenu.get(), &DockContextMenu::aboutRequested, this, [this]() {
        m_view->visibilityController()->forgetReturnWindow();
        m_settingsWindow->show(QStringLiteral("about"));
    });

    // Settings window interaction lock: dock stays visible while settings is
    // open. A shell created while the dialog is already open (e.g. rebuilt by a
    // Monitor mode change made in that dialog) must take the lock now; the
    // matching release arrives with visibleChanged(false).
    connect(m_settingsWindow, &SettingsWindow::visibleChanged, m_view->visibilityController(), &DockVisibilityController::setInteracting);
    if (m_settingsWindow->isVisible()) {
        m_view->visibilityController()->setInteracting(true);
    }
}

} // namespace krema
