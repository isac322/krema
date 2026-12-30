// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "stackpopupcontroller.h"

#include "dockview.h"
#include "models/dockmodel.h"
#include "models/filepreviewprovider.h"
#include "models/folderstacks.h"
#include "models/openpath.h"
#include "utils/offthread.h"

#include <QDrag>
#include <QFileInfo>
#include <QMimeData>
#include <QPixmap>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>

#include <utility>

namespace krema
{

namespace
{
constexpr std::chrono::seconds Patience{3};

QList<QUrl> s_dragged; // one file at most
FileId s_draggedId;
}

StackPopupController::StackPopupController(DockView *dockView, DockModel *model, DockContextMenu *contextMenu, QObject *parent)
    : DockPopup(dockView, contextMenu, QUrl(QStringLiteral("qrc:/qml/StackPopup.qml")), parent)
    , m_dockView(dockView)
    , m_model(model)
    , m_contents(new FolderContents(this))
{
    // Closed, and not opened again while it faded out.
    connect(this, &DockPopup::hidden, this, [this]() {
        if (!isOpen()) {
            m_contents->clear();
            FilePreviewProvider::clearCache();
        }
    });
    // The folder was taken off the dock.
    connect(m_model->stacks(), &QAbstractItemModel::rowsRemoved, this, [this]() {
        if (isOpen() && m_model->findItem({}, {}, m_itemId) < 0) {
            close();
        }
    });
}

StackPopupController::~StackPopupController()
{
    destroyView(); // before the contents it binds to
}

QString StackPopupController::itemId() const
{
    return m_itemId;
}

int StackPopupController::stackView() const
{
    return m_view;
}

FolderContents *StackPopupController::contents() const
{
    return m_contents;
}

QSize StackPopupController::room() const
{
    return m_room;
}

qreal StackPopupController::anchor() const
{
    return m_anchor;
}

void StackPopupController::setRoom(const QSize &room)
{
    if (m_room != room) {
        m_room = room;
        Q_EMIT roomChanged();
    }
}

void StackPopupController::show(const QString &itemId, qreal center)
{
    const auto item = m_model->extraAt(m_model->findItem({}, {}, itemId));
    if (item.source != m_model->stacks()) {
        return;
    }
    closeAny();
    ++m_showing;
    m_itemId = itemId;
    m_view = static_cast<int>(m_model->stacks()->view(item.row));
    m_anchor = center;
    m_contents->open(m_model->stacks()->path(item.row), m_model->stacks()->sort(item.row));
    Q_EMIT itemChanged();
    openAt(center);
}

void StackPopupController::prepare()
{
    const QString provider = QStringLiteral("filepreview");
    if (!m_dockView->engine()->imageProvider(provider)) {
        m_dockView->engine()->addImageProvider(provider, new FilePreviewProvider);
    }
}

void StackPopupController::closing()
{
    m_itemId.clear();
    Q_EMIT itemChanged();
}

QRect StackPopupController::inputRect() const
{
    // A fan is much narrower than its place.
    return view()->rootObject()->property("inputRect").toRectF().toAlignedRect();
}

void StackPopupController::activate(const QString &token)
{
    const int row = m_contents->rowOf(token);
    if (!isOpen() || row < 0) {
        return;
    }
    const FolderEntry entry = m_contents->at(row);
    const QString path = m_contents->entryPath(row);
    if (entry.isDir) {
        m_contents->enter(row);
    } else if (!entry.isLink) {
        openAndClose(path, entry.id);
    } else {
        const auto look = [path]() {
            return QFileInfo(path).isDir();
        };
        offThreadOnce(this,
                      QStringLiteral("enter:") + path,
                      Patience,
                      look,
                      [this, token, path, id = entry.id, showing = m_showing](const std::optional<bool> &isFolder) {
                          const int row = m_contents->rowOf(token);
                          if (!isOpen() || m_showing != showing || row < 0) {
                              return;
                          }
                          if (isFolder.value_or(false)) {
                              m_contents->enter(row);
                          } else {
                              openAndClose(path, id); // says so if the target does not respond
                          }
                      });
    }
}

void StackPopupController::openInFileManager()
{
    if (isOpen()) {
        openAndClose(m_contents->path());
    }
}

void StackPopupController::openAndClose(const QString &path, const std::optional<FileId> &chosen)
{
    // Closed once the application has started: the activation token is granted
    // to the focused surface.
    const auto done = [this, showing = m_showing]() {
        if (m_showing == showing) {
            close();
        }
    };
    openPath(this, path, done, chosen);
}

QList<QUrl> StackPopupController::draggedUrls() const
{
    return s_dragged;
}

void StackPopupController::releaseDragged(const QJSValue &act)
{
    if (s_dragged.isEmpty()) {
        return;
    }
    withUnchanged(this, s_dragged.constFirst().toLocalFile(), s_draggedId, [this, act, urls = s_dragged]() {
        act.call({m_dockView->engine()->toScriptValue(urls)});
    });
}

void StackPopupController::dragOut(const QString &token, const QImage &picture, QPointF hotSpot)
{
    const int row = m_contents->rowOf(token);
    if (!isOpen() || row < 0) {
        return;
    }
    const QString path = m_contents->entryPath(row);
    const FileId id = m_contents->at(row).id;
    const auto look = [path, id]() {
        return FileId::at(path) == id;
    };
    offThreadOnce(this,
                  QStringLiteral("drag:") + path,
                  Patience,
                  look,
                  [this, path, id, picture, hotSpot, showing = m_showing](const std::optional<bool> &same) {
                      if (!same.value_or(false) || !isOpen() || m_showing != showing || !s_dragged.isEmpty()) {
                          return;
                      }
                      s_dragged = {QUrl::fromLocalFile(path)};
                      s_draggedId = id;
                      setDragging(true);
                      Q_EMIT dragStarted();
                      // QDrag::exec() runs its own event loop: not from inside a handler.
                      const auto drag = [this, picture, hotSpot]() {
                          const QPointer<StackPopupController> self(this);
                          auto *drag = new QDrag(view());
                          auto *data = new QMimeData;
                          data->setUrls(s_dragged);
                          drag->setMimeData(data);
                          if (!picture.isNull()) {
                              drag->setPixmap(QPixmap::fromImage(picture));
                              drag->setHotSpot(hotSpot.toPoint());
                          }
                          // The target does what it does to files; nothing is removed here.
                          drag->exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, Qt::CopyAction);
                          s_dragged.clear();
                          if (self) {
                              setDragging(false);
                          }
                      };
                      QMetaObject::invokeMethod(this, drag, Qt::QueuedConnection);
                  });
}

} // namespace krema
