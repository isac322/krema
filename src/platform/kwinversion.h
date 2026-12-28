// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QObject>
#include <QVersionNumber>

namespace krema
{

/// Version of the running KWin, for features that need a certain one.
class KWinVersion : public QObject
{
    Q_OBJECT

public:
    /// Asks KWin on first use, and again when KWin restarts.
    static KWinVersion *instance();

    /// Null until KWin has answered, and if it does not tell.
    [[nodiscard]] QVersionNumber version() const;

    /// Whether the answer of KWin is still to come.
    [[nodiscard]] bool isPending() const;

    /// From the text that KWin gives as its support information.
    [[nodiscard]] static QVersionNumber parse(const QString &supportInformation);

Q_SIGNALS:
    /// KWin has answered, or failed to. Also when the version is the same.
    void answered();
    /// KWin ended.
    void lost();

private:
    explicit KWinVersion(QObject *parent);
    void ask();

    QVersionNumber m_version;
    bool m_pending = false;
};

} // namespace krema
