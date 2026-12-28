// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "settingshistory.h"

#include "krema.h"

#include <QGuiApplication>

#include <algorithm>
#include <chrono>
#include <utility>

using namespace std::chrono_literals;

namespace krema
{

namespace
{

/// Changes closer together than this belong to the same undo step.
constexpr auto kCoalesceInterval = 600ms;
constexpr qsizetype kMaxSteps = 100;

} // namespace

SettingsHistory::SettingsHistory(KremaSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_commitTimer.setSingleShot(true);
    m_commitTimer.setInterval(kCoalesceInterval);
    connect(&m_commitTimer, &QTimer::timeout, this, [this] {
        // A drag is one step however long the pointer rests during it.
        if (QGuiApplication::mouseButtons() != Qt::NoButton) {
            m_commitTimer.start();
            return;
        }
        commitPending();
        updateKeys();
    });

    const QMetaObject *meta = m_settings->metaObject();
    const QMetaMethod changeHandler = staticMetaObject.method(staticMetaObject.indexOfSlot("onSettingChanged()"));
    const auto items = m_settings->items();
    m_entries.reserve(items.size());
    for (KConfigSkeletonItem *item : items) {
        if (item->name() == QLatin1String("RecentApps")) {
            continue;
        }
        // KConfigXT names the property after the entry, first letter lowercase.
        QString propertyName = item->name();
        propertyName[0] = propertyName[0].toLower();
        const QMetaProperty property = meta->property(meta->indexOfProperty(propertyName.toLatin1().constData()));
        Q_ASSERT(property.hasNotifySignal());
        connect(m_settings, property.notifySignal(), this, changeHandler);
        m_entries.append(Entry{item, property, {}});
    }
}

void SettingsHistory::start()
{
    stop();
    takeSnapshot();
    m_recording = true;
}

void SettingsHistory::stop()
{
    m_recording = false;
    m_pending = false;
    m_commitTimer.stop();
    m_undo.clear();
    m_redo.clear();
    updateKeys();
}

void SettingsHistory::undo()
{
    commitPending();
    if (!m_undo.isEmpty()) {
        const Step step = m_undo.takeLast();
        apply(step, &Change::before);
        m_redo.append(step);
    }
    updateKeys();
}

void SettingsHistory::redo()
{
    commitPending();
    if (!m_redo.isEmpty()) {
        const Step step = m_redo.takeLast();
        apply(step, &Change::after);
        m_undo.append(step);
    }
    updateKeys();
}

void SettingsHistory::adopt(const QString &key, const QVariant &value)
{
    const auto entry = std::ranges::find_if(m_entries, [&key](const Entry &candidate) {
        return candidate.item->name() == key;
    });
    Q_ASSERT(entry != m_entries.end());
    // Steps would bring back a value from before this one.
    const qsizetype index = std::distance(m_entries.begin(), entry);
    for (QList<Step> *steps : {&m_undo, &m_redo}) {
        for (Step &step : *steps) {
            step.removeIf([index](const Change &change) {
                return change.entry == index;
            });
        }
        steps->removeIf([](const Step &step) {
            return step.isEmpty();
        });
    }
    m_applying = true;
    entry->property.write(m_settings, value);
    m_applying = false;
    entry->committed = entry->item->property();
    updateKeys();
}

void SettingsHistory::record(const QString &key, const QVariant &before, const QVariant &after, const std::function<void(const QVariant &)> &write)
{
    if (!m_recording) {
        return;
    }
    commitPending();
    append({Change{-1, before, after, key, write}});
    updateKeys();
}

QStringList SettingsHistory::undoKeys() const
{
    return m_undoKeys;
}

QStringList SettingsHistory::redoKeys() const
{
    return m_redoKeys;
}

void SettingsHistory::restoreDefaults(const QStringList &keys)
{
    commitPending();
    for (const Entry &entry : std::as_const(m_entries)) {
        if (keys.contains(entry.item->name())) {
            entry.property.write(m_settings, entry.item->getDefault());
        }
    }
    commitPending();
    updateKeys();
}

bool SettingsHistory::isDefault(const QStringList &keys) const
{
    return std::ranges::all_of(m_entries, [&keys](const Entry &entry) {
        return entry.item->isDefault() || !keys.contains(entry.item->name());
    });
}

int SettingsHistory::revision() const
{
    return m_revision;
}

void SettingsHistory::onSettingChanged()
{
    if (m_recording && !m_applying) {
        m_pending = true;
        m_commitTimer.start();
        updateKeys();
    }
    ++m_revision;
    Q_EMIT revisionChanged();
}

void SettingsHistory::takeSnapshot()
{
    for (Entry &entry : m_entries) {
        entry.committed = entry.item->property();
    }
}

SettingsHistory::Step SettingsHistory::pendingStep() const
{
    Step step;
    if (!m_pending) {
        return step;
    }
    for (qsizetype i = 0; i < m_entries.size(); ++i) {
        const Entry &entry = m_entries.at(i);
        const QVariant current = entry.item->property();
        if (current != entry.committed) {
            step.append(Change{i, entry.committed, current});
        }
    }
    return step;
}

void SettingsHistory::commitPending()
{
    const Step step = pendingStep();
    m_pending = false;
    m_commitTimer.stop();
    if (step.isEmpty()) {
        return;
    }
    for (const Change &change : step) {
        m_entries[change.entry].committed = change.after;
    }
    append(step);
}

void SettingsHistory::append(const Step &step)
{
    m_redo.clear();
    m_undo.append(step);
    if (m_undo.size() > kMaxSteps) {
        m_undo.removeFirst();
    }
}

void SettingsHistory::apply(const Step &step, QVariant Change::*value)
{
    m_applying = true;
    for (const Change &change : step) {
        if (change.write) {
            change.write(change.*value);
        } else {
            m_entries.at(change.entry).property.write(m_settings, change.*value);
        }
    }
    m_applying = false;
    takeSnapshot();
}

QStringList SettingsHistory::keysOf(const Step &step) const
{
    QStringList keys;
    keys.reserve(step.size());
    for (const Change &change : step) {
        keys.append(change.write ? change.key : m_entries.at(change.entry).item->name());
    }
    return keys;
}

void SettingsHistory::updateKeys()
{
    const Step pending = pendingStep();

    QStringList undoKeys = !pending.isEmpty() ? keysOf(pending) : m_undo.isEmpty() ? QStringList() : keysOf(m_undo.constLast());
    // A pending change hides redo; committing it clears redo, returning to the
    // start brings it back.
    QStringList redoKeys = !pending.isEmpty() || m_redo.isEmpty() ? QStringList() : keysOf(m_redo.constLast());
    const bool undoChanged = undoKeys != m_undoKeys;
    const bool redoChanged = redoKeys != m_redoKeys;
    m_undoKeys = std::move(undoKeys);
    m_redoKeys = std::move(redoKeys);
    if (undoChanged) {
        Q_EMIT undoKeysChanged();
    }
    if (redoChanged) {
        Q_EMIT redoKeysChanged();
    }
}

} // namespace krema
