// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include <catch2/catch_test_macros.hpp>

#include "models/taskbackend.h"
#include "utils/wholegc.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDirIterator>
#include <QFile>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QScopeGuard>

#include <memory>

namespace
{
int deadlineChecks = 0;
}

// Takes the place of Qt's function, also for the calls inside Qt's QML library.
// An incremental collection asks it whether its time is up, one that runs in
// one go never does.
bool QDeadlineTimer::hasExpired() const noexcept
{
    ++deadlineChecks;
    return !isForever() && remainingTimeNSecs() == 0;
}

namespace
{

const QVersionNumber brokenQt(6, 10, 2);
const QVersionNumber fixedQt(6, 10, 3);

bool collectsInOneGo(QQmlEngine *engine)
{
    deadlineChecks = 0;
    engine->collectGarbage();
    return deadlineChecks == 0;
}

} // namespace

TEST_CASE("QML engines collect garbage in one go on a Qt that can crash otherwise", "[whole-gc]")
{
    static int argc = 1;
    static char name[] = "krema_unit_tests";
    static char *argv[] = {name, nullptr};
    std::unique_ptr<QCoreApplication> app;
    if (!QCoreApplication::instance()) {
        app = std::make_unique<QCoreApplication>(argc, argv);
    }

    const bool wasSet = qEnvironmentVariableIsSet(krema::GcTimeLimitVariable);
    const QByteArray before = qgetenv(krema::GcTimeLimitVariable);
    const auto restore = qScopeGuard([&] {
        krema::wholeGcNeeded = false;
        wasSet ? qputenv(krema::GcTimeLimitVariable, before) : qunsetenv(krema::GcTimeLimitVariable);
    });
    qunsetenv(krema::GcTimeLimitVariable);

    SECTION("An affected Qt")
    {
        krema::prepareWholeGc(brokenQt);
        // What launched apps inherit, and what Qt takes for "not set".
        CHECK(qgetenv(krema::GcTimeLimitVariable).isEmpty());
        QQmlEngine other;
        CHECK_FALSE(collectsInOneGo(&other));

        QQmlEngine *engine = krema::tasks::Backend::instance().engine();
        const auto cleanup = qScopeGuard([engine] {
            delete engine;
        });
        CHECK(collectsInOneGo(engine));
        CHECK(qgetenv(krema::GcTimeLimitVariable).isEmpty());
    }

    SECTION("A fixed Qt")
    {
        krema::prepareWholeGc(fixedQt);
        const krema::WholeGc wholeGc;
        CHECK_FALSE(qEnvironmentVariableIsSet(krema::GcTimeLimitVariable));
    }

    SECTION("A value set by the user")
    {
        qputenv(krema::GcTimeLimitVariable, "7");
        krema::prepareWholeGc(brokenQt);
        {
            const krema::WholeGc wholeGc;
            CHECK(qgetenv(krema::GcTimeLimitVariable) == "7");
        }
        CHECK(qgetenv(krema::GcTimeLimitVariable) == "7");
    }
}

TEST_CASE("Every QML engine of Krema is created under WholeGc", "[whole-gc]")
{
    // A view that is given an engine makes none.
    static const QRegularExpression makesEngine(
        QStringLiteral(R"(new QQml(Application)?Engine\b|<QQml(Application)?Engine>\(|\bQQuick(View|Widget)>?\((?!.*engine\(\)))"));
    int engines = 0;
    QDirIterator files(QStringLiteral(KREMA_SOURCE_DIR "/src"), {QStringLiteral("*.cpp"), QStringLiteral("*.h")}, QDir::Files, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        QFile file(files.next());
        REQUIRE(file.open(QIODevice::ReadOnly));
        QString previous;
        for (int number = 1; !file.atEnd(); ++number) {
            const QString line = QString::fromUtf8(file.readLine());
            if (line.contains(makesEngine)) {
                ++engines;
                INFO(file.fileName().toStdString() << ':' << number << " needs a WholeGc on the line before (utils/wholegc.h)");
                CHECK(QString(previous + line).contains(QLatin1String("WholeGc")));
            }
            previous = line;
        }
    }
    CHECK(engines >= 3);
}
