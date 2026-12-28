// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QList>
#include <QMetaProperty>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariant>

#include <functional>

class KConfigSkeletonItem;
class KremaSettings;

namespace krema
{

/**
 * Undo history and defaults of all settings except RecentApps, which changes on
 * the dock itself. Of a setting that can be changed in both places it records
 * only the changes made in Settings.
 *
 * Changes that follow each other quickly (a drag, a click that sets several
 * settings) form one undo step. Values are written through the KremaSettings
 * properties, so undo and restore apply live and are saved like any edit.
 * Settings are identified by their kcfg names.
 */
class SettingsHistory : public QObject
{
    Q_OBJECT

public:
    explicit SettingsHistory(KremaSettings *settings, QObject *parent = nullptr);

    /// Record changes from now on, starting with an empty history.
    void start();
    /// Stop recording and forget all steps.
    void stop();

    void undo();
    void redo();

    /// Store a value set on the dock itself. It is part of no step, and the
    /// steps no longer change this setting.
    void adopt(const QString &key, const QVariant &value);

    /// Add a step for a change already made to a value that KremaSettings does
    /// not hold, such as the override of a screen: @p write sets it, and
    /// @p key is the setting it stands for.
    void record(const QString &key, const QVariant &before, const QVariant &after, const std::function<void(const QVariant &)> &write);

    /// Settings changed by the next undo/redo step (empty: nothing to do).
    [[nodiscard]] QStringList undoKeys() const;
    [[nodiscard]] QStringList redoKeys() const;

    /// Reset the settings to their defaults as one undo step.
    void restoreDefaults(const QStringList &keys);
    [[nodiscard]] bool isDefault(const QStringList &keys) const;

    /// Increments on every settings change, recorded or not.
    [[nodiscard]] int revision() const;

Q_SIGNALS:
    void undoKeysChanged();
    void redoKeysChanged();
    void revisionChanged();

private Q_SLOTS:
    void onSettingChanged();

private:
    struct Entry {
        KConfigSkeletonItem *item;
        QMetaProperty property;
        /// Value at the last committed step.
        QVariant committed;
    };
    struct Change {
        qsizetype entry; ///< -1: a value set by write()
        QVariant before;
        QVariant after;
        QString key = {}; ///< with write only
        std::function<void(const QVariant &)> write = {};
    };
    using Step = QList<Change>;

    void takeSnapshot();
    [[nodiscard]] Step pendingStep() const;
    void commitPending();
    void append(const Step &step);
    void apply(const Step &step, QVariant Change::*value);
    [[nodiscard]] QStringList keysOf(const Step &step) const;
    void updateKeys();

    KremaSettings *m_settings;
    QList<Entry> m_entries;
    QList<Step> m_undo;
    QList<Step> m_redo;
    QStringList m_undoKeys;
    QStringList m_redoKeys;
    QTimer m_commitTimer;
    int m_revision = 0;
    bool m_recording = false;
    /// Changes since the last committed step may exist.
    bool m_pending = false;
    bool m_applying = false;
};

} // namespace krema
