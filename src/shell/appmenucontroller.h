// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include "dockpopup.h"

#include <memory>

namespace krema
{

class AppMenuModel;
class KeyboardHandoff;

/**
 * The app menu popup of one dock, next to the dock's app menu button.
 *
 * Neither the application list nor the popup exists before the first open.
 */
class AppMenuController : public DockPopup
{
    Q_OBJECT

    /// Set before the popup is loaded, null until then.
    Q_PROPERTY(krema::AppMenuModel *model READ model CONSTANT)
    /// Icon of the dock button: the theme's application grid, else its start icon.
    Q_PROPERTY(QString iconName READ iconName NOTIFY iconNameChanged)

public:
    AppMenuController(DockView *dockView, DockContextMenu *contextMenu, QObject *parent = nullptr);
    ~AppMenuController() override;

    [[nodiscard]] AppMenuModel *model() const;
    [[nodiscard]] QString iconName() const;

    /// Open the menu, or close it when open. @p buttonCenter is the button's
    /// centre along the dock, in dock surface coordinates.
    Q_INVOKABLE void toggle(qreal buttonCenter);

    /// True while the menu takes the keyboard over and its search is still
    /// empty. Text from an input method may just have been lost then: a key
    /// typed after it would act on the wrong application.
    [[nodiscard]] Q_INVOKABLE bool mayMissSearch() const;

    /// Launch the application at model row @p row and close the menu.
    Q_INVOKABLE void launch(int row);
    /// Context menu (desktop actions, pin) of the application at @p row, at
    /// @p x, @p y in the popup surface.
    Q_INVOKABLE void showContextMenu(int row, qreal x, qreal y);

    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void iconNameChanged();

protected:
    void prepare() override;
    void keyboardRequested() override;
    void closing() override;

private:
    DockContextMenu *m_contextMenu;
    std::unique_ptr<AppMenuModel> m_model;
    std::unique_ptr<KeyboardHandoff> m_handoff; // since the menu was opened
};

} // namespace krema
