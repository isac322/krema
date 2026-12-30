// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QSize>

class QJSValue;
class QQuickItem;

namespace krema
{

/**
 * Item.grabToImage() for QML, but @p callback gets the image itself.
 *
 * With Qt 6.12, the result of QML's own method belongs to the item. If the item
 * is deleted while the render thread draws the image, that thread goes on with
 * freed memory (#328). Here nothing frees the result before it is ready.
 *
 * The image is null if the item was deleted before it was drawn. @return false
 * if there is nothing to grab; @p callback is not called then.
 */
bool grabItemImage(QQuickItem *item, const QJSValue &callback, const QSize &size);

} // namespace krema
