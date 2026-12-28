// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "krema.h"
#include "shell/settingshistory.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>

#include <chrono>
#include <memory>

using namespace std::chrono_literals;

namespace
{

// The history's timer needs an event dispatcher.
std::unique_ptr<QCoreApplication> createCoreApplicationIfNeeded()
{
    if (QCoreApplication::instance()) {
        return nullptr;
    }

    static int argc = 1;
    static char name[] = "krema-settings-history-test";
    static char *argv[] = {name, nullptr};
    return std::make_unique<QCoreApplication>(argc, argv);
}

class ScopedConfigHome
{
public:
    ScopedConfigHome()
        : m_previous(qgetenv("XDG_CONFIG_HOME"))
        , m_hadPrevious(qEnvironmentVariableIsSet("XDG_CONFIG_HOME"))
    {
        qputenv("XDG_CONFIG_HOME", m_dir.path().toLocal8Bit());
    }
    ~ScopedConfigHome()
    {
        if (m_hadPrevious) {
            qputenv("XDG_CONFIG_HOME", m_previous);
        } else {
            qunsetenv("XDG_CONFIG_HOME");
        }
    }
    ScopedConfigHome(const ScopedConfigHome &) = delete;
    ScopedConfigHome &operator=(const ScopedConfigHome &) = delete;

private:
    QTemporaryDir m_dir;
    QByteArray m_previous;
    bool m_hadPrevious;
};

struct Fixture {
    std::unique_ptr<QCoreApplication> application = createCoreApplicationIfNeeded();
    ScopedConfigHome home;
    KremaSettings settings;
    krema::SettingsHistory history{&settings};

    Fixture()
    {
        history.start();
    }
};

// Let the history close the current step.
void pauseEditing()
{
    QEventLoop loop;
    QTimer::singleShot(900ms, &loop, &QEventLoop::quit);
    loop.exec();
}

} // namespace

TEST_CASE("A drag is one undo step and separate edits are separate steps", "[settings][history]")
{
    Fixture f;
    CHECK(f.history.undoKeys().isEmpty());

    for (int size = 49; size <= 80; ++size) {
        f.settings.setIconSize(size);
    }
    // Undoable at once, not only after the step is closed.
    CHECK(f.history.undoKeys() == QStringList{QStringLiteral("IconSize")});
    pauseEditing();
    f.settings.setMaxZoomFactor(1.9);

    f.history.undo();
    CHECK(f.settings.maxZoomFactor() == 1.6);
    CHECK(f.settings.iconSize() == 80);
    CHECK(f.history.undoKeys() == QStringList{QStringLiteral("IconSize")});
    CHECK(f.history.redoKeys() == QStringList{QStringLiteral("MaxZoomFactor")});

    f.history.undo();
    CHECK(f.settings.iconSize() == 48);
    CHECK(f.history.undoKeys().isEmpty());

    f.history.redo();
    f.history.redo();
    CHECK(f.settings.iconSize() == 80);
    CHECK(f.settings.maxZoomFactor() == 1.9);
    CHECK(f.history.redoKeys().isEmpty());
}

TEST_CASE("Undo writes through the notifying setters without recording itself", "[settings][history]")
{
    Fixture f;
    int notified = 0;
    QObject::connect(&f.settings, &KremaSettings::EdgeChanged, &f.history, [&notified] {
        ++notified;
    });

    f.settings.setEdge(2);
    f.history.undo();
    CHECK(f.settings.edge() == 1);
    CHECK(notified == 2);
    pauseEditing();
    CHECK(f.history.undoKeys().isEmpty());
    CHECK(f.history.redoKeys() == QStringList{QStringLiteral("Edge")});
}

TEST_CASE("Dragging back to the start leaves no undo step", "[settings][history]")
{
    Fixture f;
    f.settings.setIconSize(60);
    f.settings.setIconSize(48);
    CHECK(f.history.undoKeys().isEmpty());
}

TEST_CASE("A new change clears redo", "[settings][history]")
{
    Fixture f;
    f.settings.setIconSize(60);
    f.history.undo();
    REQUIRE_FALSE(f.history.redoKeys().isEmpty());

    f.settings.setIconSpacing(10);
    CHECK(f.history.redoKeys().isEmpty());
    f.history.redo();
    CHECK(f.settings.iconSize() == 48);
    CHECK(f.settings.iconSpacing() == 10);
}

TEST_CASE("Dragging back to the start keeps redo", "[settings][history]")
{
    Fixture f;
    f.settings.setIconSize(60);
    f.history.undo();

    f.settings.setIconSpacing(10);
    CHECK(f.history.redoKeys().isEmpty());
    f.settings.setIconSpacing(4);
    CHECK(f.history.redoKeys() == QStringList{QStringLiteral("IconSize")});
    pauseEditing();

    f.history.redo();
    CHECK(f.settings.iconSize() == 60);
}

TEST_CASE("Restoring defaults is one undoable step of its own", "[settings][history]")
{
    Fixture f;
    const QStringList keys{QStringLiteral("IconSize"), QStringLiteral("TintColor")};
    CHECK(f.history.isDefault(keys));

    f.settings.setIconSize(60);
    f.settings.setTintColor(QStringLiteral("#123456"));
    f.settings.setCornerRadius(3);
    CHECK_FALSE(f.history.isDefault(keys));
    // Reading defaults must not disturb the live value.
    CHECK(f.settings.iconSize() == 60);

    f.history.restoreDefaults(keys);
    CHECK(f.history.isDefault(keys));
    CHECK(f.settings.iconSize() == 48);
    CHECK(f.settings.tintColor() == QStringLiteral("#1e3a5f"));
    CHECK(f.settings.cornerRadius() == 3);

    f.history.undo();
    CHECK(f.settings.iconSize() == 60);
    CHECK(f.settings.tintColor() == QStringLiteral("#123456"));
    f.history.undo();
    CHECK(f.settings.iconSize() == 48);
    CHECK(f.settings.cornerRadius() == 12);
}

TEST_CASE("Apps pinned in Settings are undone, those pinned on the dock are not", "[settings][history]")
{
    Fixture f;
    const QStringList before = f.settings.pinnedLaunchers();
    const QStringList pinned{QStringLiteral("applications:org.example.app.desktop")};
    // One gesture can also move the Trash.
    f.settings.setPinnedLaunchers(pinned);
    f.settings.setTrashSlot(1);
    pauseEditing();
    CHECK(f.history.undoKeys().size() == 2);
    f.history.undo();
    CHECK(f.settings.pinnedLaunchers() == before);
    CHECK(f.settings.trashSlot() == -1);
    f.history.redo();
    CHECK(f.settings.pinnedLaunchers() == pinned);

    f.history.adopt(QStringLiteral("PinnedLaunchers"), QStringList{});
    CHECK(f.history.undoKeys() == QStringList{QStringLiteral("TrashSlot")});
    f.history.undo();
    CHECK(f.settings.pinnedLaunchers().isEmpty());
}

TEST_CASE("A value outside the settings has undo steps of its own", "[settings][history]")
{
    Fixture f;
    int size = 40;
    const auto write = [&size](const QVariant &value) {
        size = value.toInt();
    };
    f.settings.setCornerRadius(20); // still pending
    size = 70;
    f.history.record(QStringLiteral("IconSize"), 40, 70, write);
    CHECK(f.history.undoKeys() == QStringList{QStringLiteral("IconSize")});

    f.history.undo();
    CHECK(size == 40);
    CHECK(f.settings.cornerRadius() == 20);
    f.history.redo();
    CHECK(size == 70);

    f.history.undo();
    f.history.undo();
    CHECK(f.settings.cornerRadius() == 12);
    CHECK(f.history.undoKeys().isEmpty());
}

TEST_CASE("Closing the settings window forgets the history", "[settings][history]")
{
    Fixture f;
    f.settings.setIconSize(60);
    f.history.stop();
    CHECK(f.history.undoKeys().isEmpty());
    f.settings.setIconSize(70);
    f.history.undo();
    CHECK(f.settings.iconSize() == 70);

    // A reopened window starts from the current values.
    f.history.start();
    f.settings.setIconSize(80);
    f.history.undo();
    CHECK(f.settings.iconSize() == 70);
}

TEST_CASE("A change made on the dock is no undo step and leaves the others alone", "[settings][history]")
{
    Fixture f;
    f.settings.setIconSize(60);
    f.settings.setTrashSlot(1);
    pauseEditing();
    f.settings.setIconSize(70);
    f.history.adopt(QStringLiteral("TrashSlot"), 3);
    CHECK(f.settings.trashSlot() == 3);
    pauseEditing();
    CHECK(f.history.undoKeys() == QStringList{QStringLiteral("IconSize")});

    f.history.undo();
    CHECK(f.settings.iconSize() == 60);
    CHECK(f.settings.trashSlot() == 3);

    // A change in Settings goes back to the place the user last saw.
    f.settings.setTrashSlot(0);
    f.history.undo();
    CHECK(f.settings.trashSlot() == 3);
}

TEST_CASE("A change made on the dock supersedes the steps of that setting only", "[settings][history]")
{
    Fixture f;
    f.settings.setTrashSlot(1);
    pauseEditing();
    f.settings.setIconSize(60);
    f.settings.setTrashSlot(2);
    pauseEditing();
    f.settings.setTrashSlot(4);
    pauseEditing();
    f.history.undo();
    REQUIRE(f.history.redoKeys() == QStringList{QStringLiteral("TrashSlot")});

    // Also when the place among running apps changed, but not the slot.
    f.history.adopt(QStringLiteral("TrashSlot"), 2);
    CHECK(f.history.redoKeys().isEmpty());
    CHECK(f.history.undoKeys() == QStringList{QStringLiteral("IconSize")});

    f.history.undo();
    CHECK(f.settings.iconSize() == 48);
    CHECK(f.settings.trashSlot() == 2);
    CHECK(f.history.undoKeys().isEmpty());

    f.history.redo();
    CHECK(f.settings.iconSize() == 60);
    CHECK(f.settings.trashSlot() == 2);
}
