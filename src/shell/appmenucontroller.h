// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QRect>
#include <QTimer>

#include <memory>

class QQuickView;

namespace krema
{

class AppMenuModel;
class DockActions;
class DockContextMenu;
class DockView;
class KeyboardHandoff;
class WindowHider;

/**
 * The app menu popup of one dock.
 *
 * A layer-shell overlay surface next to the dock's app menu button. It takes
 * the keyboard itself (the search field needs it for typing and input methods)
 * while the dock surface accepts none, so only one surface ever asks for it.
 * The surface is unmapped when closed; KWin then re-activates the window that
 * was active before.
 *
 * Neither the application list nor the popup exists before the first open.
 */
class AppMenuController : public QObject
{
    Q_OBJECT

    /// True from the open request until the menu starts closing.
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    /// The popup is on screen and may play its opening animation.
    Q_PROPERTY(bool revealed READ isRevealed NOTIFY revealedChanged)
    /// Set before the popup is loaded, null until then.
    Q_PROPERTY(krema::AppMenuModel *model READ model CONSTANT)
    /// Popup rectangle in the popup surface; the surface also holds the shadow.
    Q_PROPERTY(QRect popupRect READ popupRect NOTIFY popupRectChanged)
    /// Icon of the dock button: the theme's application grid, else its start icon.
    Q_PROPERTY(QString iconName READ iconName NOTIFY iconNameChanged)

public:
    AppMenuController(DockView *dockView, DockActions *actions, DockContextMenu *contextMenu, QObject *parent = nullptr);
    ~AppMenuController() override;

    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] bool isRevealed() const;
    [[nodiscard]] AppMenuModel *model() const;
    [[nodiscard]] QRect popupRect() const;
    [[nodiscard]] QString iconName() const;

    /// Open the menu, or close it when open. @p buttonCenter is the button's
    /// centre along the dock, in dock surface coordinates.
    Q_INVOKABLE void toggle(qreal buttonCenter);
    /// Give up the input and the keyboard at once; the popup fades out and is
    /// then unmapped.
    Q_INVOKABLE void close();
    /// Close the menu as soon as it is the active window. Unmapping it then
    /// gives the keyboard back to the window that had it before; closed
    /// earlier, the keyboard would stay with the dock.
    Q_INVOKABLE void closeOnceActive();
    /// Close the menu of whichever dock has one open.
    Q_INVOKABLE void closeAny();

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
    void openChanged();
    /// The popup is off the screen: it can prepare for the next open.
    void hidden();
    void revealedChanged();
    void popupRectChanged();
    void iconNameChanged();

private:
    void openMenu(qreal buttonCenter);
    bool createView();
    void placeSurface(qreal buttonCenter);
    void reveal();
    void hideView();
    void setInputRegion(const QRegion &region);
    void setKeyboardInteractive(bool interactive);
    void showView();
    /// The context menu closes: its focus goes back to the menu or elsewhere.
    void awaitFocusReturn();
    void closeIfFocusLost();

    DockView *m_dockView;
    DockActions *m_actions;
    DockContextMenu *m_contextMenu;
    // Declared before m_view: the popup binds to the model.
    std::unique_ptr<AppMenuModel> m_model;
    std::unique_ptr<QQuickView> m_view;
    std::unique_ptr<KeyboardHandoff> m_handoff; // since the surface was mapped
    WindowHider *m_hider = nullptr;
    QRect m_popupRect;
    QElapsedTimer m_openTimer;
    // Unmaps the surface after the closing animation, whether or not it ran.
    QTimer m_hideTimer;
    bool m_open = false;
    int m_focusReturns = 0; // closed context menus whose focus is still on its way
    bool m_settling = false; // unmapped, but late focus events may be on their way
    bool m_revealed = false;
    bool m_hadFocus = false;
    bool m_closeOnceActive = false;
    bool m_hideAfterContextMenu = false;
};

} // namespace krema
