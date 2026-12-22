// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QUrl>

class KDirWatch;
class KModifierKeyInfo;
class KJob;
class OrgKdeKDirNotifyInterface;

namespace krema
{

/**
 * State of trash:/ and the operations of the dock's Trash item.
 *
 * Nothing is watched until setActive(true). The state is refreshed only on
 * change notifications: KIO's own (KDirNotify, which covers every volume) and
 * a directory watch on the home trash for programs that do not use KIO.
 */
class TrashManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool empty READ isEmpty NOTIFY emptyChanged)
    /// Ctrl is held: files dragged now are to be copied, not trashed. Watched
    /// as long as Trash is shown, because an external drag gives the dock no
    /// keyboard focus and asking only then could answer too late.
    Q_PROPERTY(bool copyKeyHeld READ isCopyKeyHeld NOTIFY copyKeyHeldChanged)

public:
    explicit TrashManager(QObject *parent = nullptr);
    ~TrashManager() override;

    void setActive(bool active);

    [[nodiscard]] bool isEmpty() const;
    [[nodiscard]] bool isCopyKeyHeld() const;
    /// Full-color theme icon for the current state.
    [[nodiscard]] QString iconName() const;

    /// Whether all of @p urls are local files that are not in the trash yet.
    Q_INVOKABLE bool canTrash(const QList<QUrl> &urls) const;

    /// Open trash:/ in the file manager.
    void openTrash();
    /// Move @p urls to the trash, honoring the user's KDE confirmation settings.
    void trashUrls(const QList<QUrl> &urls);
    /// Empty the trash after KDE's standard confirmation.
    void emptyTrash();

Q_SIGNALS:
    void emptyChanged();
    void copyKeyHeldChanged();

private:
    Q_INVOKABLE void refresh();
    void listAllVolumes();
    void setEmpty(bool empty);

    KDirWatch *m_watch = nullptr;
    KModifierKeyInfo *m_keys = nullptr;
    OrgKdeKDirNotifyInterface *m_dirNotify = nullptr;
    QPointer<KJob> m_listJob;
    QPointer<KJob> m_emptyJob;
    bool m_listAgain = false;
    bool m_empty = true;
};

} // namespace krema
