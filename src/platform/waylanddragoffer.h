// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QPoint>
#include <QUrl>

class QWindow;

/**
 * What Krema tells KWin about a drag from another application.
 *
 * QtWayland answers every accepted drag with all actions the source offers and
 * a preferred one. KWin then picks Move when Shift is held (or when it is the
 * only action), and a source that hears Move may delete its originals. Neither
 * the preference nor the outcome is under a Qt application's control, so the
 * offer itself is narrowed. A source takes the action that was negotiated
 * before the release; refusing the drop event is too late.
 */
namespace krema::dragoffer
{

/// Make Qt answer the drag over @p window with Copy only, from its next event
/// on. DropEvent.supportedActions shows whether that has taken effect.
void limitToCopy(QWindow *window);

/// Let Qt handle the drag at @p position once more, as if the pointer had moved.
/// A resting pointer sends no events, yet the answer can change: after
/// limitToCopy(), when the dock has finished sliding in, or with Ctrl.
void repeatMotion(QWindow *window, const QPoint &position);

/// Withdraw an earlier acceptance without waiting for the next motion, so a
/// release cancels the drag.
void refuse(QWindow *window);

/// The files behind an "application/vnd.portal.filetransfer" key, empty if the
/// portal does not know it. Asks once: most sources let a key be used one time.
/// Qt asks too when it reads the URLs of a drag, but waits only 10 ms and then
/// returns whatever other list the source sent, without telling.
[[nodiscard]] QList<QUrl> portalFiles(const QString &key);

/// The source's own text/uri-list. Qt answers this format with the portal's
/// files instead whenever the source sends a transfer key.
[[nodiscard]] QByteArray uriList(QWindow *window);

/// Whether @p uriList names exactly @p files. The portal follows symbolic
/// links, so for a dragged link it returns the file behind it, which the user
/// did not drag. Links in the directory part make no difference.
[[nodiscard]] bool namesFiles(const QByteArray &uriList, const QList<QUrl> &files);

} // namespace krema::dragoffer
