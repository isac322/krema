// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/interfaces/catch_interfaces_capture.hpp>

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>

#include <string>

namespace krema::test
{

/// The application database (KSycoca), the language of KConfig and the data
/// directory of a KIO worker are read once per process, from the environment
/// that a case sets. So such a case starts with
///     if (ranInOwnProcess()) { return; }
/// This runs the case alone in a new process and checks that it passed; there
/// it returns false, and the case does its work. Any order of cases works then.
inline bool ranInOwnProcess()
{
    const auto name = QString::fromStdString(Catch::getResultCapture().getCurrentTestName());
    constexpr auto variable = "KREMA_TEST_OWN_PROCESS";
    if (qEnvironmentVariable(variable) == name) {
        return false;
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QLatin1String(variable), name);
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    // Not QCoreApplication::applicationFilePath(): there may be no application.
    // A comma separates the names of a Catch2 test spec.
    process.start(QFile::symLinkTarget(QStringLiteral("/proc/self/exe")), {QString(name).replace(QLatin1Char(','), QLatin1String("\\,"))});
    const bool finished = process.waitForFinished(60000);
    INFO(process.readAll().toStdString());
    REQUIRE(finished);
    REQUIRE(process.exitStatus() == QProcess::NormalExit);
    REQUIRE(process.exitCode() == 0);
    return true;
}

} // namespace krema::test
