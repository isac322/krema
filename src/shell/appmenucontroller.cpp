// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "appmenucontroller.h"

#include "models/appmenumodel.h"
#include "models/desktopactions.h"
#include "models/dockcontextmenu.h"
#include "platform/keyboardhandoff.h"

#include <KIconLoader>

#include <QContextMenuEvent>
#include <QIcon>
#include <QQuickView>

namespace krema
{

AppMenuController::AppMenuController(DockView *dockView, DockContextMenu *contextMenu, QObject *parent)
    : DockPopup(dockView, contextMenu, QUrl(QStringLiteral("qrc:/qml/AppMenuPopup.qml")), parent)
    , m_contextMenu(contextMenu)
{
    connect(KIconLoader::global(), &KIconLoader::iconChanged, this, &AppMenuController::iconNameChanged);
    connect(m_contextMenu, &DockContextMenu::launched, this, &AppMenuController::close);
}

AppMenuController::~AppMenuController()
{
    destroyView(); // before the model it binds to
}

AppMenuModel *AppMenuController::model() const
{
    return m_model.get();
}

QString AppMenuController::iconName() const
{
    const QString grid = QStringLiteral("applications-all");
    return QIcon::hasThemeIcon(grid) ? grid : QStringLiteral("start-here-kde");
}

void AppMenuController::toggle(qreal buttonCenter)
{
    if (isOpen()) {
        close();
    } else {
        openAt(buttonCenter);
    }
}

void AppMenuController::prepare()
{
    if (!m_model) {
        m_model = std::make_unique<AppMenuModel>();
    }
    m_model->ensureLoaded();
    m_model->setActive(true);
}

void AppMenuController::keyboardRequested()
{
    m_handoff = std::make_unique<KeyboardHandoff>(view());
}

void AppMenuController::closing()
{
    m_handoff.reset();
    m_model->setActive(false);
}

bool AppMenuController::eventFilter(QObject *watched, QEvent *event)
{
    // QtWayland sends this along with the Menu key, which is a shortcut of the
    // popup. The search field would open its own menu as well.
    if (watched == view() && event->type() == QEvent::ContextMenu && static_cast<QContextMenuEvent *>(event)->reason() == QContextMenuEvent::Keyboard) {
        return true;
    }
    return DockPopup::eventFilter(watched, event);
}

bool AppMenuController::mayMissSearch() const
{
    return m_handoff && m_handoff->isSettling() && m_model->searchText().isEmpty();
}

void AppMenuController::launch(int row)
{
    if (!isOpen()) {
        return;
    }
    const KService::Ptr service = m_model->service(row);
    if (!service) {
        return;
    }
    // Before closing: the activation token is granted to the focused surface.
    launchApplication(service);
    close();
}

void AppMenuController::showContextMenu(int row, qreal x, qreal y)
{
    if (!isOpen()) {
        return;
    }
    if (const KService::Ptr service = m_model->service(row)) {
        m_contextMenu->showForApplication(service, view(), view()->mapToGlobal(QPoint(qRound(x), qRound(y))));
    }
}

} // namespace krema
