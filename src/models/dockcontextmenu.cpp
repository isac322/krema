// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockcontextmenu.h"

#include "desktopactions.h"
#include "dockactions.h"
#include "dockmodel.h"
#include "notificationtracker.h"

#include <KIO/Global>
#include <KIO/OpenUrlJob>
#include <KLocalizedString>
#include <KService>

#ifdef KREMA_HAVE_ACTIVITIES_STATS
#include <PlasmaActivities/Stats/Cleaning>
#include <PlasmaActivities/Stats/Query>
#include <PlasmaActivities/Stats/ResultSet>
#include <PlasmaActivities/Stats/Terms>
#endif

#include <QApplication>
#include <QCursor>
#include <QFileInfo>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>

namespace krema
{

namespace
{

QString escapeMnemonics(QString text)
{
    text.replace(QLatin1Char('&'), QLatin1String("&&"));
    return text;
}

QString elideMenuText(const QString &text, int maxChars = 56)
{
    if (text.size() <= maxChars) {
        return text;
    }
    return text.left(maxChars - 1) + QChar(0x2026);
}

QString desktopStorageId(const QModelIndex &idx, const QString &fallbackAppId)
{
    const QUrl url = idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    if (url.scheme() == QLatin1String("applications")) {
        QString id = url.path();
        if (id.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
            id.chop(8);
        }
        if (!id.isEmpty()) {
            return id;
        }
    } else if (url.isLocalFile() && url.path().endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
        return QFileInfo(url.toLocalFile()).completeBaseName();
    }
    QString id = fallbackAppId;
    if (id.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
        id.chop(8);
    }
    return id;
}

struct AudioStreamState {
    QList<int> sinkInputIds;
    bool allMuted = false;
};

/// The app's audio streams in `pactl --format=json list sink-inputs` output.
AudioStreamState parseAudioStreams(const QByteArray &json, const QSet<qint64> &pids, const QString &appId, const QString &appName)
{
    AudioStreamState state;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isArray()) {
        return state;
    }

    const QString lowerAppId = appId.toLower();
    const QString lowerAppName = appName.toLower();
    bool anyUnmuted = false;
    for (const QJsonValue &val : doc.array()) {
        const QJsonObject obj = val.toObject();
        const int id = obj.value(QStringLiteral("index")).toInt(-1);
        if (id < 0) {
            continue;
        }
        const QJsonObject props = obj.value(QStringLiteral("properties")).toObject();
        const qint64 streamPid = props.value(QStringLiteral("application.process.id")).toString().toLongLong();
        const QString streamBinary = props.value(QStringLiteral("application.process.binary")).toString().toLower();
        const QString streamAppId = props.value(QStringLiteral("application.id")).toString().toLower();
        const QString streamName = props.value(QStringLiteral("application.name")).toString().toLower();

        bool matches = streamPid > 0 && pids.contains(streamPid);
        if (!matches && !lowerAppId.isEmpty()) {
            matches = (streamAppId == lowerAppId || streamBinary == lowerAppId || lowerAppId.endsWith(QLatin1Char('.') + streamBinary));
        }
        if (!matches && !lowerAppName.isEmpty()) {
            matches = (!streamName.isEmpty() && (streamName == lowerAppName || lowerAppName.contains(streamName)));
        }
        if (matches) {
            state.sinkInputIds.append(id);
            if (!obj.value(QStringLiteral("mute")).toBool(false)) {
                anyUnmuted = true;
            }
        }
    }
    state.allMuted = !state.sinkInputIds.isEmpty() && !anyUnmuted;
    return state;
}

} // namespace

DockContextMenu::DockContextMenu(DockModel *model, DockActions *actions, NotificationTracker *tracker, QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_actions(actions)
    , m_tracker(tracker)
{
}

void DockContextMenu::showForTask(int index)
{
    const auto tasksModel = m_model->tasks();
    const QModelIndex idx = tasksModel.index(index, 0);
    if (!idx.isValid()) {
        return;
    }

    const auto &roles = tasks::roles();
    const QPersistentModelIndex persistentIdx(idx);
    const bool isWindow = idx.data(roles.IsWindow).toBool();
    const bool isGroupParent = idx.data(roles.IsGroupParent).toBool();
    const QString name = idx.data(Qt::DisplayRole).toString();
    const QString appId = m_model->appId(index);
    const bool pinned = m_model->isPinned(index);

    auto *menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);

    // App name header (disabled, bold)
    QAction *header = menu->addAction(escapeMnemonics(name));
    header->setEnabled(false);
    QFont boldFont = header->font();
    boldFont.setBold(true);
    header->setFont(boldFont);

#ifdef KREMA_HAVE_ACTIVITIES_STATS
    // Recent Files (matching Plasma's Icons-Only Task Manager)
    const QString storageId = desktopStorageId(idx, appId);
    if (!storageId.isEmpty()) {
        namespace Stats = KActivities::Stats;
        namespace Terms = KActivities::Stats::Terms;
        const Stats::Query query = Stats::Query(Terms::UsedResources) | Terms::Agent(storageId) | Terms::Type::any() | Terms::Activity::current()
            | Terms::RecentlyUsedFirst | Terms::Limit(5);
        Stats::ResultSet results(query);
        QList<QPair<QString, QUrl>> recentEntries;
        for (const Stats::ResultSet::Result &res : results) {
            const QUrl url = res.url().isValid() ? res.url() : QUrl::fromUserInput(res.resource());
            if (!url.isValid() || url.isEmpty()) {
                continue;
            }
            const QString label = !res.title().isEmpty() ? res.title() : (url.isLocalFile() ? QFileInfo(url.toLocalFile()).fileName() : url.toString());
            recentEntries.append({label, url});
            if (recentEntries.size() >= 5) {
                break;
            }
        }
        if (!recentEntries.isEmpty()) {
            menu->addSection(i18nc("@title:menu", "Recent Files"));
            for (const auto &[label, url] : std::as_const(recentEntries)) {
                const QString iconName = url.isLocalFile() ? KIO::iconNameForUrl(url) : QStringLiteral("globe");
                menu->addAction(QIcon::fromTheme(iconName), escapeMnemonics(elideMenuText(label)), this, [url]() {
                    auto *job = new KIO::OpenUrlJob(url);
                    job->start();
                });
            }
            menu->addAction(QIcon::fromTheme(QStringLiteral("edit-clear-history")), i18nc("@action:inmenu", "Forget Recent Files"), this, [storageId]() {
                namespace Stats = KActivities::Stats;
                namespace Terms = KActivities::Stats::Terms;
                Stats::forgetResources(Stats::Query(Terms::UsedResources) | Terms::Agent(storageId) | Terms::Type::any() | Terms::Activity::current());
            });
        }
    }
#endif

    // Actions section: desktop entry actions + Mute + Pin + More
    menu->addSection(i18nc("@title:menu", "Actions"));

    const QList<KServiceAction> appActions = desktopActions(idx.data(roles.LauncherUrlWithoutIcon).toUrl());
    if (!appActions.isEmpty()) {
        for (const KServiceAction &action : appActions) {
            if (action.isSeparator()) {
                menu->addSeparator();
                continue;
            }
            menu->addAction(QIcon::fromTheme(action.icon()), escapeMnemonics(action.text()), this, [action]() {
                launchDesktopAction(action);
            });
        }
    }

    // Mute toggle for running apps with active audio streams
    if (isWindow) {
        QSet<qint64> pids;
        if (roles.AppPid >= 0) {
            const qint64 pid = idx.data(roles.AppPid).toLongLong();
            if (pid > 0) {
                pids.insert(pid);
            }
            if (isGroupParent) {
                const int children = tasksModel.rowCount(idx);
                for (int c = 0; c < children; ++c) {
                    const qint64 cpid = tasksModel.makeModelIndex(index, c).data(roles.AppPid).toLongLong();
                    if (cpid > 0) {
                        pids.insert(cpid);
                    }
                }
            }
        }
        const QString appName = roles.AppName >= 0 ? idx.data(roles.AppName).toString() : name;
        // The app's audio streams are listed asynchronously so the menu opens
        // at once: the Mute entry appears when pactl answers and the app has
        // any (it stays hidden otherwise).
        const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
        if (!pactl.isEmpty() && (!pids.isEmpty() || !appId.isEmpty() || !appName.isEmpty())) {
            QAction *muteAction = menu->addAction(QIcon::fromTheme(QStringLiteral("audio-volume-high")), i18nc("@action:inmenu", "Mute"));
            muteAction->setCheckable(true);
            muteAction->setVisible(false);
            auto *proc = new QProcess(menu);
            connect(proc, &QProcess::finished, muteAction, [proc, muteAction, pids, appId, appName, pactl](int exitCode, QProcess::ExitStatus status) {
                proc->deleteLater();
                if (status != QProcess::NormalExit || exitCode != 0) {
                    return;
                }
                const AudioStreamState audio = parseAudioStreams(proc->readAllStandardOutput(), pids, appId, appName);
                if (audio.sinkInputIds.isEmpty()) {
                    return;
                }
                muteAction->setIcon(QIcon::fromTheme(audio.allMuted ? QStringLiteral("audio-volume-muted") : QStringLiteral("audio-volume-high")));
                muteAction->setChecked(audio.allMuted);
                const QList<int> streamIds = audio.sinkInputIds;
                QObject::connect(muteAction, &QAction::toggled, muteAction, [streamIds, pactl](bool muted) {
                    const QString value = muted ? QStringLiteral("1") : QStringLiteral("0");
                    for (const int id : streamIds) {
                        QProcess::startDetached(pactl, {QStringLiteral("set-sink-input-mute"), QString::number(id), value});
                    }
                });
                muteAction->setVisible(true);
            });
            proc->start(pactl, {QStringLiteral("--format=json"), QStringLiteral("list"), QStringLiteral("sink-inputs")});
        }
    }

    if (!appActions.isEmpty()) {
        menu->addSeparator();
    }

    // Pin / Unpin
    if (pinned) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-unpin")), i18nc("@action:inmenu", "Unpin from Dock"), this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_actions->togglePinned(persistentIdx.row());
            }
        });
    } else {
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-pin")), i18nc("@action:inmenu", "Pin to Dock"), this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_actions->togglePinned(persistentIdx.row());
            }
        });
    }

    // New Instance
    const bool canLaunchNew = roles.CanLaunchNewInstance < 0 || idx.data(roles.CanLaunchNewInstance).toBool() || !isWindow;
    if (canLaunchNew) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:inmenu", "New Instance"), this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_actions->newInstance(persistentIdx.row());
            }
        });
    }

    // More > submenu (window management options matching Plasma Task Manager)
    if (isWindow) {
        QMenu *moreMenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("overflow-menu")), i18nc("@title:menu", "More"));

        // Move to Desktop / Move to Current Desktop
        const bool vdChangeable = roles.IsVirtualDesktopsChangeable >= 0 && idx.data(roles.IsVirtualDesktopsChangeable).toBool();
        if (vdChangeable && m_model->virtualDesktopInfo()) {
            QObject *vdInfo = m_model->virtualDesktopInfo();
            const QVariantList desktopIds = vdInfo->property("desktopIds").toList();
            const QStringList desktopNames = vdInfo->property("desktopNames").toStringList();
            const QVariant currentDesktop = vdInfo->property("currentDesktop");
            const QVariantList taskDesktops = roles.VirtualDesktops >= 0 ? idx.data(roles.VirtualDesktops).toList() : QVariantList{};
            const bool onAllDesktops = roles.IsOnAllVirtualDesktops >= 0 && idx.data(roles.IsOnAllVirtualDesktops).toBool();

            if (desktopIds.size() > 1) {
                QMenu *desktopMenu = moreMenu->addMenu(QIcon::fromTheme(QStringLiteral("virtual-desktops")), i18nc("@title:menu", "Move to Desktop"));

                QAction *allAction = desktopMenu->addAction(i18nc("@action:inmenu", "All Desktops"));
                allAction->setCheckable(true);
                allAction->setChecked(onAllDesktops);
                connect(allAction, &QAction::triggered, this, [this, persistentIdx]() {
                    if (persistentIdx.isValid()) {
                        m_model->tasks().requestVirtualDesktops(persistentIdx, {});
                    }
                });

                desktopMenu->addSeparator();

                for (int d = 0; d < desktopIds.size(); ++d) {
                    const QVariant desktopId = desktopIds.at(d);
                    const QString desktopLabel =
                        d < desktopNames.size() && !desktopNames.at(d).isEmpty() ? desktopNames.at(d) : i18nc("@action:inmenu", "Desktop %1", d + 1);
                    QAction *dAction = desktopMenu->addAction(escapeMnemonics(desktopLabel));
                    dAction->setCheckable(true);
                    const bool onThis = !onAllDesktops && taskDesktops.contains(desktopId);
                    dAction->setChecked(onThis);
                    connect(dAction, &QAction::triggered, this, [this, persistentIdx, desktopId]() {
                        if (persistentIdx.isValid()) {
                            m_model->tasks().requestVirtualDesktops(persistentIdx, {desktopId});
                        }
                    });
                }

                desktopMenu->addSeparator();
                desktopMenu->addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18nc("@action:inmenu", "New Desktop"), this, [this, persistentIdx]() {
                    if (persistentIdx.isValid()) {
                        m_model->tasks().requestNewVirtualDesktop(persistentIdx);
                    }
                });
            }

            if (currentDesktop.isValid() && !onAllDesktops && !taskDesktops.contains(currentDesktop)) {
                moreMenu->addAction(QIcon::fromTheme(QStringLiteral("go-jump")),
                                    i18nc("@action:inmenu", "Move to Current Desktop"),
                                    this,
                                    [this, persistentIdx, currentDesktop]() {
                                        if (persistentIdx.isValid()) {
                                            m_model->tasks().requestVirtualDesktops(persistentIdx, {currentDesktop});
                                        }
                                    });
            }
        }

        // Move to Activity
        if (m_model->activityInfo()) {
            QObject *actInfo = m_model->activityInfo();
            const int numActivities = actInfo->property("numberOfRunningActivities").toInt();
            if (numActivities > 1) {
                QStringList runningActivities;
                QMetaObject::invokeMethod(actInfo, "runningActivities", Q_RETURN_ARG(QStringList, runningActivities));
                if (runningActivities.size() > 1) {
                    const QStringList taskActivities = roles.Activities >= 0 ? idx.data(roles.Activities).toStringList() : QStringList{};
                    QMenu *actMenu = moreMenu->addMenu(QIcon::fromTheme(QStringLiteral("activities")), i18nc("@title:menu", "Show in Activities"));

                    QAction *allActs = actMenu->addAction(i18nc("@action:inmenu", "All Activities"));
                    allActs->setCheckable(true);
                    allActs->setChecked(taskActivities.isEmpty());
                    connect(allActs, &QAction::triggered, this, [this, persistentIdx]() {
                        if (persistentIdx.isValid()) {
                            m_model->tasks().requestActivities(persistentIdx, {});
                        }
                    });

                    actMenu->addSeparator();
                    for (const QString &actId : std::as_const(runningActivities)) {
                        QString actName;
                        QMetaObject::invokeMethod(actInfo, "activityName", Q_RETURN_ARG(QString, actName), Q_ARG(QString, actId));
                        if (actName.isEmpty()) {
                            actName = actId;
                        }
                        QAction *aAction = actMenu->addAction(escapeMnemonics(actName));
                        aAction->setCheckable(true);
                        aAction->setChecked(taskActivities.contains(actId));
                        connect(aAction, &QAction::triggered, this, [this, persistentIdx, actId]() {
                            if (persistentIdx.isValid()) {
                                m_model->tasks().requestActivities(persistentIdx, {actId});
                            }
                        });
                    }
                }
            }
        }

        if (!moreMenu->isEmpty()) {
            moreMenu->addSeparator();
        }

        // Window state actions
        QAction *maxAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("window-maximize")), i18nc("@action:inmenu", "Maximize"));
        maxAction->setCheckable(true);
        maxAction->setChecked(roles.IsMaximized >= 0 && idx.data(roles.IsMaximized).toBool());
        maxAction->setEnabled(roles.IsMaximizable < 0 || idx.data(roles.IsMaximizable).toBool());
        connect(maxAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestToggleMaximized(persistentIdx);
            }
        });

        QAction *minAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("window-minimize")), i18nc("@action:inmenu", "Minimize"));
        minAction->setCheckable(true);
        minAction->setChecked(roles.IsMinimized >= 0 && idx.data(roles.IsMinimized).toBool());
        minAction->setEnabled(roles.IsMinimizable < 0 || idx.data(roles.IsMinimizable).toBool());
        connect(minAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestToggleMinimized(persistentIdx);
            }
        });

        QAction *fsAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("view-fullscreen")), i18nc("@action:inmenu", "Fullscreen"));
        fsAction->setCheckable(true);
        fsAction->setChecked(roles.IsFullScreen >= 0 && idx.data(roles.IsFullScreen).toBool());
        fsAction->setEnabled(roles.IsFullScreenable < 0 || idx.data(roles.IsFullScreenable).toBool());
        connect(fsAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestToggleFullScreen(persistentIdx);
            }
        });

        QAction *aboveAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("window-keep-above")), i18nc("@action:inmenu", "Keep Above Others"));
        aboveAction->setCheckable(true);
        aboveAction->setChecked(roles.IsKeepAbove >= 0 && idx.data(roles.IsKeepAbove).toBool());
        connect(aboveAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestToggleKeepAbove(persistentIdx);
            }
        });

        QAction *belowAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("window-keep-below")), i18nc("@action:inmenu", "Keep Below Others"));
        belowAction->setCheckable(true);
        belowAction->setChecked(roles.IsKeepBelow >= 0 && idx.data(roles.IsKeepBelow).toBool());
        connect(belowAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestToggleKeepBelow(persistentIdx);
            }
        });

        moreMenu->addSeparator();

        QAction *moveAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("transform-move")), i18nc("@action:inmenu", "Move"));
        moveAction->setEnabled(roles.IsMovable < 0 || idx.data(roles.IsMovable).toBool());
        connect(moveAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestMove(persistentIdx);
            }
        });

        QAction *resizeAction = moreMenu->addAction(QIcon::fromTheme(QStringLiteral("transform-scale")), i18nc("@action:inmenu", "Resize"));
        resizeAction->setEnabled(roles.IsResizable < 0 || idx.data(roles.IsResizable).toBool());
        connect(resizeAction, &QAction::triggered, this, [this, persistentIdx]() {
            if (persistentIdx.isValid()) {
                m_model->tasks().requestResize(persistentIdx);
            }
        });

        if (roles.IsGroupable >= 0) {
            // A checkbox, as in Plasma's task manager: unchecking adds the app
            // to the grouping blacklist, checking it again removes it.
            moreMenu->addSeparator();
            QAction *groupAction = moreMenu->addAction(i18nc("@action:inmenu", "Allow this program to be grouped"), this, [this, persistentIdx]() {
                if (persistentIdx.isValid()) {
                    m_model->tasks().requestToggleGrouping(persistentIdx);
                }
            });
            groupAction->setCheckable(true);
            groupAction->setChecked(idx.data(roles.IsGroupable).toBool());
        }
    }

    // Clear Notifications (only when badges are present)
    if (m_tracker != nullptr && !appId.isEmpty() && m_tracker->unreadCount(appId) > 0) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("edit-clear-history")), i18nc("@action:inmenu", "Clear Notifications"), this, [this, appId]() {
            m_tracker->clearUnreadNotifications(appId);
        });
    }

    // Configure Krema...
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18nc("@action:inmenu", "Configure Krema..."), this, [this]() {
        Q_EMIT settingsRequested();
    });

    // Close (only for running windows)
    if (isWindow) {
        menu->addSeparator();
        QAction *closeAction =
            menu->addAction(QIcon::fromTheme(QStringLiteral("window-close")), i18nc("@action:inmenu", "Close"), this, [this, persistentIdx]() {
                if (persistentIdx.isValid()) {
                    m_actions->closeTask(persistentIdx.row());
                }
            });
        closeAction->setEnabled(roles.IsClosable < 0 || idx.data(roles.IsClosable).toBool());
    }

    popup(menu);
}

void DockContextMenu::showForDock()
{
    auto *menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18nc("@action:inmenu", "Settings..."), this, [this]() {
        Q_EMIT settingsRequested();
    });

    // Standard KDE actions
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("help-about")), i18nc("@action:inmenu", "About Krema"), this, [this]() {
        Q_EMIT aboutRequested();
    });
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), i18nc("@action:inmenu", "Quit Krema"), qApp, &QApplication::quit);
    popup(menu);
}

namespace
{
void addEntries(QMenu *menu, const QVariantList &entries, const QPointer<QObject> &target, int row)
{
    for (const QVariant &value : entries) {
        const QVariantMap entry = value.toMap();
        if (entry.value(QStringLiteral("separator")).toBool()) {
            menu->addSeparator();
            continue;
        }
        if (entry.contains(QStringLiteral("header"))) {
            QAction *header = menu->addAction(entry.value(QStringLiteral("header")).toString());
            header->setEnabled(false);
            QFont boldFont = header->font();
            boldFont.setBold(true);
            header->setFont(boldFont);
            menu->addSeparator();
            continue;
        }
        QString text = entry.value(QStringLiteral("text")).toString();
        text.replace(QLatin1Char('&'), QLatin1String("&&"));
        if (entry.contains(QStringLiteral("label"))) {
            // A section caption, like the macOS Dock's grey "Sort by".
            QString label = entry.value(QStringLiteral("label")).toString();
            label.replace(QLatin1Char('&'), QLatin1String("&&"));
            menu->addSection(label);
            continue;
        }
        if (entry.contains(QStringLiteral("submenu"))) {
            QMenu *submenu = menu->addMenu(QIcon::fromTheme(entry.value(QStringLiteral("icon")).toString()), text);
            addEntries(submenu, entry.value(QStringLiteral("submenu")).toList(), target, row);
            continue;
        }
        const QString id = entry.value(QStringLiteral("id")).toString();
        QAction *action = menu->addAction(QIcon::fromTheme(entry.value(QStringLiteral("icon")).toString()), text);
        action->setEnabled(entry.value(QStringLiteral("enabled"), true).toBool());
        if (entry.contains(QStringLiteral("checked"))) {
            action->setCheckable(true);
            action->setChecked(entry.value(QStringLiteral("checked")).toBool());
        }
        QObject::connect(action, &QAction::triggered, menu, [target, row, id]() {
            if (target) {
                QMetaObject::invokeMethod(target, "triggerMenuEntry", Q_ARG(int, row), Q_ARG(QString, id));
            }
        });
    }
}
} // namespace

void DockContextMenu::showEntries(const QVariantList &entries, QObject *target, int row)
{
    if (entries.isEmpty() || !target) {
        return;
    }
    auto *menu = new QMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    addEntries(menu, entries, QPointer<QObject>(target), row);
    popup(menu);
}

void DockContextMenu::popup(QMenu *menu)
{
    // Open before popup(): the popup grab makes QtWayland send the dock a
    // synthetic leave, which QML must already see as part of the menu hold.
    // Also drives the interaction lock (dock stays visible while menu is open).
    setOpen(true);
    connect(menu, &QMenu::aboutToHide, this, [this]() {
        setOpen(false);
    });

    menu->popup(QCursor::pos());
}

bool DockContextMenu::isOpen() const
{
    return m_open;
}

void DockContextMenu::setOpen(bool open)
{
    if (m_open == open) {
        return;
    }
    m_open = open;
    Q_EMIT openChanged();
}

} // namespace krema
