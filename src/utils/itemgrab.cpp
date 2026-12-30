// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "itemgrab.h"

#include <QImage>
#include <QJSEngine>
#include <QJSValue>
#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QQuickWindow>

namespace krema
{

bool grabItemImage(QQuickItem *item, const QJSValue &callback, const QSize &size)
{
    QJSEngine *engine = qjsEngine(item);
    const QSharedPointer<QQuickItemGrabResult> result = engine ? item->grabToImage(size) : nullptr;
    if (!result) {
        return false;
    }
    // The connection keeps the result: until this ran, or the window is gone and
    // cannot draw it any more. Queued, so that the result is not deleted while
    // it handles its own event.
    QObject::connect(
        result.get(),
        &QQuickItemGrabResult::ready,
        item->window(),
        [result, engine, callback]() {
            callback.call({engine->toScriptValue(result->image())});
        },
        static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::SingleShotConnection));
    return true;
}

} // namespace krema
