// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "stackpopupcontroller.h"

#include "dockview.h"
#include "dockvisibilitycontroller.h"
#include "models/foldercontentsmodel.h"
#include "platform/dockplatform.h"
#include "style/backgroundstyle.h"

#include <KIO/OpenUrlJob>
#include <LayerShellQt/Window>

#include <QDrag>
#include <QKeyEvent>
#include <QLoggingCategory>
#include <QMimeData>
#include <QPainterPath>
#include <QPixmap>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include <QScreen>
#include <QTransform>

#include <algorithm>

Q_LOGGING_CATEGORY(lcStack, "krema.shell.stack")

namespace krema
{

namespace
{
void openUrl(const QUrl &url)
{
    auto *job = new KIO::OpenUrlJob(url);
    job->start();
}
} // namespace

StackPopupController::StackPopupController(DockView *dockView, QObject *parent)
    : QObject(parent)
    , m_dockView(dockView)
{
}

StackPopupController::~StackPopupController() = default;

bool StackPopupController::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_view.get() && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        Q_EMIT closeRequested();
        return true;
    }
    return QObject::eventFilter(watched, event);
}

bool StackPopupController::isVisible() const
{
    return m_visible;
}

QObject *StackPopupController::contents() const
{
    return m_contents;
}

QString StackPopupController::title() const
{
    return m_title;
}

int StackPopupController::view() const
{
    return m_viewMode;
}

int StackPopupController::sectionRow() const
{
    return m_sectionRow;
}

qreal StackPopupController::anchorX() const
{
    return m_anchorX;
}

qreal StackPopupController::anchorY() const
{
    return m_anchorY;
}

qreal StackPopupController::tileExtent() const
{
    return m_tileExtent;
}

int StackPopupController::dockExtent() const
{
    return m_dockExtent;
}

bool StackPopupController::isCollapsing() const
{
    return m_collapsing;
}

void StackPopupController::setCollapsing(bool collapsing)
{
    if (m_collapsing == collapsing) {
        return;
    }
    m_collapsing = collapsing;
    Q_EMIT collapsingChanged();
}

void StackPopupController::ensureView()
{
    if (m_view || !m_dockView) {
        return;
    }
    // Share the dock's engine so the dock's QML types and singletons are available.
    m_view = std::make_unique<QQuickView>(m_dockView->engine(), nullptr);
    m_view->setColor(Qt::transparent);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);

    if (auto *layerWindow = LayerShellQt::Window::get(m_view.get())) {
        if (auto *screen = m_dockView->screen()) {
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
            layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
            layerWindow->setScreen(screen);
#endif
            m_view->setScreen(screen);
            if (!m_view->handle()) {
                m_view->setPosition(screen->geometry().topLeft());
            }
        }
        layerWindow->setLayer(LayerShellQt::Window::LayerOverlay);
        // Mapped only while a stack is open. Scoped as part of the dock: KWin
        // fades other (normal) surfaces in and out, which would leave a ghost
        // of the fan above the tile after it has collapsed.
        layerWindow->setScope(QStringLiteral("dock"));
        // -1: place it from the screen edge itself. With 0 KWin would also
        // move it clear of the dock's reserved zone, on top of the margin
        // below, leaving the stack a whole dock height too high.
        layerWindow->setExclusiveZone(-1);
        layerWindow->setCloseOnDismissed(false);
    }
    m_view->rootContext()->setContextProperty(QStringLiteral("DockStack"), this);
    // Escape closes the stack whatever item has focus in the popup.
    m_view->installEventFilter(this);
    m_view->setSource(QUrl(QStringLiteral("qrc:/qml/StackPopup.qml")));
    if (m_view->status() == QQuickView::Error) {
        const auto errors = m_view->errors();
        for (const auto &error : errors) {
            qCCritical(lcStack) << "Stack popup QML error:" << error.toString();
        }
    }
}

void StackPopupController::syncScreen()
{
    if (!m_view || !m_dockView) {
        return;
    }
    QScreen *screen = m_dockView->screen();
    if (!screen || m_view->screen() == screen) {
        return;
    }
    if (auto *layerWindow = LayerShellQt::Window::get(m_view.get())) {
#ifdef KREMA_COMPAT_NO_LAYERSHELL_SCREEN
        layerWindow->setScreenConfiguration(LayerShellQt::Window::ScreenFromQWindow);
#else
        layerWindow->setScreen(screen);
#endif
    }
    m_view->setScreen(screen);
    if (!m_view->handle()) {
        m_view->setPosition(screen->geometry().topLeft());
    }
}

void StackPopupController::applyEdgeLayout()
{
    auto *layerWindow = m_view ? LayerShellQt::Window::get(m_view.get()) : nullptr;
    if (!layerWindow || !m_dockView) {
        return;
    }
    syncScreen();
    // Cover the whole screen, the dock's bar included (a closing fan sinks
    // back into its tile), but take no input over the bar: the dock stays
    // clickable (clicking the open stack's tile again closes it).
    // displayedPanelBarHeight() already includes the floating edge distance.
    m_dockExtent = m_dockView->displayedPanelBarHeight();
    LayerShellQt::Window::Anchors anchors;
    anchors.setFlag(LayerShellQt::Window::AnchorTop);
    anchors.setFlag(LayerShellQt::Window::AnchorBottom);
    anchors.setFlag(LayerShellQt::Window::AnchorLeft);
    anchors.setFlag(LayerShellQt::Window::AnchorRight);
    layerWindow->setAnchors(anchors);
    layerWindow->setMargins(QMargins());
    const QSize size = m_dockView->screen() ? m_dockView->screen()->geometry().size() : m_view->size();
    QRect bar;
    switch (m_dockView->platform()->edge()) {
    case DockPlatform::Edge::Top:
        bar = QRect(0, 0, size.width(), m_dockExtent);
        break;
    case DockPlatform::Edge::Left:
        bar = QRect(0, 0, m_dockExtent, size.height());
        break;
    case DockPlatform::Edge::Right:
        bar = QRect(size.width() - m_dockExtent, 0, m_dockExtent, size.height());
        break;
    case DockPlatform::Edge::Bottom:
    default:
        bar = QRect(0, size.height() - m_dockExtent, size.width(), m_dockExtent);
        break;
    }
    // QtWayland turns the mask into the surface's input region.
    m_view->setMask(QRegion(QRect(QPoint(), size)).subtracted(bar));
}

void StackPopupController::toggle(int sectionRow, QObject *contents, const QString &title, int view, qreal globalX, qreal globalY, qreal extent)
{
    qCDebug(lcStack) << "toggle row" << sectionRow << "contents" << contents << "view" << view << "at" << globalX << globalY;
    if (m_visible && sectionRow == m_sectionRow) {
        // Clicking the tile again closes the stack, animated; clicking it
        // while it is still collapsing opens it again from where it is.
        if (m_collapsing) {
            Q_EMIT reopenRequested();
        } else {
            Q_EMIT closeRequested();
        }
        return;
    }
    if (!contents) {
        return;
    }
    ensureView();
    // Never show the surface without its content: an empty overlay would take
    // every click on the screen with nothing to close it.
    if (!m_view || !m_view->rootObject()) {
        qCWarning(lcStack) << "Stack popup not shown: its QML did not load";
        return;
    }
    // Switching to another stack: its subfolder listers are no longer needed.
    if (m_visible && sectionRow != m_sectionRow) {
        qDeleteAll(m_subContents);
        m_subContents.clear();
    }
    m_contents = contents;
    m_title = title;
    m_viewMode = view;
    m_sectionRow = sectionRow;
    setTile(globalX, globalY, extent);

    applyEdgeLayout();
    if (auto *layerWindow = LayerShellQt::Window::get(m_view.get())) {
        layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
    }
    if (!m_visible) {
        m_visible = true;
        if (auto *visibility = m_dockView->visibilityController()) {
            visibility->setInteracting(true); // keep the dock shown while open
        }
        m_view->show();
        m_view->requestActivate();
        qCDebug(lcStack) << "stack popup shown, surface" << m_view->size();
        Q_EMIT visibleChanged();
    }
    // Announced once visible, so the popup starts its opening animation.
    Q_EMIT openedChanged();
}

void StackPopupController::updateTile(qreal globalX, qreal globalY, qreal extent)
{
    if (m_visible) {
        setTile(globalX, globalY, extent);
    }
}

void StackPopupController::setTile(qreal globalX, qreal globalY, qreal extent)
{
    if (!m_dockView) {
        return;
    }
    // The tile's centre on the screen. QtWayland cannot know where a layer
    // surface sits, so its "global" coordinates are not the screen's: measure
    // from the dock's anchored edge instead.
    const QSize screenSize = m_dockView->screen() ? m_dockView->screen()->geometry().size() : m_dockView->size();
    const QPointF local = m_dockView->mapFromGlobal(QPointF(globalX, globalY));
    qreal x = local.x();
    qreal y = local.y();
    switch (m_dockView->platform()->edge()) {
    case DockPlatform::Edge::Bottom:
        y = screenSize.height() - (m_dockView->height() - local.y());
        break;
    case DockPlatform::Edge::Right:
        x = screenSize.width() - (m_dockView->width() - local.x());
        break;
    case DockPlatform::Edge::Top:
    case DockPlatform::Edge::Left:
        break;
    }
    if (qFuzzyCompare(x, m_anchorX) && qFuzzyCompare(y, m_anchorY) && qFuzzyCompare(extent, m_tileExtent)) {
        return;
    }
    m_anchorX = x;
    m_anchorY = y;
    m_tileExtent = extent;
    Q_EMIT tileChanged();
}

void StackPopupController::close()
{
    if (!m_visible) {
        return;
    }
    m_visible = false;
    m_sectionRow = -1;
    setCollapsing(false);
    if (m_view) {
        removeBackgroundFromWindow(m_view.get());
        if (auto *layerWindow = LayerShellQt::Window::get(m_view.get())) {
            layerWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        }
        m_view->hide();
    }
    if (m_dockView) {
        if (auto *visibility = m_dockView->visibilityController()) {
            visibility->setInteracting(false);
        }
    }
    qDeleteAll(m_subContents);
    m_subContents.clear();
    Q_EMIT visibleChanged();
    Q_EMIT openedChanged();
}

QObject *StackPopupController::subfolderContents(const QUrl &url, int sortOrder)
{
    auto *contents = new FolderContentsModel(url, this);
    contents->setSortOrder(sortOrder);
    m_subContents.append(contents);
    return contents;
}

void StackPopupController::openItem(QObject *contents, int row)
{
    if (auto *folder = qobject_cast<FolderContentsModel *>(contents)) {
        folder->openItem(row);
    }
    Q_EMIT closeRequested(); // collapses (animated), then calls close()
}

void StackPopupController::openInFileManager(const QUrl &url)
{
    openUrl(url);
    Q_EMIT closeRequested();
}

void StackPopupController::setPassThrough(bool passThrough)
{
    if (!m_view) {
        return;
    }
    if (passThrough) {
        // An empty mask would mean the whole surface: keep one pixel.
        m_view->setMask(QRegion(0, 0, 1, 1));
    } else {
        applyEdgeLayout();
    }
}

void StackPopupController::startFileDrag(const QUrl &url, const QImage &image, QPointF hotSpot)
{
    if (!m_view || m_fileDragging || !url.isValid()) {
        return;
    }
    m_fileDragging = true;
    // QDrag::exec() runs its own event loop: start it from the event loop,
    // not from inside the QML callback that asked for it.
    QMetaObject::invokeMethod(
        this,
        [this, url, image, hotSpot]() {
            if (!m_view) {
                m_fileDragging = false;
                Q_EMIT fileDragFinished();
                return;
            }
            auto *drag = new QDrag(m_view.get());
            auto *mimeData = new QMimeData;
            mimeData->setUrls({url});
            drag->setMimeData(mimeData);
            if (!image.isNull()) {
                // The grab carries the surface's device pixel ratio, so the
                // icon keeps the size it had in the stack.
                drag->setPixmap(QPixmap::fromImage(image));
                drag->setHotSpot(hotSpot.toPoint());
            }
            const QPointer<StackPopupController> guard(this);
            drag->exec(Qt::CopyAction | Qt::MoveAction | Qt::LinkAction, Qt::MoveAction);
            if (!guard) {
                return;
            }
            m_fileDragging = false;
            Q_EMIT fileDragFinished();
        },
        Qt::QueuedConnection);
}

void StackPopupController::setBlurShapes(const QVariantList &shapes)
{
    if (!m_view || !m_dockView) {
        return;
    }
    QRegion region;
    for (const QVariant &value : shapes) {
        const QVariantMap shape = value.toMap();
        if (shape.contains(QStringLiteral("points"))) {
            QPolygon polygon;
            const QVariantList points = shape.value(QStringLiteral("points")).toList();
            for (const QVariant &point : points) {
                polygon.append(point.toPointF().toPoint());
            }
            region += QRegion(polygon);
            continue;
        }
        const qreal width = shape.value(QStringLiteral("width")).toReal();
        const qreal height = shape.value(QStringLiteral("height")).toReal();
        if (width <= 0 || height <= 0) {
            continue;
        }
        const qreal radius = std::min(shape.value(QStringLiteral("radius")).toReal(), std::min(width, height) / 2);
        QPainterPath path;
        path.addRoundedRect(QRectF(-width / 2, -height / 2, width, height), radius, radius);
        QTransform transform;
        transform.translate(shape.value(QStringLiteral("cx")).toReal(), shape.value(QStringLiteral("cy")).toReal());
        transform.rotate(shape.value(QStringLiteral("rotation")).toReal());
        region += QRegion(transform.map(path).toFillPolygon().toPolygon());
    }
    const auto type = static_cast<BackgroundStyleType>(m_dockView->property("backgroundStyleType").toInt());
    // An empty region would blur the whole surface: remove the effects instead.
    if (region.isEmpty() || !styleUsesBlur(type)) {
        removeBackgroundFromWindow(m_view.get());
    } else {
        applyBackgroundToWindow(m_view.get(), type, region);
    }
}

} // namespace krema
