// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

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

/// Withdraw an earlier acceptance without waiting for the next motion, so a
/// release cancels the drag.
void refuse(QWindow *window);

} // namespace krema::dragoffer
