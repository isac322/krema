// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "platform/kwinblur.h"

#include <QColor>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QSize>
#include <QSizeF>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

class KremaSettings;
class QQmlComponent;
class QQmlEngine;
class QQuickWindow;
class QScreen;

namespace krema
{

class SettingsHistory;

/**
 * Settings dialog window.
 *
 * Creates the window from SettingsDialog.qml (a sidebar of pages next to the
 * selected page) on every open and destroys it, together with its QML engine,
 * once it is closed: they take more memory than the rest of the dock.
 *
 * One instance serves every dock and must outlive dock shells: settings
 * handlers (e.g. Monitor mode) rebuild the shells while they are running.
 */
class SettingsWindow : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList availableScreens READ availableScreens NOTIFY availableScreensChanged)
    /// Screens with a dock whose MaxZoomFactor is overridden: maps with their
    /// name and factor.
    Q_PROPERTY(QVariantList zoomOverrides READ zoomOverrides NOTIFY zoomOverridesChanged)
    /// Highest MaxZoomFactor that krema.kcfg allows.
    Q_PROPERTY(qreal highestZoomFactor READ highestZoomFactor CONSTANT)
    Q_PROPERTY(bool hasSelectedMonitorFallback READ hasSelectedMonitorFallback NOTIFY hasSelectedMonitorFallbackChanged)
    /// Current Plasma wallpaper of the primary screen (empty if unknown), as an
    /// image:// URL. Kept decoded while the window is open: an Image with
    /// PreserveAspectCrop and no sourceSize shows it at once.
    Q_PROPERTY(QUrl wallpaperUrl READ wallpaperUrl NOTIFY wallpaperUrlChanged)
    /// Width / height of the primary screen (16/9 when unknown).
    Q_PROPERTY(qreal screenAspect READ screenAspect NOTIFY screenGeometryChanged)
    /// Logical size of the primary screen (1920x1080 when unknown).
    Q_PROPERTY(QSizeF screenSize READ screenSize NOTIFY screenGeometryChanged)
    /// The user's pinned apps padded with common ones, for settings previews:
    /// {icon, fallback, name, state, badge, padding, launcher}. `launcher` is
    /// the position among the pinned launchers, -1 for the padding.
    Q_PROPERTY(QVariantList previewApps READ previewApps NOTIFY previewAppsChanged)
    /// The same for a picture of the whole dock: every pinned app, then a few
    /// others that are only running.
    Q_PROPERTY(bool trashAvailable READ trashAvailable CONSTANT)
    Q_PROPERTY(QVariantList dockApps READ dockApps NOTIFY previewAppsChanged)
    /// Whether Liquid Glass is light, after the colour scheme. Current while
    /// the window is open.
    Q_PROPERTY(bool glassLight READ glassLight NOTIFY panelColorsChanged)
    /// KWin's blur behind the dock: its standard deviation in logical pixels, 0
    /// while KWin has no blur, and the factor on the saturation. Current when the
    /// window opens or gets the focus.
    Q_PROPERTY(qreal blurRadius READ blurRadius NOTIFY blurChanged)
    Q_PROPERTY(qreal blurSaturation READ blurSaturation NOTIFY blurChanged)
    /// Whether Liquid Glass and Acrylic are drawn from what is behind them,
    /// instead of over KWin's plain blur.
    Q_PROPERTY(bool materialDrawn READ materialDrawn NOTIFY materialDrawnChanged)
    /// Version of the running KWin, empty while unknown; bind to it to
    /// re-evaluate unmetKWin().
    Q_PROPERTY(QString kwinVersion READ kwinVersion NOTIFY kwinVersionChanged)
    /// Opaque base colours of the live dock's panel: the system panel colour,
    /// what Acrylic has instead, and the accent colour. Current while the window
    /// is open.
    Q_PROPERTY(QColor systemPanelColor READ systemPanelColor NOTIFY panelColorsChanged)
    Q_PROPERTY(QColor acrylicPanelColor READ acrylicPanelColor NOTIFY panelColorsChanged)
    Q_PROPERTY(QColor accentPanelColor READ accentPanelColor NOTIFY panelColorsChanged)
    /// acrylicColorRatio() without the accent color.
    Q_PROPERTY(qreal acrylicColorRatio READ acrylicColorRatio NOTIFY panelColorsChanged)
    /// The custom border color as the dock draws it (Header color when the
    /// stored value is invalid).
    Q_PROPERTY(QColor customBorderColor READ customBorderColor NOTIFY panelColorsChanged)
    /// Colours picked in any ColorPopover since Krema started, latest first,
    /// as colour strings.
    Q_PROPERTY(QStringList recentColors READ recentColors NOTIFY recentColorsChanged)
    /// Undo history of the open window. The keys are the kcfg names of the
    /// settings the next step changes.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY canRedoChanged)
    Q_PROPERTY(QStringList undoKeys READ undoKeys NOTIFY undoKeysChanged)
    Q_PROPERTY(QStringList redoKeys READ redoKeys NOTIFY redoKeysChanged)
    /// The translations that can be chosen: maps with code, name (in the
    /// language itself) and level (see po/README.md), sorted by name.
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    /// The language chosen when Krema started, empty for that of Plasma. A
    /// change of the setting needs a restart.
    Q_PROPERTY(QString chosenLanguage READ chosenLanguage CONSTANT)
    /// Code of the language the texts are in.
    Q_PROPERTY(QString currentLanguage READ currentLanguage CONSTANT)
    /// Increments on every settings change; bind to it to re-evaluate
    /// isDefault().
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit SettingsWindow(KremaSettings *settings, QObject *parent = nullptr);
    ~SettingsWindow() override;

    /// Show the settings dialog, or raise it if already visible.
    void show();

    /// Show the settings dialog with a specific module selected.
    void show(const QString &defaultModule);

    /// Whether the dialog is open (between visibleChanged(true) and
    /// visibleChanged(false)).
    [[nodiscard]] bool isVisible() const;

    /// Value-only output rows: name, label, available and primary. Saved
    /// disconnected selections remain present until the user removes them.
    [[nodiscard]] QVariantList availableScreens() const;
    [[nodiscard]] QVariantList zoomOverrides() const;
    [[nodiscard]] qreal highestZoomFactor() const;
    [[nodiscard]] bool hasSelectedMonitorFallback() const;
    [[nodiscard]] QUrl wallpaperUrl() const;
    [[nodiscard]] qreal screenAspect() const;
    [[nodiscard]] QSizeF screenSize() const;
    [[nodiscard]] QVariantList previewApps() const;
    [[nodiscard]] QVariantList dockApps() const;
    [[nodiscard]] bool trashAvailable() const;
    [[nodiscard]] bool glassLight() const;
    [[nodiscard]] qreal blurRadius() const;
    [[nodiscard]] qreal blurSaturation() const;
    [[nodiscard]] bool materialDrawn() const;
    [[nodiscard]] QString kwinVersion() const;
    [[nodiscard]] QColor systemPanelColor() const;
    [[nodiscard]] QColor acrylicPanelColor() const;
    [[nodiscard]] QColor accentPanelColor() const;
    [[nodiscard]] qreal acrylicColorRatio() const;
    [[nodiscard]] QColor customBorderColor() const;
    [[nodiscard]] QStringList recentColors() const;
    [[nodiscard]] bool canUndo() const;
    [[nodiscard]] bool canRedo() const;
    [[nodiscard]] QStringList undoKeys() const;
    [[nodiscard]] QStringList redoKeys() const;
    [[nodiscard]] int revision() const;
    [[nodiscard]] QVariantList languages() const;
    [[nodiscard]] QString chosenLanguage() const;
    [[nodiscard]] QString currentLanguage() const;

    /// Starts Krema again, with this window open on @p page.
    Q_INVOKABLE void restartKrema(const QString &page);

    /// Puts @p color in front of recentColors.
    Q_INVOKABLE void rememberColor(const QString &color);
    /// The installed applications by name: maps with name, icon and launcher
    /// (its URL).
    Q_INVOKABLE QVariantList installedApps() const;
    /// The same for one launcher URL, also when it is not installed.
    Q_INVOKABLE QVariantMap installedApp(const QString &launcher) const;
    /// @p launchers (as PinnedLaunchers stores them) in the form installedApps()
    /// has: different launchers of one app become the same.
    Q_INVOKABLE QStringList resolvedLaunchers(const QStringList &launchers) const;
    /// Ask for a folder or a file to put into the dock; pickedForDock() answers.
    Q_INVOKABLE void pickForDock(bool folder);

    /// Stores a setting changed on the dock itself (see SettingsHistory::adopt).
    void adoptFromDock(const QString &key, const QVariant &value);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    /// Reset settings (kcfg names) to their defaults as one undo step.
    Q_INVOKABLE void restoreDefaults(const QStringList &keys);
    /// Whether all of the settings (kcfg names) have their default value.
    Q_INVOKABLE bool isDefault(const QStringList &keys) const;

    /// Check if a background style is available on this system (for settings
    /// QML).
    Q_INVOKABLE bool isStyleAvailable(int styleType) const;
    /// Why an option that needs KWin @p minimum, such as "6.6", cannot be chosen:
    /// a sentence with both versions. Empty if KWin is new enough or unknown.
    Q_INVOKABLE QString unmetKWin(const QString &minimum) const;

    /// Zoom layout for settings previews (MiniDock), identical to
    /// DockView::zoomLayout (see krema::computeDockZoom).
    /// @p style is a krema::ZoomStyle int (0=Parabolic, 1=InPlace);
    /// unknown values fall back to Parabolic. @p spread, @p shape and
    /// @p points are the zoom curve, see zoomCurveFor(). @p boundary is the first item
    /// in the second zone, or -1 when no separator is present. @p boundaryGap
    /// is the fixed extra primary-axis gap inserted before it, and @p endGap that
    /// before @p endBoundary, for a second divider.
    /// minEdge/maxEdge bound the grown background (pass -Infinity/Infinity for
    /// no bound).
    /// Returns keys: scales, offsets (QVariantList of double), leadingGrowth
    /// and trailingGrowth (double).
    Q_INVOKABLE QVariantMap zoomLayout(int count,
                                       qreal restStart,
                                       qreal iconSize,
                                       qreal spacing,
                                       int boundary,
                                       qreal boundaryGap,
                                       qreal restBackgroundStart,
                                       qreal restBackgroundEnd,
                                       qreal maxZoomFactor,
                                       int style,
                                       qreal spread,
                                       int shape,
                                       const QList<int> &points,
                                       bool active,
                                       qreal cursor,
                                       qreal minEdge,
                                       qreal maxEdge,
                                       int endBoundary = -1,
                                       qreal endGap = 0.0) const;

    /// What changed last is an undo step of its own.
    Q_INVOKABLE void endStep();

    /// The zoom curve for pictures of it, see krema::ZoomCurve and
    /// krema::zoomCurveFor(). Distances from the pointer count in widths.
    Q_INVOKABLE qreal zoomCurveHeight(qreal distance, int shape, const QList<int> &points) const;
    /// Heights at @p steps + 1 even distances from 0 to @p end.
    Q_INVOKABLE QList<qreal> zoomCurveHeights(qreal end, int steps, int shape, const QList<int> &points) const;
    /// Where the curve has fallen to @p height.
    Q_INVOKABLE qreal zoomCurveDistance(qreal height, int shape, const QList<int> &points) const;
    /// How many pixels from the pointer the zoomed dock shows what rests at
    /// @p distance: neighbours that move aside stretch the curve.
    Q_INVOKABLE qreal
    zoomCurveReach(qreal distance, qreal iconSize, qreal spacing, qreal maxZoomFactor, int style, qreal spread, int shape, const QList<int> &points) const;
    /// Inverse of zoomCurveReach().
    Q_INVOKABLE qreal
    zoomCurveDepth(qreal reach, qreal iconSize, qreal spacing, qreal maxZoomFactor, int style, qreal spread, int shape, const QList<int> &points) const;
    /// One side of the curve over the zoomed dock at @p steps + 1 even distances
    /// from 0 to @p end: x is zoomCurveReach(), y the height.
    Q_INVOKABLE QList<QPointF>
    zoomCurveSide(qreal end, int steps, qreal iconSize, qreal spacing, qreal maxZoomFactor, int style, qreal spread, int shape, const QList<int> &points) const;
    /// The control points of the Custom curve that comes closest to a shape.
    Q_INVOKABLE QList<int> fittedZoomPoints(int shape, qreal iconSize, qreal spacing) const;

Q_SIGNALS:
    void pickedForDock(const QUrl &url, bool isFolder);
    void visibleChanged(bool visible);
    void availableScreensChanged();
    void zoomOverridesChanged();
    void hasSelectedMonitorFallbackChanged();
    void wallpaperUrlChanged();
    void screenGeometryChanged();
    void previewAppsChanged();
    void blurChanged();
    void materialDrawnChanged();
    void kwinVersionChanged();
    void panelColorsChanged();
    void recentColorsChanged();
    void canUndoChanged();
    void canRedoChanged();
    void undoKeysChanged();
    void redoKeysChanged();
    void revisionChanged();

protected:
    /// Watches the application for palette changes while the window is open.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void open(const QString &defaultModule);
    QQuickWindow *createWindow(const QString &defaultModule);
    void onWindowHidden(QQuickWindow *win);
    /// Drops the QML engine once no settings window uses it.
    void releaseEngine();
    void watchScreen(QScreen *screen);
    void updateAvailableScreens();
    void updateZoomOverrides();
    void updateScreenGeometry();
    void updateWallpaper();
    /// Starts to decode the wallpaper. Returns the Image that keeps it, or null.
    std::unique_ptr<QObject> loadWallpaper();
    void updateBlur();
    void updatePreviewApps();
    void updatePanelColors();

    KremaSettings *m_settings;
    SettingsHistory *m_history;
    QQmlEngine *m_engine = nullptr;
    QQmlComponent *m_component = nullptr;
    // The open window, if any.
    QPointer<QQuickWindow> m_configWindow;
    // Closed windows whose deferred deletion has not run yet.
    QList<QPointer<QQuickWindow>> m_closedWindows;
    QVariantList m_availableScreens;
    QStringList m_recentColors;
    QVariantList m_zoomOverrides;
    bool m_hasSelectedMonitorFallback = false;
    bool m_visible = false;
    QUrl m_wallpaperUrl;
    QVariantList m_previewApps;
    QVariantList m_dockApps;
    KWinBlur m_blur;
    bool m_glassLight = false;
    QColor m_systemPanelColor;
    QColor m_acrylicPanelColor;
    QColor m_accentPanelColor;
    QSizeF m_screenSize;
    // Device pixels of the primary screen, for picking the wallpaper size.
    QSize m_screenPixels;
};

} // namespace krema
