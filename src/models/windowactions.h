// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QString>
#include <QStringList>
#include <QVariantList>

#include <optional>

class QFontMetrics;
class QMenu;

namespace krema
{

class DockModel;

/// @p text of a window, file or application as the text of a menu entry: on one
/// line, no wider than Plasma's menus allow, and without mnemonics.
[[nodiscard]] QString menuText(const QString &text, const QFontMetrics &metrics);

/**
 * The window entries of an application's menu, with the wording and order of
 * Plasma's task manager. @p windows are the windows the menu is about. Its
 * entries act on those that are still open, wherever their rows are by then,
 * and not on a window that opened later.
 */

/// The windows of the item at @p index, for the functions below.
[[nodiscard]] QVariantList itemWindowIds(const DockModel *model, int index);
/// IDs of the first of @p windows in the list of the item, empty if none is open.
[[nodiscard]] QVariantList firstWindow(const DockModel *model, const QVariantList &windows);
/// Process of the open window with the IDs @p window, 0 once it is closed.
[[nodiscard]] qint64 windowProcess(const DockModel *model, const QVariantList &window);

void closeWindows(const DockModel *model, const QVariantList &windows);

/// The windows of a group, to switch to one.
void addWindowList(QMenu *menu, DockModel *model, const QVariantList &windows);
/// "Move to Desktop" while there are several virtual desktops.
void addDesktopMenu(QMenu *menu, DockModel *model, const QVariantList &windows);
/// "Show in Activities" while several activities run.
void addActivityMenu(QMenu *menu, DockModel *model, const QVariantList &windows);
/// Move, resize, maximize and so on: @p entry of MenuLayout. Nothing if the
/// running Plasma does not have it.
void addWindowAction(QMenu *menu, DockModel *model, const QVariantList &windows, const QString &entry);

/// The activities of a window that is on @p own (none means all) once it is also
/// on @p id. Nothing if that changes nothing. When all windows of the menu are
/// @p everywhere, choosing one activity limits them to it.
[[nodiscard]] std::optional<QStringList> withActivity(QStringList own, const QString &id, bool everywhere);
/// The same once it is no longer on @p id. A window of a group whose others are
/// elsewhere (not @p onlyThere) keeps its last activity, as none means all.
[[nodiscard]] std::optional<QStringList> withoutActivity(QStringList own, const QString &id, bool onlyThere);

} // namespace krema
