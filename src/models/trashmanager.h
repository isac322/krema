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

class TrashUndo;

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
    /// Ctrl, Shift and Alt as Qt::KeyboardModifiers. Watched as long as Trash or
    /// a folder is shown, because an external drag gives the dock no keyboard focus and
    /// asking only then could answer too late.
    Q_PROPERTY(int heldModifiers READ heldModifiers NOTIFY heldModifiersChanged)

public:
    explicit TrashManager(QObject *parent = nullptr);
    ~TrashManager() override;

    void setActive(bool active);
    /// Follow heldModifiers.
    void watchModifiers(bool watch);

    /// False inside a Flatpak: neither the user's files nor their trash are
    /// there, and the trash portal can only take files, not list or empty.
    [[nodiscard]] static bool isAvailable();
    [[nodiscard]] bool isEmpty() const;
    [[nodiscard]] int heldModifiers() const;
    /// Takes back drops of trashUrls().
    [[nodiscard]] TrashUndo *undo() const;
    /// Full-color theme icon for the current state.
    [[nodiscard]] QString iconName() const;

    /// Directory of the trash for the volume of the home directory.
    [[nodiscard]] static QString homeTrash();
    /// Directory of the user's trash on the volume mounted at @p top, by the
    /// rules of kio_trash, or empty. Slow on a slow mount.
    [[nodiscard]] static QString volumeTrash(const QString &top);
    /// Whether every one of @p urls is an existing local entry, not a symbolic
    /// link and not in the trash yet.
    /// Slow on a slow mount.
    [[nodiscard]] static bool canTrash(const QList<QUrl> &urls);

    /// Whether every one of @p urls is an existing local entry, which can be a
    /// symbolic link, and not in the trash.
    /// Slow on a slow mount.
    [[nodiscard]] static bool canMove(const QList<QUrl> &urls);

    /// Open trash:/ in the file manager.
    void openTrash();
    /// Move @p urls to the trash, honoring the user's KDE confirmation settings.
    /// Does nothing unless canTrash().
    Q_INVOKABLE void trashUrls(const QList<QUrl> &urls);
    /// Empty the trash after KDE's standard confirmation.
    void emptyTrash();

Q_SIGNALS:
    void emptyChanged();
    void heldModifiersChanged();

private:
    Q_INVOKABLE void refresh();
    void lookAtOtherVolumes();
    void setEmpty(bool empty);

    TrashUndo *m_undo;
    KDirWatch *m_watch = nullptr;
    KModifierKeyInfo *m_keys = nullptr;
    OrgKdeKDirNotifyInterface *m_dirNotify = nullptr;
    QPointer<KJob> m_emptyJob;
    bool m_looking = false;
    bool m_lookAgain = false;
    bool m_empty = true;
};

} // namespace krema
