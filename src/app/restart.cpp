// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "restart.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QList>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <utility>

#include <unistd.h>

namespace krema::Restart
{

namespace
{

constexpr const char *kPageVariable = "KREMA_SETTINGS_PAGE";

struct State {
    QList<QByteArray> arguments;
    QList<QByteArray> environment;
    bool requested = false;
};

State &state()
{
    static State instance;
    return instance;
}

QList<char *> pointers(QList<QByteArray> &strings)
{
    QList<char *> result;
    result.reserve(strings.size() + 1);
    for (QByteArray &string : strings) {
        result.append(string.data());
    }
    result.append(nullptr);
    return result;
}

} // namespace

void remember(int argc, char **argv)
{
    state().arguments = QList<QByteArray>(argv, argv + argc);
    const QByteArray page = QByteArray(kPageVariable) + '=';
    for (char **variable = environ; *variable; ++variable) {
        if (std::strncmp(*variable, page.constData(), page.size()) != 0) {
            state().environment.append(*variable);
        }
    }
}

void request(const QString &settingsPage)
{
    if (std::exchange(state().requested, true)) {
        return;
    }
    state().environment.append(QByteArray(kPageVariable) + '=' + settingsPage.toUtf8());
    QCoreApplication::quit();
}

bool isRequested()
{
    return state().requested;
}

void execute()
{
    QList<char *> arguments = pointers(state().arguments);
    QList<char *> environment = pointers(state().environment);
    environ = environment.data();
    execvp(arguments.first(), arguments.data());
    std::fprintf(stderr, "Krema could not start again: %s\n", std::strerror(errno));
}

QString takeSettingsPage()
{
    const QString page = qEnvironmentVariable(kPageVariable);
    qunsetenv(kPageVariable);
    return page;
}

} // namespace krema::Restart
