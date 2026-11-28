// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>

#include <memory>

class QQuickView;

namespace krema
{

class DockView;

/**
 * Draws an item dragged from the dock (its icon, "Remove" and the puff of
 * smoke) anywhere on the dock's screen, as in macOS, in a transparent
 * layer-shell overlay that never takes input. The dock keeps the pointer
 * (its implicit grab) and reports positions in its own coordinates.
 */
class DragOverlayController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY activeChanged)
    Q_PROPERTY(QString iconName READ iconName NOTIFY activeChanged)
    Q_PROPERTY(QStringList stackIcons READ stackIcons NOTIFY activeChanged)
    Q_PROPERTY(qreal iconSize READ iconSize NOTIFY iconSizeChanged)
    Q_PROPERTY(qreal posX READ posX NOTIFY positionChanged)
    Q_PROPERTY(qreal posY READ posY NOTIFY positionChanged)
    Q_PROPERTY(bool removing READ isRemoving WRITE setRemoving NOTIFY removingChanged)

public:
    explicit DragOverlayController(DockView *dockView, QObject *parent = nullptr);
    ~DragOverlayController() override;

    [[nodiscard]] bool isActive() const;
    [[nodiscard]] QString iconName() const;
    [[nodiscard]] QStringList stackIcons() const;
    [[nodiscard]] qreal iconSize() const;
    [[nodiscard]] qreal posX() const;
    [[nodiscard]] qreal posY() const;
    [[nodiscard]] bool isRemoving() const;
    void setRemoving(bool removing);

    /// Start drawing a dragged icon: a theme icon/source name, or a folder's
    /// stack (its first items' icons) when @p stackIcons is not empty.
    Q_INVOKABLE void begin(const QString &iconName, const QStringList &stackIcons, qreal size);
    /// Centre the icon at (@p dockX, @p dockY) in the dock window's coordinates.
    Q_INVOKABLE void moveTo(qreal dockX, qreal dockY);
    /// Resize the icon (it lands at its slot's size).
    Q_INVOKABLE void setIconSize(qreal size);
    /// Stop drawing; with @p poof the icon vanishes in a puff of smoke first.
    Q_INVOKABLE void end(bool poof);

Q_SIGNALS:
    void activeChanged();
    void positionChanged();
    void iconSizeChanged();
    void removingChanged();
    /// The QML plays the puff of smoke, then calls finish().
    void poofRequested();

public Q_SLOTS:
    void finish();

private:
    void ensureView();
    void syncScreen();

    QPointer<DockView> m_dockView;
    std::unique_ptr<QQuickView> m_view;
    QString m_iconName;
    QStringList m_stackIcons;
    qreal m_iconSize = 0;
    qreal m_x = 0;
    qreal m_y = 0;
    bool m_active = false;
    bool m_removing = false;
};

} // namespace krema
