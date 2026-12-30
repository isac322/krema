// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <functional>

#include "utils/fileid.h"

class QObject;
class QString;

namespace krema
{

/// Open the file or folder @p path with its application, as Dolphin does on a
/// click, then call @p done. A mount that does not answer costs nobody time but
/// the user who clicked: @p path is looked at in another thread. With @p chosen,
/// nothing opens if another file has its name by now.
void openPath(QObject *context, const QString &path, const std::function<void()> &done = {}, const std::optional<FileId> &chosen = {});

/// Call @p act if the file at @p path is still @p chosen; else tell the user that
/// it is not there.
void withUnchanged(QObject *context, const QString &path, const FileId &chosen, const std::function<void()> &act);

} // namespace krema
