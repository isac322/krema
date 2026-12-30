// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QRect>
#include <QSize>
#include <QTimer>
#include <QUrl>

#include <memory>

class QQuickView;
class QRegion;

namespace krema
{

class DockContextMenu;
class DockView;
class WindowHider;

/**
 * A popup of one dock that takes the keyboard: the app menu or a folder.
 *
 * A layer-shell overlay surface next to the dock item it belongs to. It takes
 * the keyboard itself while the dock surface accepts none, so only one surface
 * ever asks for it. The surface is unmapped when closed; KWin then re-activates
 * the window that was active before.
 *
 * The view does not exist before the first open. Its root item tells the size
 * and the surroundings of the popup: preferredWidth, preferredHeight, dockGap,
 * shadowExtent and closeDuration.
 */
class DockPopup : public QObject
{
    Q_OBJECT

    /// True from the open request until the popup starts closing.
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    /// The popup is on screen and may play its opening animation.
    Q_PROPERTY(bool revealed READ isRevealed NOTIFY revealedChanged)
    /// Popup rectangle in the popup surface; the surface also holds the shadow.
    Q_PROPERTY(QRect popupRect READ popupRect NOTIFY popupRectChanged)

public:
    DockPopup(DockView *dockView, DockContextMenu *contextMenu, const QUrl &source, QObject *parent = nullptr);
    ~DockPopup() override;

    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] bool isRevealed() const;
    [[nodiscard]] QRect popupRect() const;

    /// Give up the input and the keyboard at once; the popup fades out and is
    /// then unmapped.
    Q_INVOKABLE void close();
    /// Close the popup of whichever dock has one open.
    Q_INVOKABLE void closeAny();
    /// Place the popup anew after its preferred size has changed.
    Q_INVOKABLE void placeAgain();

    bool eventFilter(QObject *watched, QEvent *event) override;

Q_SIGNALS:
    void openChanged();
    /// The popup is off the screen: it can prepare for the next open.
    void hidden();
    void revealedChanged();
    void popupRectChanged();

protected:
    /// Open next to the item whose centre along the dock is @p anchorCenter, in
    /// dock surface coordinates.
    void openAt(qreal anchorCenter);
    /// The popup is about to be placed: its content can be made ready.
    virtual void prepare()
    {
    }
    /// The surface has just asked for the keyboard.
    virtual void keyboardRequested()
    {
    }
    /// The popup starts closing.
    virtual void closing()
    {
    }
    /// Largest popup that fits, known before the preferred size is read.
    virtual void setRoom([[maybe_unused]] const QSize &room)
    {
    }

    /// Part of popupRect that takes input.
    [[nodiscard]] virtual QRect inputRect() const
    {
        return m_popupRect;
    }

    /// While a drag that started in the popup runs, its surface stays mapped
    /// (it is the source of the drag) but takes neither input nor keyboard.
    void setDragging(bool dragging);

    [[nodiscard]] QQuickView *view() const;
    /// For the destructor of a class whose members the view binds to.
    void destroyView();

private:
    bool createView();
    void placeSurface();
    void reveal();
    void hideView();
    void setInputRegion(const QRegion &region);
    void setKeyboardInteractive(bool interactive);
    void showView();
    /// The context menu closes: its focus goes back to the popup or elsewhere.
    void awaitFocusReturn();
    void closeIfFocusLost();
    /// Close the popup as soon as it is the active window. Unmapping it then
    /// gives the keyboard back to the window that had it before; closed
    /// earlier, the keyboard would stay with the dock.
    void closeOnceActive();

    DockView *m_dockView;
    DockContextMenu *m_contextMenu;
    QUrl m_source;
    std::unique_ptr<QQuickView> m_view;
    WindowHider *m_hider = nullptr;
    qreal m_anchorCenter = 0;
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
    bool m_dragging = false;
};

} // namespace krema
