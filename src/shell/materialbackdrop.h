// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "materialrenderer.h"

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QTimer>
#include <QVersionNumber>

#include <memory>
#include <optional>

struct krema_material_v1;
struct wl_surface;
class QQuickWindow;

namespace krema
{

class MaterialBackdrop;
class MaterialExtension;

/// Who draws the panels that take a view of what is behind them, Liquid Glass and
/// Acrylic: KWin with Krema's effect, which announces itself as
/// krema_material_manager_v1 while it is loaded, else Krema itself
/// (MaterialRenderer). One object for all docks.
class MaterialManager : public QObject
{
    Q_OBJECT

public:
    enum class Drawer {
        Undecided, ///< KWin is still loading the effect.
        KWin,
        Krema,
        Nobody, ///< The style is KWin's blur with the tones of the material.
    };

    /// Deliberately leaked, like OutputOrderMonitor: its Wayland proxy must not
    /// be destroyed after the Qt Wayland platform.
    static MaterialManager *instance();

    [[nodiscard]] Drawer drawer() const;

    /// Whether KWin draws the material: the global is bound. Not if it is from an
    /// earlier Krema, which KWin keeps loaded until the next login after an update.
    [[nodiscard]] bool isEffectActive() const;

    /// Whether @p dock uses the style; screens can differ. Null stands for the docks
    /// to come, until the first one speaks for itself. The effect is not enabled
    /// by default, so KWin is asked to load it, once each time the first dock wants
    /// it and whenever KWin starts compositing anew. An effect that the user unloads
    /// stays unloaded.
    /// Not again after a crash of KWin, until KWin or Krema has another version.
    void setWanted(const MaterialBackdrop *dock, bool wanted);
    /// @p dock is gone. If its successors want the material too, nothing happens.
    void forget(const MaterialBackdrop *dock);

    /// Name of the effect built for this version of KWin, installed or not.
    [[nodiscard]] static QString effectName(const QVersionNumber &kwin);

    /// Krema cannot draw the material here. Holds until the style is chosen again.
    void giveUp();

    /// Null while the effect is not active.
    [[nodiscard]] krema_material_v1 *createMaterial(wl_surface *surface) const;

Q_SIGNALS:
    void drawerChanged();

private Q_SLOTS:
    void onCompositingToggled(bool active);

private:
    MaterialManager();
    ~MaterialManager() override;

    void loadEffect();
    /// The effect has not crashed KWin.
    void endTrial();
    /// Settle on a drawer once a global of the effect would have arrived.
    void decide();

    std::unique_ptr<MaterialExtension> m_extension;
    QSet<const MaterialBackdrop *> m_docks; ///< that use the style
    bool m_wanted = false;
    bool m_watchingKWin = false;
    bool m_decided = false;
    bool m_gaveUp = false;
    /// From before KWin loads the effect until it has run with it for a while. The
    /// state file names the versions of Krema and KWin that long.
    bool m_onTrial = false;
    QTimer m_trial;
};

/// The panel of one dock window, if it is made of such a material.
///
/// The material is below the surface of the dock, drawn by KWin or by Krema. This
/// object says where, while the scene graph synchronizes. That makes the material
/// part of the commit that shows the same frame: it never lags behind the icons.
class MaterialBackdrop : public QObject
{
    Q_OBJECT

public:
    explicit MaterialBackdrop(QQuickWindow *window);
    ~MaterialBackdrop() override;

    /// Whether there is material below the surface. If not, the scene has to draw
    /// what it can: Krema's own material needs a moment when the dock appears.
    [[nodiscard]] bool isBelow() const;

    /// Whether the panel is Liquid Glass or Acrylic.
    void setEnabled(bool enabled);

    /// The item whose place the material takes. Its `cornerRadius` property is the
    /// radius of the corners, which are continuous ones with Liquid Glass.
    void setPanelItem(QQuickItem *panel);

    /// The edge of the material is @p inset inside that of the panel item.
    void setLook(const MaterialLook &look, qreal inset);

    /// Where the panel can go.
    struct Place {
        QPoint origin; ///< of the window, which does not know it on Wayland
        Qt::Edge edge = Qt::BottomEdge; ///< of the screen
        int depth = 0; ///< of the panel, from that edge
        int growth = 0; ///< at each end, while icons are zoomed
        bool operator==(const Place &) const = default;
    };
    void setPlace(const Place &place);

Q_SIGNALS:
    void belowChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void updateRadius();

private:
    /// As sent, in wl_fixed_t.
    struct Panel {
        int x, y, width, height, radius;
        bool operator==(const Panel &) const = default;
    };
    struct Material {
        MaterialLook look;
        int opacity;
        bool operator==(const Material &) const = default;
    };

    /// Runs on the render thread while the GUI thread waits for it.
    void publish();
    void publishToKWin(const QRectF &panel, qreal opacity);
    void publishToRenderer(const QRectF &panel, qreal opacity);
    /// Choose the area of the renderer around @p panel, if the panel left it.
    void placeRenderer(const QRectF &panel);
    void onRendererEvent(MaterialRenderer::Event event);
    void setNotReady();
    void dropMaterial();
    /// Render even if the scene has no changes, so that the state is committed.
    void requestFrame();

    QQuickWindow *m_window;
    QPointer<QQuickItem> m_panel;
    krema_material_v1 *m_material = nullptr;
    std::optional<Panel> m_sentPanel;
    std::optional<Material> m_sentMaterial;
    qreal m_radius = 0;
    qreal m_inset = 0;
    MaterialLook m_look;
    bool m_enabled = false;

    /// Changes only in publish() and while the window does not render.
    std::unique_ptr<MaterialRenderer> m_renderer;
    /// Tells the events of the renderer from those of earlier ones.
    int m_rendererId = 0;
    bool m_replaceRenderer = false;
    /// The renderer has a current picture of the backdrop.
    bool m_ready = false;
    Place m_place;
    /// For which the area of the renderer was chosen.
    struct Area {
        Place place;
        QRect screen;
        qreal scale = 0;
        QRect surface;
    } m_area;
};

} // namespace krema
