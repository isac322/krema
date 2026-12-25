// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "mediaowner.h"

#include <QVersionNumber>

#include <algorithm>
#include <iterator>

using namespace Qt::StringLiterals;

namespace krema::media
{

namespace
{

template<typename Predicate>
QList<int> itemsWhere(const QList<WindowItem> &items, Predicate predicate)
{
    QList<int> found;
    for (int i = 0; i < items.size(); ++i) {
        if (predicate(items.at(i))) {
            found.append(i);
        }
    }
    return found;
}

/// The only candidate, or the only one titled after the track.
Owner chosen(const QList<WindowItem> &items, const QList<int> &candidates, const QString &title)
{
    if (candidates.size() == 1) {
        return {.item = candidates.first(), .app = {}};
    }
    QList<int> titled;
    if (!title.isEmpty()) {
        std::ranges::copy_if(candidates, std::back_inserter(titled), [&](int i) {
            return std::ranges::any_of(items.at(i).titles, [&title](const QString &window) {
                return window.contains(title, Qt::CaseInsensitive);
            });
        });
    }
    return titled.size() == 1 ? Owner{.item = titled.first(), .app = {}} : Owner{};
}

} // namespace

Owner ownerOf(const QList<WindowItem> &items, const Source &source, const Lookup &lookup, const QHash<process::Process, Owner> &owners)
{
    // Of an application that is not sandboxed, the names of the window, the
    // launcher and the unit can differ in case.
    const auto ofApp = [&](const QString &app, Qt::CaseSensitivity sensitivity) -> Owner {
        const QList<int> own = itemsWhere(items, [&](const WindowItem &item) {
            return item.app.compare(app, sensitivity) == 0;
        });
        return own.isEmpty() ? Owner{.item = -1, .app = app} : chosen(items, own, source.title);
    };

    if (source.process.lineage.isEmpty() && source.process.sandbox.isEmpty()) {
        return {}; // nothing is known about it
    }
    if (!source.process.sandbox.isEmpty()) {
        return ofApp(source.process.sandbox, Qt::CaseSensitive);
    }
    for (const process::Process &process : source.process.lineage) {
        const QList<int> own = itemsWhere(items, [&process](const WindowItem &item) {
            return item.pids.contains(process.pid);
        });
        // The parent may be gone, and its ID be that of an unrelated window.
        if (!own.isEmpty() && lookup.isRunning(process)) {
            return chosen(items, own, source.title);
        }
        if (const auto known = owners.constFind(process); known != owners.cend()) {
            return *known;
        }
    }
    if (!source.knownApp.isEmpty()) {
        const QString app = lookup.appNamed({source.knownApp});
        return ofApp(app.isEmpty() ? source.knownApp : app, Qt::CaseInsensitive);
    }
    const QString app = source.needsWindow ? QString() : lookup.appNamed(source.process.unitIds);
    return app.isEmpty() ? Owner{} : ofApp(app, Qt::CaseInsensitive);
}

int pidOf(const QVariant &value)
{
    const QString text = value.toString();
    const int pid = text.toInt();
    return pid > 1 && QString::number(pid) == text ? pid : 0;
}

bool isMarked(const QVariantMap &client)
{
    return client.contains(u"pipewire.client.access"_s) || client.contains(u"pipewire.access.portal.app_id"_s) || client.contains(u"pipewire.snap.id"_s);
}

bool marksAreGenuine(int server, const QList<QVariantMap> &clients)
{
    static const QVersionNumber filtering(1, 6, 12);
    bool vouched = false;
    for (const QVariantMap &client : clients) {
        if (pidOf(client.value(u"pipewire.sec.pid"_s)) != server) {
            continue;
        }
        if (QVersionNumber::fromString(client.value(u"core.version"_s).toString()) < filtering) {
            return false;
        }
        vouched |= !isMarked(client);
    }
    return vouched;
}

} // namespace krema::media
