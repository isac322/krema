// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QVector4D>

namespace krema
{

/// Holds the shadows (IconShadow.qml) of all icons of a dock, between its panel
/// and its icons, so that none falls on a neighbour. Describes the lamp, which
/// is that of the panel's shadow, and the two surfaces the shadows fall on.
/// All lengths are real pixels.
class IconShadowLayer : public QQuickItem
{
    Q_OBJECT
    /// The panel in this item's coordinates.
    Q_PROPERTY(QRectF panel MEMBER panel NOTIFY changed)
    Q_PROPERTY(qreal cornerRadius MEMBER cornerRadius NOTIFY changed)
    /// Off for a panel that cannot be seen: shadows fall through it.
    Q_PROPERTY(bool panelCatches MEMBER panelCatches NOTIFY changed)
    /// Off leaves out the shadows within the panel's outline, for a picture of
    /// the desktop alone.
    Q_PROPERTY(bool footprintShown MEMBER footprintShown NOTIFY changed)
    /// Off leaves only the shadows on the panel.
    Q_PROPERTY(bool desktopCatches MEMBER desktopCatches NOTIFY changed)
    /// The panel's own shadow is drawn, where it is raised. Light it blocks is
    /// not blocked again by the icons.
    Q_PROPERTY(bool panelCasts MEMBER panelCasts NOTIFY changed)
    /// The panel's shadow is drawn under the panel too (it floats in view).
    Q_PROPERTY(bool shadedUnderPanel MEMBER shadedUnderPanel NOTIFY changed)
    /// Off if the icons are drawn somewhere else, so that all of each shadow shows.
    Q_PROPERTY(bool iconsCover MEMBER iconsCover NOTIFY changed)
    /// The lamp, from the panel's centre and above the desktop.
    Q_PROPERTY(qreal lightX MEMBER lightX NOTIFY changed)
    Q_PROPERTY(qreal lightY MEMBER lightY NOTIFY changed)
    Q_PROPERTY(qreal lightZ MEMBER lightZ NOTIFY changed)
    Q_PROPERTY(qreal lightRadius MEMBER lightRadius NOTIFY changed)
    Q_PROPERTY(QColor shadowColor MEMBER shadowColor NOTIFY changed)
    Q_PROPERTY(qreal intensity MEMBER intensity NOTIFY changed)
    /// The panel above the desktop, and the icons above the panel.
    Q_PROPERTY(qreal panelElevation MEMBER panelElevation NOTIFY changed)
    Q_PROPERTY(qreal iconElevation MEMBER iconElevation NOTIFY changed)

public:
    /// Makes the QML types known. Call it before QML that uses them is loaded.
    static void registerTypes();

    QRectF panel;
    qreal cornerRadius = 0;
    bool panelCatches = true;
    bool footprintShown = true;
    bool desktopCatches = true;
    bool panelCasts = true;
    bool shadedUnderPanel = false;
    bool iconsCover = true;
    qreal lightX = 0;
    qreal lightY = 0;
    qreal lightZ = 1;
    qreal lightRadius = 0;
    QColor shadowColor;
    qreal intensity = 0;
    qreal panelElevation = 0;
    qreal iconElevation = 0;

Q_SIGNALS:
    void changed();
};

/// Base of IconShadow.qml: draws the blurred projection of an icon's outline on
/// the panel and on the desktop. A scene graph item instead of a ShaderEffect,
/// which looks up each changed property by name: that added about 40% to the
/// CPU time of the hover zoom.
class IconShadowItem : public QQuickItem
{
    Q_OBJECT
    /// Its parent, or an item with the same coordinates as its parent.
    Q_PROPERTY(krema::IconShadowLayer *lighting READ lighting WRITE setLighting NOTIFY lightingChanged)
    /// Texture provider with mipmaps; the alpha of its texture is the outline.
    Q_PROPERTY(QQuickItem *outline READ outline WRITE setOutline NOTIFY outlineChanged)
    /// Corner radius of the box that stands in for a missing texture.
    Q_PROPERTY(qreal placeholderRadius MEMBER m_placeholderRadius NOTIFY changed)
    /// Centre, size and angle (radians) of the icon.
    Q_PROPERTY(QVector4D icon MEMBER m_icon NOTIFY changed)
    /// The icon is drawn `zoom` times as large, with `origin` in place, and then
    /// moved by `shift` to the right, or down if `vertical`.
    Q_PROPERTY(QPointF origin MEMBER m_origin NOTIFY changed)
    Q_PROPERTY(qreal zoom MEMBER m_zoom NOTIFY changed)
    Q_PROPERTY(qreal shift MEMBER m_shift NOTIFY changed)
    Q_PROPERTY(bool vertical MEMBER m_vertical NOTIFY changed)
    /// How much of the shadow under the icon itself is left out.
    Q_PROPERTY(qreal cutout MEMBER m_cutout NOTIFY changed)

public:
    explicit IconShadowItem(QQuickItem *parent = nullptr);

    [[nodiscard]] IconShadowLayer *lighting() const;
    void setLighting(IconShadowLayer *lighting);
    [[nodiscard]] QQuickItem *outline() const;
    void setOutline(QQuickItem *outline);

Q_SIGNALS:
    void lightingChanged();
    void outlineChanged();
    void changed();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;

private:
    QPointer<IconShadowLayer> m_lighting;
    QPointer<QQuickItem> m_outline;
    qreal m_placeholderRadius = 0;
    QVector4D m_icon;
    QPointF m_origin;
    qreal m_zoom = 1;
    qreal m_shift = 0;
    bool m_vertical = false;
    qreal m_cutout = 0;
};

} // namespace krema
