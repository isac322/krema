// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QQmlEngine>
#include <QVariant>

namespace krema
{

/**
 * Exposes @p object to the QML of @p engine as the com.bhyoo.krema singleton
 * @p name. Every engine (one per dock) sees its own object. Call it before the
 * engine loads QML; the caller keeps ownership.
 *
 * Do not use a context property for an upper-case name: QML first takes such a
 * name for a type and looks for its file on every single read, which is not
 * cached and dominated the CPU time of the zoom animation.
 *
 * @p name must be a string literal, and the same one for every call with T.
 */
template<typename T>
void setEngineSingleton(QQmlEngine *engine, const char *name, T *object)
{
    engine->setProperty(name, QVariant::fromValue<QObject *>(object));
    [[maybe_unused]] static const int typeId =
        qmlRegisterSingletonType<T>("com.bhyoo.krema", 1, 0, name, [name](QQmlEngine *qmlEngine, QJSEngine *) -> QObject * {
            auto *instance = qmlEngine->property(name).template value<QObject *>();
            QQmlEngine::setObjectOwnership(instance, QQmlEngine::CppOwnership);
            return instance;
        });
}

} // namespace krema
