// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QByteArray>
#include <QVersionNumber>

namespace krema
{

inline constexpr const char *GcTimeLimitVariable = "QV4_GC_TIMELIMIT";
inline bool wholeGcNeeded = false;

/// Before Qt 6.10.3 an incremental garbage collection that loses the CPU for
/// 5 ms before its first step counts as running, but has no mark stack. The
/// next QML file to load then crashes (qtdeclarative 0ac8dd6e1a). There,
/// WholeGc makes the engines collect in one go instead.
///
/// Call this at the start of main(), before any thread exists: other libraries
/// call getenv() without a lock, and adding or removing a variable moves the
/// environment under them. So the variable is added here, empty, which Qt
/// reads as not set, and stays. Launched apps inherit it like that. Both
/// values are set once, because glibc keeps their strings: WholeGc then only
/// swaps a pointer. A value set by the user is left alone.
inline void prepareWholeGc(const QVersionNumber &qt = QVersionNumber::fromString(QLatin1StringView(qVersion())))
{
    wholeGcNeeded = qt < QVersionNumber(6, 10, 3) && !qEnvironmentVariableIsSet(GcTimeLimitVariable);
    if (wholeGcNeeded) {
        qputenv(GcTimeLimitVariable, "0");
        qputenv(GcTimeLimitVariable, "");
    }
}

/// Have one alive wherever a QML engine is created, also inside a QQuickView: the
/// engine reads the variable only then.
class WholeGc
{
public:
    WholeGc()
    {
        if (wholeGcNeeded) {
            qputenv(GcTimeLimitVariable, "0");
        }
    }
    ~WholeGc()
    {
        if (wholeGcNeeded) {
            qputenv(GcTimeLimitVariable, "");
        }
    }
    Q_DISABLE_COPY_MOVE(WholeGc)
};

} // namespace krema
