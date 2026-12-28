// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>

#include <memory>
#include <vector>

class QTemporaryFile;

namespace krema
{

/**
 * A script that Krema runs inside KWin (org.kde.kwin.Scripting).
 *
 * KWin numbers a script by how many are loaded and exports it on D-Bus under
 * that number. After another script was unloaded, the number can belong to a
 * script that is still there: then KWin exports nothing for the new one, and
 * run() succeeds on the other. So every script reports that it has started.
 * KWin sends that report before it answers run(); an answer without it means
 * that the number was taken. The script is then loaded once more, which gives
 * it the following number, and the ones that did not start are unloaded.
 */
class KWinScript : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "com.bhyoo.krema.KWinScript")

public:
    /// @p name starts the names of the script's file and plugin.
    explicit KWinScript(const QString &name, QObject *parent = nullptr);
    ~KWinScript() override;

    /// Runs @p source in the KWin at the bus name @p kwin, instead of what was
    /// loaded before. The variable `pluginName` holds the name to unload it by.
    void load(const QString &kwin, const QString &source);
    /// @p mode QDBus::Block waits briefly, so that the script does not outlive
    /// a Krema that quits.
    void unload(QDBus::CallMode mode = QDBus::NoBlock);
    /// From load() until unload() or failed().
    [[nodiscard]] bool isLoaded() const;

public Q_SLOTS:
    /// Called by the script over D-Bus.
    Q_SCRIPTABLE void notifyStarted(const QString &pluginName);

Q_SIGNALS:
    /// The script does not run; can be emitted from within load().
    void failed(const QString &reason);

private:
    struct Copy {
        QString pluginName;
        std::unique_ptr<QTemporaryFile> file;
    };

    void loadCopy();
    void runCopy(int number);
    /// True until the script has started or was unloaded.
    [[nodiscard]] bool isPending(const QString &pluginName) const;
    void fail(const QString &reason);
    void unloadCopy(const Copy &copy, QDBus::CallMode mode);

    QString m_name;
    QString m_objectPath;
    bool m_registered = false;
    QString m_kwin;
    QString m_source;
    std::vector<Copy> m_copies; // in KWin; only one once the script has started
    bool m_started = false;
    size_t m_otherScripts = 0; // loaded in KWin before the first copy
};

} // namespace krema
