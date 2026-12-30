// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "dockmodel.h"

#include "backgroundapps.h"
#include "dockitemsmodel.h"
#include "recentapps.h"
#include "shell/outputordermonitor.h"
#include "taskiconprovider.h"
#include "trashmanager.h"

#include <QAbstractItemModel>
#include <algorithm>
#include <chrono>
#include <iterator>

#include <QCryptographicHash>
#include <QGuiApplication>
#include <QIcon>
#include <QLoggingCategory>
#include <QRect>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QScreen>
#include <QSet>
#include <QVariant>

#include <utility>

Q_LOGGING_CATEGORY(lcModel, "krema.model", QtInfoMsg)

namespace krema
{

namespace
{
// launcherList() serializes activity-scoped launchers as "[ids]\n<url>", so a
// string lookup misses them; launcherPosition() matches the URL itself.
bool isPinnedTask(const tasks::TasksModel &model, const QModelIndex &index)
{
    if (!index.isValid()) {
        return false;
    }
    const QUrl url = index.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    return url.isValid() && model.launcherPosition(url) != -1;
}

/// How long after its notification ended a starting application may show its
/// window in the same place. Later it is taken for another start.
constexpr std::chrono::seconds StartupGrace{10};

QStringList windowIdStrings(const QModelIndex &index)
{
    const QVariantList windowIds = index.data(tasks::roles().WinIdList).toList();
    QStringList ids;
    ids.reserve(windowIds.size());
    for (const QVariant &windowId : windowIds) {
        ids.append(windowId.toString());
    }
    return ids;
}

QString rawIconKey(const QModelIndex &index, const QString &appId, const QIcon &icon)
{
    // Window IDs are the stable task identity across row movement. Grouped
    // tasks may expose the same IDs in a different order, so canonicalize
    // them before hashing. Launchers use their URL; AppId is only the final
    // task/KService identity fallback and is never exposed in the key.
    QStringList identityParts;
    const QVariantList windowIds = index.data(tasks::roles().WinIdList).toList();
    identityParts.reserve(windowIds.size());
    for (const QVariant &windowId : windowIds) {
        identityParts.append(QString::fromLatin1(windowId.typeName()) + QLatin1Char('=') + windowId.toString());
    }
    std::sort(identityParts.begin(), identityParts.end());

    QByteArray identity;
    if (!identityParts.isEmpty()) {
        identity = identityParts.join(QLatin1Char('\x1f')).toUtf8();
    } else {
        const QUrl launcherUrl = index.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
        identity = launcherUrl.isValid() ? launcherUrl.toString().toUtf8() : appId.toUtf8();
    }

    QByteArray material = identity;
    material.append('\0');
    material.append(QByteArray::number(static_cast<qulonglong>(icon.cacheKey()), 16));
    const QByteArray digest = QCryptographicHash::hash(material, QCryptographicHash::Sha256).toHex();
    return QStringLiteral("raw:%1").arg(QString::fromLatin1(digest));
}
struct ChatTitleState {
    int unreadState = 0;
    int mentionCount = 0;
};

enum class ChatTitleAdapter {
    None,
    Discord,
    WebCord,
    Telegram,
    Element,
};

ChatTitleAdapter chatTitleAdapterForAppId(const QString &rawAppId)
{
    QString appId = rawAppId.trimmed().toLower();
    if (appId.endsWith(QLatin1String(".desktop"))) {
        appId.chop(8);
    }
    static const QRegularExpression telegramInstanceSuffix(QStringLiteral("^(org\\.telegram\\.desktop)\\._[0-9a-f]{32}$"));
    if (const auto match = telegramInstanceSuffix.match(appId); match.hasMatch()) {
        appId = match.captured(1);
    }
    if (appId == QLatin1String("discord") || appId == QLatin1String("com.discordapp.discord") || appId == QLatin1String("com.discord.app")
        || appId == QLatin1String("vesktop") || appId == QLatin1String("dev.vencord.vesktop") || appId == QLatin1String("dev.vencord")) {
        return ChatTitleAdapter::Discord;
    }
    if (appId == QLatin1String("webcord") || appId == QLatin1String("io.github.spacingbat3.webcord")) {
        return ChatTitleAdapter::WebCord;
    }
    if (appId == QLatin1String("org.telegram") || appId == QLatin1String("org.telegram.desktop") || appId == QLatin1String("telegram")
        || appId == QLatin1String("telegram-desktop") || appId == QLatin1String("telegramdesktop")) {
        return ChatTitleAdapter::Telegram;
    }
    if (appId == QLatin1String("io.element.element") || appId == QLatin1String("im.riot.riot") || appId == QLatin1String("element")
        || appId == QLatin1String("element-desktop")) {
        return ChatTitleAdapter::Element;
    }
    return ChatTitleAdapter::None;
}

int telegramTitleCount(const QStringList &titles)
{
    static const QRegularExpression telegramPrefix(QStringLiteral("^Telegram\\s*\\(([1-9][0-9]*)\\)\\s*$"));
    static const QRegularExpression telegramSuffix(QStringLiteral("[–-]\\s*\\(([1-9][0-9]*)\\)\\s*$"));

    int count = 0;
    for (const QString &title : titles) {
        const QRegularExpressionMatch prefixMatch = telegramPrefix.match(title);
        const QRegularExpressionMatch suffixMatch = telegramSuffix.match(title);
        const QRegularExpressionMatch match = prefixMatch.hasMatch() ? prefixMatch : suffixMatch;
        if (!match.hasMatch()) {
            continue;
        }
        bool ok = false;
        const int candidate = match.captured(1).toInt(&ok);
        if (ok) {
            count = std::max(count, candidate);
        }
    }
    return count;
}

ChatTitleState chatTitleState(const QStringList &titles, ChatTitleAdapter adapter)
{
    if (adapter == ChatTitleAdapter::None || adapter == ChatTitleAdapter::Telegram) {
        return {};
    }

    static const QRegularExpression discordMention(
        QStringLiteral("^\\s*(?:•\\s*)?\\(([1-9][0-9]*)\\)\\s+(?:(?:Discord|Vesktop)(?:\\b|\\s*\\||.*-\\s*(?:Discord|Vesktop)\\s*$)|\\S.*?\\s+[|-]\\s*(?:"
                       "Discord|Vesktop)\\s*$)"));
    static const QRegularExpression discordUnread(
        QStringLiteral("^\\s*•\\s+(?:(?:Discord|Vesktop)(?:\\b|\\s*\\||.*-\\s*(?:Discord|Vesktop)\\s*$)|\\S.*?\\s+[|-]\\s*(?:Discord|Vesktop)\\s*$)"));
    static const QRegularExpression webCordMention(QStringLiteral("^\\s*\\[([1-9][0-9]*)\\]\\s+WebCord\\b"));
    static const QRegularExpression webCordUnread(QStringLiteral("^\\s*\\*+\\s*\\[?WebCord\\]?\\b"));
    static const QRegularExpression elementMention(QStringLiteral("^\\s*Element(?:\\s*\\[[^\\]]*?\\])*?\\s*\\[([1-9][0-9]*)\\]"));
    static const QRegularExpression elementUnread(QStringLiteral("^\\s*Element(?:\\s*\\[[^\\]]*?\\])*?\\s*[\\*•]"));
    if (adapter == ChatTitleAdapter::Element) {
        ChatTitleState result;
        bool hasMention = false;
        bool hasUnread = false;
        for (const QString &title : titles) {
            const QRegularExpressionMatch mentionMatch = elementMention.match(title);
            if (mentionMatch.hasMatch()) {
                hasMention = true;
                bool ok = false;
                const int count = mentionMatch.captured(1).toInt(&ok);
                if (ok) {
                    result.mentionCount = std::max(result.mentionCount, count);
                }
                continue;
            }
            if (elementUnread.match(title).hasMatch()) {
                hasUnread = true;
            }
        }
        result.unreadState = hasMention ? 2 : (hasUnread ? 1 : 0);
        return result;
    }

    const QRegularExpression &mentionPattern = adapter == ChatTitleAdapter::WebCord ? webCordMention : discordMention;
    const QRegularExpression &unreadPattern = adapter == ChatTitleAdapter::WebCord ? webCordUnread : discordUnread;
    ChatTitleState result;
    bool hasMention = false;
    bool hasUnread = false;
    for (const QString &title : titles) {
        const QRegularExpressionMatch mentionMatch = mentionPattern.match(title);
        if (mentionMatch.hasMatch()) {
            hasMention = true;
            bool ok = false;
            const int count = mentionMatch.captured(1).toInt(&ok);
            if (ok) {
                result.mentionCount = std::max(result.mentionCount, count);
            }
            continue;
        }
        if (unreadPattern.match(title).hasMatch()) {
            hasUnread = true;
        }
    }
    result.unreadState = hasMention ? 2 : (hasUnread ? 1 : 0);
    return result;
}

} // namespace

QAbstractItemModel *DockModel::createTasksModel()
{
    auto &backend = tasks::Backend::instance();
    if (!backend.ensureLoaded()) {
        qCWarning(lcModel) << "Could not load the Plasma task backend:" << backend.errorString();
        return nullptr;
    }

    m_virtualDesktopInfo = backend.createVirtualDesktopInfo(this);
    m_activityInfo = backend.createActivityInfo(this);
    if (!m_virtualDesktopInfo || !m_activityInfo) {
        qCWarning(lcModel) << "Could not create Plasma virtual desktop/activity information";
        return nullptr;
    }

    QVariantMap initialProperties{
        {QStringLiteral("hideActivatedLaunchers"), true},
        {QStringLiteral("separateLaunchers"), false},
        {QStringLiteral("launchInPlace"), true},
        {QStringLiteral("groupInline"), false},
        {QStringLiteral("taskReorderingEnabled"), true},
        {QStringLiteral("virtualDesktop"), m_virtualDesktopInfo->property("currentDesktop")},
        {QStringLiteral("activity"), m_activityInfo->property("currentActivity")},
        {QStringLiteral("filterByVirtualDesktop"), false},
        {QStringLiteral("filterByScreen"), false},
        {QStringLiteral("filterByActivity"), false},
        {QStringLiteral("filterHidden"), false},
    };
    if (auto *screen = krema::OutputOrderMonitor::instance()->primaryScreen()) {
        initialProperties.insert(QStringLiteral("screenGeometry"), screen->geometry());
    }

    auto *model = backend.createTasksModel(
        "groupMode: TasksModel.GroupApplications\n"
        "sortMode: TasksModel.SortManual\n",
        initialProperties,
        this);
    if (!model) {
        qCWarning(lcModel) << "Could not create the Plasma task model";
    }
    return model;
}

DockModel::DockModel(QObject *parent)
    : QObject(parent)
    , m_trash(new TrashManager(this))
    , m_tasksModel(createTasksModel())
    , m_media(new AppMedia(m_tasksModel, this))
    , m_background(new BackgroundApps(m_media, this))
    , m_stacks(new FolderStacks(this))
    , m_minimized(new MinimizedWindows(this))
    , m_items(new DockItemsModel(m_tasksModel, m_background, m_trash, this))
{
    m_items->addSource(m_stacks);
    connect(m_stacks, &FolderStacks::countChanged, this, &DockModel::watchModifiers);
    m_items->addSource(m_minimized);
    if (!m_tasksModel) {
        return;
    }
    connect(m_items, &DockItemsModel::trashIndexChanged, this, &DockModel::trashIndexChanged);
    connect(m_items, &DockItemsModel::trashIndexChanged, this, &DockModel::updateRestCount);
    connect(m_items, &QAbstractItemModel::rowsInserted, this, &DockModel::updateRestCount);
    connect(m_items, &QAbstractItemModel::rowsRemoved, this, &DockModel::updateRestCount);
    // After m_items is connected: a closed app takes the place its window left.
    m_recent = new RecentApps(m_tasksModel, m_background, this);
    m_items->setPlacedSource(m_recent);

    connect(m_items, &QAbstractItemModel::rowsInserted, this, &DockModel::updateNextTile);
    connect(m_items, &QAbstractItemModel::rowsRemoved, this, &DockModel::updateNextTile);
    connect(m_items, &QAbstractItemModel::modelReset, this, &DockModel::updateNextTile);
    connect(m_items, &DockItemsModel::trashIndexChanged, this, &DockModel::updateNextTile);
    connect(m_minimized, &MinimizedWindows::hasRoomChanged, this, &DockModel::updateNextTile);

    // Plasma's primary output can change independently of Qt's primary screen.
    connect(krema::OutputOrderMonitor::instance(), &krema::OutputOrderMonitor::primaryOutputChanged, this, [this] {
        if (auto *screen = krema::OutputOrderMonitor::instance()->primaryScreen()) {
            tasks().setProperty("screenGeometry", screen->geometry());
        }
    });

    // Track desktop/activity changes so the model stays up to date.
    tasks::connectNotify(m_virtualDesktopInfo, "currentDesktop", this, [this]() {
        tasks().setProperty("virtualDesktop", m_virtualDesktopInfo->property("currentDesktop"));
        if (m_minimized->isEnabled()) {
            tasks::TasksModel(m_minimized->windows()).setProperty("virtualDesktop", currentDesktop());
        }
        Q_EMIT currentDesktopChanged();
    });
    tasks::connectNotify(m_activityInfo, "currentActivity", this, [this]() {
        tasks().setProperty("activity", m_activityInfo->property("currentActivity"));
        m_minimized->setCurrentActivity(m_activityInfo->property("currentActivity").toString());
    });
    m_minimized->setCurrentActivity(m_activityInfo->property("currentActivity").toString());

    const auto bumpChatStateRevision = [this]() {
        ++m_chatStateRevision;
        Q_EMIT chatStateRevisionChanged();
    };
    connect(m_tasksModel, &QAbstractItemModel::dataChanged, this, bumpChatStateRevision);
    connect(m_tasksModel, &QAbstractItemModel::rowsInserted, this, bumpChatStateRevision);
    connect(m_tasksModel, &QAbstractItemModel::rowsRemoved, this, bumpChatStateRevision);
    connect(m_tasksModel, &QAbstractItemModel::modelReset, this, bumpChatStateRevision);

    // A window or launcher takes over from the background item at once.
    connect(m_tasksModel, &QAbstractItemModel::rowsInserted, m_background, &BackgroundApps::update, Qt::QueuedConnection);

    // Launch in place: a task started for a visible pinned launcher replaces
    // that launcher at its position. libtaskmanager stopped doing this for
    // manual sorting when it moved launcher hiding into TaskFilterProxyModel
    // (plasma-workspace 4a513cce1, shipped in Plasma 6.8 as c2c859523), so
    // the task is appended at the end instead. The deferred pass below
    // compares the model with the order it last settled and moves such a
    // task back into its launcher's slot.
    connect(m_tasksModel, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        // A window on another desktop still comes back to its side of Trash.
        m_settledRows.removeIf([](const SettledRow &settled) {
            return settled.gone == 0 || settled.windowIds.isEmpty();
        });
        // Nothing tells the window of a starting application from older ones then.
        m_tasksBeforeTrash.removeIf([](const SettledRow &task) {
            return task.windowIds.isEmpty();
        });
    });

    // Defer sorting until the source model has finished its current change.
    // Our own moves emit layout signals synchronously; ignore those while
    // reconciling so they cannot recursively queue another sorting pass.
    connect(m_tasksModel, &QAbstractItemModel::rowsInserted, this, &DockModel::scheduleTaskPartition);
    connect(m_tasksModel, &QAbstractItemModel::rowsRemoved, this, &DockModel::scheduleTaskPartition);
    connect(m_tasksModel, &QAbstractItemModel::rowsMoved, this, &DockModel::scheduleTaskPartition);
    connect(m_tasksModel, &QAbstractItemModel::modelReset, this, &DockModel::scheduleTaskPartition);
    connect(m_tasksModel, &QAbstractItemModel::layoutChanged, this, &DockModel::scheduleTaskPartition);
    tasks::connectSignal(m_tasksModel, "launcherListChanged", this, [this]() {
        followLauncherChanges();
        scheduleTaskPartition();
    });
    connect(m_tasksModel, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &, const QModelIndex &, const QList<int> &changedRoles) {
        if (changedRoles.isEmpty() || changedRoles.contains(tasks::roles().LauncherUrlWithoutIcon) || changedRoles.contains(tasks::roles().LauncherUrl)
            || changedRoles.contains(tasks::roles().HasLauncher) || changedRoles.contains(tasks::roles().IsGroupParent)) {
            scheduleTaskPartition();
        }
    });
    scheduleTaskPartition();

    // Debug logging for model row changes
    connect(m_tasksModel, &QAbstractItemModel::rowsInserted, this, [this]() {
        qCDebug(lcModel) << "Model rows after insert:" << tasks().rowCount();
    });
    connect(m_tasksModel, &QAbstractItemModel::rowsRemoved, this, [this]() {
        qCDebug(lcModel) << "Model rows after remove:" << tasks().rowCount();
    });
}

DockModel::~DockModel() = default;

QAbstractItemModel *DockModel::tasksModel() const
{
    return m_tasksModel;
}

AppMedia *DockModel::media() const
{
    return m_media;
}

BackgroundApps *DockModel::backgroundApps() const
{
    return m_background;
}

RecentApps *DockModel::recentApps() const
{
    return m_recent;
}

FolderStacks *DockModel::stacks() const
{
    return m_stacks;
}

MinimizedWindows *DockModel::minimizedWindows() const
{
    return m_minimized;
}

void DockModel::setMinimizedWindowsShown(bool shown)
{
    if (!m_tasksModel || shown == m_minimized->isEnabled()) {
        return;
    }
    if (!shown) {
        QAbstractItemModel *windows = m_minimized->windows();
        m_minimized->setWindows(nullptr);
        delete windows;
        return;
    }
    // Those the dock has an icon for, but each on a row of its own.
    m_minimized->setWindows(tasks::Backend::instance().createTasksModel("groupMode: TasksModel.GroupDisabled\n",
                                                                        {
                                                                            {QStringLiteral("virtualDesktop"), currentDesktop()},
                                                                            {QStringLiteral("filterByVirtualDesktop"), m_virtualDesktopMode == 2},
                                                                            {QStringLiteral("filterByScreen"), false},
                                                                            {QStringLiteral("filterByActivity"), false},
                                                                            {QStringLiteral("filterHidden"), false},
                                                                        },
                                                                        m_minimized));
}

int DockModel::nextTileIndex() const
{
    return m_nextTileIndex;
}

void DockModel::updateNextTile()
{
    const int tiles = m_minimized->rowCount();
    m_minimized->setOtherItems(m_items->rowCount() - tiles);
    const int next = m_minimized->hasRoom() ? m_items->extraItemRow(m_minimized, tiles) : -1;
    if (m_nextTileIndex != next) {
        m_nextTileIndex = next;
        Q_EMIT nextTileIndexChanged();
    }
}

DockModel::Extra DockModel::extraAt(int index) const
{
    const DockItemsModel::Extra extra = m_items->extraAt(index);
    // Only sources are added.
    return {.source = static_cast<DockItemSource *>(extra.source), .row = extra.row};
}

tasks::TasksModel DockModel::tasks() const
{
    return tasks::TasksModel(m_tasksModel);
}

QAbstractItemModel *DockModel::items() const
{
    return m_items;
}

TrashManager *DockModel::trash() const
{
    return m_trash;
}

QObject *DockModel::virtualDesktopInfo() const
{
    return m_virtualDesktopInfo;
}

QObject *DockModel::activityInfo() const
{
    return m_activityInfo;
}

QStringList DockModel::pinnedLaunchers() const
{
    return tasks().launcherList();
}

void DockModel::setPinnedLaunchers(const QStringList &launchers)
{
    const auto taskModel = tasks();
    const QStringList previous = taskModel.launcherList();
    taskModel.setLauncherList(launchers);
    if (taskModel.launcherList() != previous) {
        // A new list replaces pinned-order intent, not unpinned task anchors.
        snapshotSettledRows();
        QList<int> positions;
        positions.reserve(m_settledRows.size());
        for (const SettledRow &settled : std::as_const(m_settledRows)) {
            positions.append(settled.launcherUrl.isValid() ? taskModel.launcherPosition(settled.launcherUrl) : -1);
        }
        // Stable insertion across pinned slots leaves all other rows in place.
        for (qsizetype row = 1; row < m_settledRows.size(); ++row) {
            if (positions.at(row) == -1) {
                continue;
            }
            qsizetype current = row;
            for (qsizetype earlier = row - 1; earlier >= 0; --earlier) {
                if (positions.at(earlier) == -1) {
                    continue;
                }
                if (positions.at(earlier) <= positions.at(current)) {
                    break;
                }
                std::swap(m_settledRows[current], m_settledRows[earlier]);
                std::swap(positions[current], positions[earlier]);
                current = earlier;
            }
        }
        scheduleTaskPartition();
    }
    Q_EMIT pinnedLaunchersChanged();
}

bool DockModel::separateLaunchers() const
{
    return m_separateLaunchers;
}

void DockModel::setSeparateLaunchers(bool separate)
{
    if (m_separateLaunchers == separate) {
        return;
    }
    m_separateLaunchers = separate;
    scheduleTaskPartition();
}

int DockModel::pinnedTaskCount() const
{
    return m_pinnedTaskCount;
}

int DockModel::restCount() const
{
    return m_restCount;
}

void DockModel::updateRestCount()
{
    int count = 0;
    for (int row = m_items->rowCount() - 1; row >= 0; --row, ++count) {
        const Extra extra = extraAt(row);
        const bool isRest = extra ? extra.source->section() == DockItemSource::Section::Rest : row == trashIndex() && m_trashSlot < 0;
        if (!isRest) {
            break;
        }
    }
    if (std::exchange(m_restCount, count) != count) {
        Q_EMIT restCountChanged();
    }
}

int DockModel::trashIndex() const
{
    return m_items->trashIndex();
}

int DockModel::taskRow(int index) const
{
    return m_items->taskRow(index);
}

int DockModel::itemIndex(int app) const
{
    const int trash = trashIndex();
    const int row = trash >= 0 && app >= trash ? app + 1 : app;
    const Extra extra = extraAt(row);
    return extra && extra.source->section() == DockItemSource::Section::Rest ? -1 : row;
}

void DockModel::setTrashVisible(bool visible)
{
    visible = visible && TrashManager::isAvailable();
    if (m_trashVisible == visible) {
        return;
    }
    rememberTrashPlace();
    m_trashVisible = visible;
    m_trash->setActive(visible);
    watchModifiers();
    returnTrash();
}

void DockModel::watchModifiers()
{
    m_trash->watchModifiers(m_trashVisible || m_stacks->count() > 0 || m_filesDragged);
}

void DockModel::setFilesDragged(bool dragged)
{
    m_filesDragged = dragged;
    watchModifiers();
}

int DockModel::trashSlot() const
{
    return m_trashSlot;
}

void DockModel::setTrashSlot(int slot)
{
    slot = std::max(slot, -1);
    if (m_trashSlot == slot) {
        return;
    }
    rememberTrashPlace();
    m_trashSlot = slot;
    returnTrash();
    updateRestCount();
}

void DockModel::rememberTrashPlace()
{
    const int trash = m_items->trashRow();
    if (trash < 0 || m_trashSlot < 0) {
        return;
    }
    QList<SettledRow> tasksBefore;
    const QList<CurrentRow> rows = currentRows();
    for (int row = trash - 1; row >= 0 && rows.at(row).launcherPosition < 0; --row) {
        tasksBefore.append(settledRow(rows.at(row)));
    }
    std::ranges::copy_if(m_settledRows, std::back_inserter(tasksBefore), [](const SettledRow &settled) {
        return settled.gone != 0 && settled.beforeTrash;
    });
    // Right behind the launcher is where the slot alone puts it.
    if (!tasksBefore.isEmpty() || m_trashSlot == m_rememberedSlot) {
        m_rememberedSlot = m_trashSlot;
        m_tasksBeforeTrash = std::move(tasksBefore);
    }
}

void DockModel::returnTrash()
{
    int behind = 0;
    QList<qsizetype> hiddenBefore;
    followStartupsBeforeTrash();
    if (m_trashSlot == m_rememberedSlot) {
        const QList<CurrentRow> rows = currentRows();
        for (const SettledRow &task : std::as_const(m_tasksBeforeTrash)) {
            const int row = task.windowIds.isEmpty() ? startupRow(rows, task) : findRow(rows, task, -1, -1);
            behind = std::max(behind, row + 1);
            // Not shown now: it has to come back in front of Trash.
            for (qsizetype i = 0; i < m_settledRows.size(); ++i) {
                const SettledRow &settled = m_settledRows.at(i);
                if (settled.gone != 0 && settled.windowIds == task.windowIds && settled.appUrl == task.appUrl) {
                    hiddenBefore.append(i);
                }
            }
        }
    }
    placeTrash(behind);
    settleHiddenSides();
    for (const qsizetype i : std::as_const(hiddenBefore)) {
        m_settledRows[i].beforeTrash = true;
    }
}

void DockModel::forgetTrashPlace()
{
    m_rememberedSlot = -1;
    m_tasksBeforeTrash.clear();
}

int DockModel::launcherPositionAt(int taskRow) const
{
    const auto taskModel = tasks();
    const QUrl url = taskModel.index(taskRow, 0).data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
    return url.isValid() ? taskModel.launcherPosition(url) : -1;
}

void DockModel::placeTrash()
{
    placeTrash(std::max(m_items->trashRow(), 0));
}

void DockModel::placeTrash(int row)
{
    if (!m_trashVisible) {
        m_items->setTrashRow(-1, false);
        return;
    }
    const int count = tasks().rowCount();
    if (m_trashSlot < 0) {
        m_items->setTrashRow(count, true);
        return;
    }

    // Any row between the last launcher before the slot and the first one after
    // it is valid, so Trash stays where it is among unpinned tasks.
    int lowest = 0;
    int highest = count;
    for (int task = 0; task < count; ++task) {
        const int position = launcherPositionAt(task);
        if (position < 0) {
            continue;
        }
        if (position < m_trashSlot) {
            lowest = task + 1;
        } else {
            highest = std::min(highest, task);
        }
    }
    // The launcher order can disagree with the rows until the next reorder.
    m_items->setTrashRow(lowest <= highest ? std::clamp(row, lowest, highest) : std::clamp(m_items->trashRow(), 0, count), false);
    noteTrashSides();
}

void DockModel::storeTrashPosition()
{
    const int trash = m_items->trashRow();
    int slot = -1;
    if (trash < tasks().rowCount()) {
        slot = 0;
        for (int row = 0; row < trash; ++row) {
            slot = std::max(slot, launcherPositionAt(row) + 1);
        }
    }
    m_trashSlot = slot;
    // Also when the slot is unchanged: whether Trash stays last may differ.
    placeTrash();
    forgetTrashPlace();
    updateRestCount();
    Q_EMIT trashMoved();
}

void DockModel::followLauncherChanges()
{
    const QStringList previous = std::exchange(m_knownLaunchers, pinnedLaunchers());
    // A launcher pinned at the end leaves the meaning of every slot alone.
    if (m_knownLaunchers.size() >= previous.size() && m_knownLaunchers.first(previous.size()) == previous) {
        return;
    }
    forgetTrashPlace();
    if (!m_movingItem && m_trashSlot >= 0) {
        // Keep Trash after the same launchers.
        int slot = 0;
        for (qsizetype i = 0; i < m_knownLaunchers.size(); ++i) {
            const qsizetype old = previous.indexOf(m_knownLaunchers.at(i));
            if (old >= 0 && old < m_trashSlot) {
                slot = static_cast<int>(i) + 1;
            }
        }
        m_trashSlot = slot;
    }
    Q_EMIT trashMoved();
}

bool DockModel::addLauncher(const QUrl &url)
{
    // Also while a file that is dropped here still holds the rows.
    repairRows();
    return pinLauncher(url);
}

bool DockModel::pinLauncher(const QUrl &url)
{
    {
        const QScopedValueRollback moving(m_movingItem, true);
        if (!tasks().requestAddLauncher(url)) {
            return false;
        }
        if (replaceRecentApps()) {
            // As in moveTask(): the next pass must not undo this order.
            snapshotSettledRows();
        }
        m_knownLaunchers = pinnedLaunchers();
        if (!m_trashVisible || m_trashSlot < 0) {
            return true;
        }
        // A new launcher is stored last, wherever its running app is shown. The
        // slot counts launchers, so store them in the order of the dock.
        QStringList ordered;
        for (int row = 0; row < tasks().rowCount(); ++row) {
            const QString launcher = m_knownLaunchers.value(launcherPositionAt(row));
            if (!launcher.isEmpty() && !ordered.contains(launcher)) {
                ordered.append(launcher);
            }
        }
        for (const QString &launcher : std::as_const(m_knownLaunchers)) {
            if (!ordered.contains(launcher)) {
                ordered.append(launcher);
            }
        }
        if (ordered != m_knownLaunchers) {
            tasks().setLauncherList(ordered);
            m_knownLaunchers = pinnedLaunchers();
        }
    }
    storeTrashPosition();
    return true;
}

bool DockModel::moveTask(int from, int to)
{
    const int items = m_items->rowCount();
    if (from < 0 || from >= items || to < 0 || to >= items || from == to) {
        return false;
    }
    const int taskCount = tasks().rowCount();
    if (from == trashIndex()) {
        // Behind the last task is the end of the dock.
        const int before = tasksBefore(from, to);
        const QList<int> placed = m_items->placedRowsAfterMove(from, to);
        m_items->setTrashRow(before, before >= taskCount);
        if (before < taskCount) {
            m_items->setPlacedRows(placed);
        }
        storeTrashPosition();
        settleHiddenSides();
        return true;
    }
    const Extra extra = extraAt(from);
    const Extra target = extraAt(to);
    const bool ontoRecent = target && target.source == m_recent;
    if (extra && extra.source == m_recent) {
        // Goes anywhere among the apps. Among the pinned ones it becomes one.
        if ((target && !ontoRecent) || to == trashIndex()) {
            return false;
        }
        const QUrl launcher = launcherUrl(from);
        const bool pin = isPinned(to);
        m_items->movePlaced(from, to);
        return !pin || pinLauncher(launcher);
    }
    // Items of the other sources keep to themselves, behind the tasks.
    if (extra && extra.source == target.source) {
        return extra.source->move(extra.row, target.row);
    }
    if (extra || (target && !ontoRecent)) {
        return false;
    }

    if (m_separateLaunchers) {
        // Clamp a cross-zone drop to the nearest task in the source zone.
        // Query membership rather than a cached boundary so a pending pin/unpin
        // reconciliation cannot accidentally cross the boundary. Trash counts
        // for the zone it sits in, as in main.qml.
        const bool pinned = isPinned(from);
        const int step = to > from ? -1 : 1;
        const auto inZone = [&](int index) {
            if (index == trashIndex()) {
                const bool singleZone = m_pinnedTaskCount == 0 || m_pinnedTaskCount == taskCount;
                return singleZone || (m_items->trashRow() <= m_pinnedTaskCount) == pinned;
            }
            return isPinned(index) == pinned;
        };
        while (to != from && !inZone(to)) {
            to += step;
        }
        if (from == to) {
            return false;
        }
    }

    const int trash = trashIndex();
    const bool fromBefore = from < trash;
    const bool toBefore = fromBefore ? to < trash : to <= trash;
    if (!placeTask(from, to)) {
        return false;
    }
    // The user's order is the new settled order: a launcher-slot repair still
    // pending from before the move must not undo it.
    snapshotSettledRows();
    if (trash >= 0 && fromBefore != toBefore) {
        storeTrashPosition();
    }
    return true;
}

int DockModel::tasksBefore(int from, int to) const
{
    int count = 0;
    for (int item = 0; item < (to > from ? to + 1 : to); ++item) {
        count += item != from && taskRow(item) >= 0 ? 1 : 0;
    }
    return count;
}

bool DockModel::placeTask(int from, int to)
{
    const auto taskModel = tasks();
    // Before Plasma 6.7 syncLaunchers() removes the launchers behind a running
    // pinned app for a moment. The closed apps, which are counted below, have to
    // keep their rows then.
    m_recent->holdRows(true);
    const auto release = qScopeGuard([this] {
        m_recent->holdRows(false);
    });
    const QList<int> placed = m_items->placedRowsAfterMove(from, to);
    const int trash = trashIndex();
    // Trash row once the task has been taken out and put back at @p to.
    int newTrash = m_items->trashRow();
    if (trash >= 0) {
        newTrash -= from < trash ? 1 : 0;
        newTrash += (from < trash ? to < trash : to <= trash) ? 1 : 0;
    }
    const int fromRow = taskRow(from);
    const int toRow = tasksBefore(from, to);
    if (fromRow != toRow) {
        const QScopedValueRollback moving(m_movingItem, true);
        if (!taskModel.move(fromRow, toRow)) {
            return false;
        }
        taskModel.syncLaunchers();
    }
    if (trash >= 0) {
        m_items->setTrashRow(newTrash, m_trashSlot < 0 && newTrash == taskModel.rowCount());
    }
    m_items->setPlacedRows(placed);
    return true;
}

bool DockModel::moveTaskRow(int from, int to)
{
    const QList<int> placed = m_items->placedRowsAfterMove(m_items->itemRow(from), m_items->itemRow(to));
    if (!tasks().move(from, to)) {
        return false;
    }
    m_items->setPlacedRows(placed);
    return true;
}

bool DockModel::replaceRecentApps()
{
    if (!m_recent) {
        return false;
    }
    // Until every row found here has been released.
    m_recent->holdRows(true);
    const auto release = qScopeGuard([this] {
        m_recent->holdRows(false);
    });
    const auto taskModel = tasks();
    bool replaced = false;
    for (int row = 0; m_recent->rowCount() > 0 && row < taskModel.rowCount(); ++row) {
        const QModelIndex task = taskModel.index(row, 0);
        const int recent = m_recent->rowForTask(task);
        if (recent < 0) {
            continue;
        }
        const bool isStarting = task.data(tasks::roles().IsStartup).toBool();
        placeTask(m_items->itemRow(row), m_items->placedRow(recent));
        m_recent->release(recent, isStarting);
        replaced = true;
        row = -1; // the rows have moved
    }
    m_recent->update();
    return replaced;
}

void DockModel::scheduleTaskPartition()
{
    if (m_partitionPending || m_reconcilingPartition) {
        return;
    }
    const bool settled = rowsSettled();
    m_partitionPending = true;
    if (settled) {
        Q_EMIT rowsSettledChanged();
    }
    QMetaObject::invokeMethod(
        this,
        [this] {
            // settleRows() may have been faster.
            if (!std::exchange(m_partitionPending, false)) {
                return;
            }
            if (m_rowHolds > 0) {
                m_partitionHeld = true;
                return;
            }
            reconcileTaskPartition();
            Q_EMIT rowsSettledChanged();
        },
        Qt::QueuedConnection);
}

void DockModel::holdRows(bool hold)
{
    m_rowHolds += hold ? 1 : -1;
    if (m_rowHolds == 0 && std::exchange(m_partitionHeld, false)) {
        scheduleTaskPartition();
    }
}

void DockModel::settleRows()
{
    if (m_rowHolds == 0) {
        repairRows();
    }
}

void DockModel::repairRows()
{
    if (!rowsSettled()) {
        m_partitionPending = false;
        m_partitionHeld = false;
        reconcileTaskPartition();
        Q_EMIT rowsSettledChanged();
    }
}

bool DockModel::rowsSettled() const
{
    return !m_partitionPending && !m_partitionHeld;
}

void DockModel::reconcileTaskPartition()
{
    m_reconcilingPartition = true;
    bool moved = placeStartedTasksInLauncherSlots();
    replaceRecentApps();
    const auto taskModel = tasks();

    int pinnedCount = 0;
    if (m_separateLaunchers) {
        bool moveFailed = false;
        const int count = taskModel.rowCount();
        // Insertion into the next pinned slot preserves both zones' relative
        // order. Classify each row once; already partitioned rows need no move.
        for (int row = 0; row < count; ++row) {
            if (!isPinnedTask(taskModel, taskModel.index(row, 0))) {
                continue;
            }
            if (row != pinnedCount && !moveFailed) {
                if (moveTaskRow(row, pinnedCount)) {
                    moved = true;
                } else {
                    qCWarning(lcModel) << "Could not move pinned task" << row << "to" << pinnedCount;
                    moveFailed = true;
                }
            }
            ++pinnedCount;
        }
        m_items->keepPlacedBehind(pinnedCount);
    }
    if (moved) {
        taskModel.syncLaunchers();
    }
    const int behindReturned = rowBehindReturnedTasks();
    snapshotSettledRows();
    m_reconcilingPartition = false;
    placeTrash(std::max({m_items->trashRow(), behindReturned, 0}));
    if (m_pinnedTaskCount != pinnedCount) {
        m_pinnedTaskCount = pinnedCount;
        Q_EMIT pinnedTaskCountChanged();
    }
}

bool DockModel::placeStartedTasksInLauncherSlots()
{
    const auto taskModel = tasks();
    // Resolve every launcher URL against the launcher list once per pass.
    QList<int> settledPositions;
    settledPositions.reserve(m_settledRows.size());
    for (const SettledRow &settled : std::as_const(m_settledRows)) {
        const int position = settled.launcherUrl.isValid() ? taskModel.launcherPosition(settled.launcherUrl) : -1;
        settledPositions.append(position != -1 && settledPositions.contains(position) ? -1 : position);
    }

    // Each pinned URL keeps its logical slot through startup, window, and
    // group replacement. Restore the earliest representative first so later
    // slots can anchor to it.
    QList<qsizetype> vacated;
    for (qsizetype settledIndex = 0; settledIndex < m_settledRows.size(); ++settledIndex) {
        const SettledRow &settled = m_settledRows.at(settledIndex);
        if (settledPositions.at(settledIndex) != -1 || (settled.appUrl.isValid() && settled.windowIds.isEmpty())) {
            vacated.append(settledIndex);
        }
    }
    if (vacated.isEmpty()) {
        return false;
    }

    QList<CurrentRow> rows = currentRows();
    const int count = rows.size();

    bool moved = false;
    for (const qsizetype settledIndex : std::as_const(vacated)) {
        const int position = settledPositions.at(settledIndex);
        int taskRow = -1;
        bool launcherVisible = false;
        if (position == -1) {
            taskRow = startedRow(rows, m_settledRows.at(settledIndex));
        }
        for (int row = 0; position != -1 && row < count; ++row) {
            if (rows.at(row).launcherPosition != position) {
                continue;
            }
            if (rows.at(row).isLauncher) {
                launcherVisible = true;
            } else if (taskRow < 0) {
                taskRow = row;
            }
        }
        if (taskRow < 0 || launcherVisible) {
            continue;
        }

        // Right after the nearest settled predecessor still in the dock.
        int target = 0;
        for (qsizetype previous = settledIndex - 1; previous >= 0; --previous) {
            const int anchorRow = findRow(rows, m_settledRows.at(previous), settledPositions.at(previous), taskRow);
            if (anchorRow >= 0) {
                target = anchorRow < taskRow ? anchorRow + 1 : anchorRow;
                break;
            }
        }
        if (target == taskRow) {
            continue;
        }
        if (!moveTaskRow(taskRow, target)) {
            qCWarning(lcModel) << "Could not move started task" << taskRow << "into its launcher slot" << target;
            continue;
        }
        // Keep the cached rows in model order.
        if (target < taskRow) {
            std::rotate(rows.begin() + target, rows.begin() + taskRow, rows.begin() + taskRow + 1);
        } else {
            std::rotate(rows.begin() + taskRow, rows.begin() + taskRow + 1, rows.begin() + target + 1);
        }
        moved = true;
    }
    return moved;
}

int DockModel::findRow(const QList<CurrentRow> &rows, const SettledRow &settled, int settledLauncherPosition, int excludedRow)
{
    for (int row = 0; row < rows.size(); ++row) {
        if (row == excludedRow) {
            continue;
        }
        const CurrentRow &current = rows.at(row);
        if (settled.launcherUrl.isValid()) {
            if (settledLauncherPosition != -1 && current.launcherPosition == settledLauncherPosition) {
                return row;
            }
        } else if (!settled.windowIds.isEmpty()) {
            if (std::any_of(current.windowIds.cbegin(), current.windowIds.cend(), [&](const QString &id) {
                    return settled.windowIds.contains(id);
                })) {
                return row;
            }
        } else if (!settled.appId.isEmpty() && !current.isLauncher && current.appId == settled.appId) {
            return row;
        }
    }
    return -1;
}

QList<DockModel::CurrentRow> DockModel::currentRows() const
{
    const auto taskModel = tasks();
    const int count = taskModel.rowCount();
    QList<CurrentRow> rows;
    rows.reserve(count);
    for (int row = 0; row < count; ++row) {
        const QModelIndex index = taskModel.index(row, 0);
        CurrentRow current;
        current.url = index.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
        current.launcherPosition = current.url.isValid() ? taskModel.launcherPosition(current.url) : -1;
        current.isLauncher = index.data(tasks::roles().IsLauncher).toBool();
        current.windowIds = windowIdStrings(index);
        current.appId = index.data(tasks::roles().AppId).toString();
        rows.append(current);
    }
    return rows;
}

DockModel::SettledRow DockModel::settledRow(const CurrentRow &row)
{
    SettledRow settled;
    if (row.launcherPosition != -1) {
        settled.launcherUrl = row.url;
    } else {
        settled.windowIds = row.windowIds;
        settled.appId = row.appId;
        settled.appUrl = row.url;
    }
    return settled;
}

int DockModel::startedRow(const QList<CurrentRow> &rows, const SettledRow &startup) const
{
    if (startup.startupEnd.hasExpired()) {
        return -1;
    }
    for (int row = 0; row < rows.size(); ++row) {
        const CurrentRow &current = rows.at(row);
        if (!startup.appUrl.isValid() || current.launcherPosition != -1 || current.windowIds.isEmpty() || current.url != startup.appUrl) {
            continue;
        }
        // Windows that were there before are not what the notification was for.
        const bool known = std::ranges::any_of(m_settledRows, [&current](const SettledRow &settled) {
            return settled.windowIds.contains(current.windowIds.first());
        });
        if (!known) {
            return row;
        }
    }
    return -1;
}

int DockModel::startupRow(const QList<CurrentRow> &rows, const SettledRow &startup)
{
    const auto found = std::ranges::find_if(rows, [&startup](const CurrentRow &row) {
        return startup.appUrl.isValid() && !row.isLauncher && row.windowIds.isEmpty() && row.url == startup.appUrl;
    });
    return found == rows.end() ? -1 : static_cast<int>(std::distance(rows.begin(), found));
}

void DockModel::followStartupsBeforeTrash()
{
    m_tasksBeforeTrash.removeIf([](const SettledRow &task) {
        return task.windowIds.isEmpty() && task.startupEnd.hasExpired();
    });
    if (std::ranges::none_of(m_tasksBeforeTrash, [](const SettledRow &task) {
            return task.windowIds.isEmpty();
        })) {
        return;
    }
    const QList<CurrentRow> rows = currentRows();
    for (SettledRow &task : m_tasksBeforeTrash) {
        if (!task.windowIds.isEmpty()) {
            continue;
        }
        if (const int started = startedRow(rows, task); started >= 0) {
            task.windowIds = rows.at(started).windowIds;
        } else if (startupRow(rows, task) >= 0) {
            task.startupEnd = QDeadlineTimer(QDeadlineTimer::Forever);
        } else if (task.startupEnd.isForever()) {
            task.startupEnd.setRemainingTime(StartupGrace);
        }
    }
}

int DockModel::rowBehindReturnedTasks() const
{
    if (std::ranges::none_of(m_settledRows, &SettledRow::beforeTrash)) {
        return 0;
    }
    const QList<CurrentRow> rows = currentRows();
    int behind = 0;
    for (const SettledRow &settled : m_settledRows) {
        if (!settled.beforeTrash) {
            continue;
        }
        if (settled.windowIds.isEmpty()) {
            behind = std::max(behind, startedRow(rows, settled) + 1);
        } else if (settled.gone != 0) {
            behind = std::max(behind, findRow(rows, settled, -1, -1) + 1);
        }
    }
    return behind;
}

void DockModel::noteTrashSides()
{
    const int trash = m_items->trashRow();
    const QList<CurrentRow> rows = currentRows();
    for (SettledRow &settled : m_settledRows) {
        if (settled.gone != 0 || settled.launcherUrl.isValid()) {
            continue;
        }
        if (const int row = findRow(rows, settled, -1, -1); row >= 0) {
            settled.beforeTrash = row < trash;
        }
    }
}

void DockModel::settleHiddenSides()
{
    const int trash = m_items->trashRow();
    if (trash < 0) {
        return;
    }
    const auto taskModel = tasks();
    const QList<CurrentRow> rows = currentRows();
    bool beforeTrash = false;
    for (auto settled = m_settledRows.rbegin(); settled != m_settledRows.rend(); ++settled) {
        if (settled->gone != 0) {
            settled->beforeTrash = beforeTrash;
        } else if (!beforeTrash) {
            const int position = settled->launcherUrl.isValid() ? taskModel.launcherPosition(settled->launcherUrl) : -1;
            const int row = findRow(rows, *settled, position, -1);
            beforeTrash = row >= 0 && row < trash;
        }
    }
}

void DockModel::snapshotSettledRows()
{
    // Needs the previous rows to tell new windows.
    followStartupsBeforeTrash();
    const QList<SettledRow> previous = std::exchange(m_settledRows, {});
    const QList<CurrentRow> rows = currentRows();
    m_settledRows.reserve(rows.size());
    const int trash = m_items->trashRow();
    for (int row = 0; row < rows.size(); ++row) {
        SettledRow settled = settledRow(rows.at(row));
        settled.beforeTrash = !settled.launcherUrl.isValid() && row < trash;
        m_settledRows.append(settled);
    }

    // Keep the place of a startup notification until the application shows a
    // window, which can be after the notification ended, and that of windows
    // the desktop filter hides.
    qsizetype place = 0;
    for (const SettledRow &old : previous) {
        const auto same = std::ranges::find_if(m_settledRows, [&old](const SettledRow &now) {
            if (old.launcherUrl.isValid()) {
                return now.launcherUrl == old.launcherUrl;
            }
            if (old.windowIds.isEmpty()) {
                return now.appUrl == old.appUrl || now.launcherUrl == old.appUrl;
            }
            return std::ranges::any_of(now.windowIds, [&old](const QString &id) {
                return old.windowIds.contains(id);
            });
        });
        if (same != m_settledRows.end()) {
            place = std::distance(m_settledRows.begin(), same) + 1;
            continue;
        }
        if (old.windowIds.isEmpty() ? old.appUrl.isValid() : m_virtualDesktopMode == 2) {
            SettledRow gone = old;
            if (gone.gone == 0) {
                gone.gone = ++m_lastGone;
                if (gone.windowIds.isEmpty()) {
                    gone.startupEnd.setRemainingTime(StartupGrace);
                }
            }
            m_settledRows.insert(place++, gone);
        }
    }
    // A closed window looks like a hidden one, so forget the oldest at some point.
    constexpr int MaxGone = 100;
    m_settledRows.removeIf([oldest = m_lastGone - MaxGone](const SettledRow &settled) {
        return settled.gone != 0 && (settled.gone <= oldest || settled.startupEnd.hasExpired());
    });
}

QString DockModel::iconName(int index) const
{
    if (index >= 0 && index == trashIndex()) {
        return m_trash->iconName();
    }
    if (const Extra extra = extraAt(index)) {
        return extra.source->iconName(extra.row);
    }
    return taskIconName(taskModelIndex(index));
}

QString taskIconName(const QModelIndex &task)
{
    if (!task.isValid()) {
        return {};
    }

    const QIcon icon = task.data(Qt::DecorationRole).value<QIcon>();
    QString name = icon.name();

    // A nameless, non-null DecorationRole is authoritative artwork. Give it
    // an opaque task/content key so it outranks an unrelated AppId fallback,
    // remains stable when rows move, and changes when the artwork changes.
    if (name.isEmpty() && !icon.isNull()) {
        name = rawIconKey(task, task.data(tasks::roles().AppId).toString(), icon);
        TaskIconProvider::registerRawIcon(name, icon);
        return name;
    }

    // KWin can provide these named placeholders when a window has no resolved
    // decoration. Prefer a resolvable service identity, but preserve the
    // usable placeholder when no fallback exists.
    static const QSet<QString> genericPlaceholderIconNames{QStringLiteral("wayland"), QStringLiteral("unknown")};
    if (genericPlaceholderIconNames.contains(name)) {
        const QString app = task.data(tasks::roles().AppId).toString();
        if (!app.isEmpty() && !QIcon::fromTheme(app).isNull()) {
            return app;
        }
        return name;
    }

    // AppId is the service desktop-entry or executable identity, not a
    // promise that the raw Wayland app_id is a theme icon name.
    if (name.isEmpty() || QIcon::fromTheme(name).isNull()) {
        const QString app = task.data(tasks::roles().AppId).toString();
        if (!app.isEmpty() && !QIcon::fromTheme(app).isNull()) {
            return app;
        }
    }

    return name;
}

QUrl DockModel::launcherUrl(int index) const
{
    if (const Extra extra = extraAt(index)) {
        return extra.source->launcherUrl(extra.row);
    }
    const QModelIndex idx = taskModelIndex(index);
    if (!idx.isValid()) {
        return {};
    }
    return idx.data(tasks::roles().LauncherUrlWithoutIcon).toUrl();
}

bool DockModel::isDesktopFile(const QUrl &url) const
{
    if (url.scheme() == QLatin1String("applications")) {
        return true;
    }
    if (url.isLocalFile() && url.toLocalFile().endsWith(QLatin1String(".desktop"))) {
        return true;
    }
    return false;
}

bool DockModel::isPinned(int index) const
{
    return isPinnedTask(tasks(), taskModelIndex(index));
}

bool DockModel::isRemovable(int index) const
{
    const Extra extra = extraAt(index);
    return extra ? extra.source->isRemovable() : isPinned(index);
}

QVariantList DockModel::windowIds(int index) const
{
    const QModelIndex idx = taskModelIndex(index);
    if (!idx.isValid()) {
        return {};
    }
    return idx.data(tasks::roles().WinIdList).toList();
}

QString DockModel::itemId(int index) const
{
    if (index >= 0 && index == trashIndex()) {
        return QStringLiteral("trash");
    }
    const Extra extra = extraAt(index);
    return extra ? extra.source->kind() + QLatin1Char(':') + extra.source->key(extra.row) : QString();
}

int DockModel::findItem(const QVariantList &windows, const QUrl &launcherUrl, const QString &itemId) const
{
    const int count = m_items->rowCount();
    for (int row = 0; row < count && !itemId.isEmpty(); ++row) {
        if (this->itemId(row) == itemId) {
            return row;
        }
    }
    int launcher = -1;
    int window = -1;
    for (int row = 0; row < count; ++row) {
        const QVariantList ids = windowIds(row);
        const bool shared = std::ranges::any_of(ids, [&windows](const QVariant &id) {
            return windows.contains(id);
        });
        if (shared) {
            return row;
        }
        int &candidate = ids.isEmpty() ? launcher : window;
        if (candidate < 0 && launcherUrl.isValid() && this->launcherUrl(row) == launcherUrl) {
            candidate = row;
        }
    }
    // An item without windows may have got one since.
    return launcher < 0 && windows.isEmpty() ? window : launcher;
}

int DockModel::childCount(int index) const
{
    const auto taskModel = tasks();
    const QModelIndex idx = taskModelIndex(index);
    if (!idx.isValid()) {
        return 0;
    }
    return taskModel.rowCount(idx);
}

QModelIndex DockModel::taskModelIndex(int index) const
{
    return tasks().index(m_items->taskRow(index), 0);
}

void DockModel::publishDelegateGeometry(int index, QObject *delegate)
{
    if (!delegate) {
        return;
    }

    const auto taskModel = tasks();
    const QModelIndex idx = taskModelIndex(index);
    if (!idx.isValid() || (!idx.data(tasks::roles().IsWindow).toBool() && !idx.data(tasks::roles().IsGroupParent).toBool())) {
        return;
    }

    if (m_minimized->rowCount() == 0) {
        taskModel.requestPublishDelegateGeometry(idx, QRect{}, delegate);
        return;
    }
    for (const QModelIndex &window : windowsWithoutTile(idx)) {
        taskModel.requestPublishDelegateGeometry(window, QRect{}, delegate);
    }
}

QModelIndexList DockModel::windowsWithoutTile(const QModelIndex &task) const
{
    QModelIndexList windows;
    if (const int children = tasks().rowCount(task); children > 0) {
        windows.reserve(children);
        for (int child = 0; child < children; ++child) {
            windows.append(tasks().index(child, 0, task));
        }
    } else if (task.data(tasks::roles().IsWindow).toBool()) {
        windows.append(task);
    }
    windows.removeIf([this](const QModelIndex &window) {
        return m_minimized->hasPlace(MinimizedWindows::windowId(window));
    });
    return windows;
}

void DockModel::publishTileGeometry(int index, QQuickItem *target, const QRectF &icon)
{
    if (!target || icon.isEmpty()) {
        return;
    }
    const auto publish = [this, target, &icon](const tasks::TasksModel &model, const QModelIndex &window) {
        const qreal aspect = MinimizedWindows::aspectOf(window);
        const QRectF frame = MinimizedWindows::frame(icon, aspect);
        target->setPosition(frame.topLeft());
        target->setSize(frame.size());
        model.requestPublishDelegateGeometry(window, QRect{}, target);
        m_minimized->setPublished(MinimizedWindows::windowId(window), aspect);
    };
    if (const Extra extra = extraAt(index)) {
        if (extra.source == m_minimized) {
            if (const QModelIndex window = m_minimized->windowIndex(m_minimized->key(extra.row)); window.isValid()) {
                publish(tasks::TasksModel(m_minimized->windows()), window);
            }
        }
        return;
    }
    if (const QModelIndex task = taskModelIndex(index); task.isValid()) {
        for (const QModelIndex &window : windowsWithoutTile(task)) {
            publish(tasks(), window);
        }
    }
}

QString DockModel::appName(int index) const
{
    return m_items->index(index, 0).data(tasks::roles().AppName).toString();
}

QString DockModel::appId(int index) const
{
    if (const Extra extra = extraAt(index)) {
        return extra.source->appId(extra.row);
    }
    const QModelIndex idx = taskModelIndex(index);
    if (!idx.isValid()) {
        return {};
    }
    return idx.data(tasks::roles().AppId).toString();
}

int DockModel::chatStateRevision() const
{
    return m_chatStateRevision;
}

int DockModel::chatUnreadStateForTitles(const QString &appId, const QStringList &titles)
{
    const ChatTitleAdapter adapter = chatTitleAdapterForAppId(appId);
    if (adapter == ChatTitleAdapter::None) {
        return 0;
    }
    const ChatTitleState state = chatTitleState(titles, adapter);
    if (adapter == ChatTitleAdapter::Telegram && state.unreadState == 0 && telegramTitleCount(titles) > 0) {
        return 1;
    }
    return state.unreadState;
}

int DockModel::chatMentionCountForTitles(const QString &appId, const QStringList &titles)
{
    const ChatTitleAdapter adapter = chatTitleAdapterForAppId(appId);
    if (adapter == ChatTitleAdapter::None) {
        return 0;
    }
    const ChatTitleState state = chatTitleState(titles, adapter);
    if (adapter == ChatTitleAdapter::Telegram) {
        return std::max(state.mentionCount, telegramTitleCount(titles));
    }
    return state.mentionCount;
}

int DockModel::taskChatUnreadState(int row) const
{
    return chatUnreadStateForTitles(appId(row), windowTitlesForRow(row));
}

int DockModel::taskChatMentionCount(int row) const
{
    return chatMentionCountForTitles(appId(row), windowTitlesForRow(row));
}

QStringList DockModel::windowTitlesForRow(int row) const
{
    const auto taskModel = tasks();
    const QModelIndex index = taskModelIndex(row);
    if (!index.isValid()) {
        return {};
    }

    const int childCount = taskModel.rowCount(index);
    const bool isWindow = index.data(tasks::roles().IsWindow).toBool();
    QStringList titles;
    titles.reserve(childCount + (isWindow ? 1 : 0));
    for (int child = 0; child < childCount; ++child) {
        titles.append(taskModel.index(child, 0, index).data(Qt::DisplayRole).toString());
    }
    if (isWindow) {
        titles.append(index.data(Qt::DisplayRole).toString());
    }
    return titles;
}

int DockModel::virtualDesktopMode() const
{
    return m_virtualDesktopMode;
}

void DockModel::setVirtualDesktopMode(int mode)
{
    if (m_virtualDesktopMode == mode) {
        return;
    }
    m_virtualDesktopMode = mode;
    // Mode 2 (CurrentOnly): use TasksModel built-in filter
    const bool filtered = mode == 2;
    if (filtered && m_tasksModel && !m_allTasksModel) {
        m_allTasksModel = tasks::Backend::instance().createTasksModel("groupMode: TasksModel.GroupApplications\n",
                                                                      {
                                                                          {QStringLiteral("groupInline"), false},
                                                                          {QStringLiteral("filterByVirtualDesktop"), false},
                                                                          {QStringLiteral("filterByScreen"), false},
                                                                          {QStringLiteral("filterByActivity"), false},
                                                                          {QStringLiteral("filterHidden"), false},
                                                                      },
                                                                      this);
        m_media->setAllTasks(m_allTasksModel);
        m_recent->setAllTasks(m_allTasksModel);
    }
    tasks().setProperty("filterByVirtualDesktop", filtered);
    if (m_minimized->isEnabled()) {
        tasks::TasksModel(m_minimized->windows()).setProperty("filterByVirtualDesktop", filtered);
    }
    if (!filtered && m_allTasksModel) {
        m_media->setAllTasks(nullptr);
        m_recent->setAllTasks(nullptr);
        delete std::exchange(m_allTasksModel, nullptr);
    }
    Q_EMIT virtualDesktopModeChanged();
}

QVariant DockModel::currentDesktop() const
{
    return m_virtualDesktopInfo ? m_virtualDesktopInfo->property("currentDesktop") : QVariant();
}

bool DockModel::isOnCurrentDesktop(int index) const
{
    const bool isTile = extraAt(index).source == m_minimized;
    const QModelIndex idx = isTile ? m_items->index(index, 0) : taskModelIndex(index);
    if (!idx.isValid()) {
        return true;
    }

    // Launchers (no window) are always considered "on current desktop"
    if (!isTile && !idx.data(tasks::roles().IsWindow).toBool()) {
        return true;
    }

    // Windows on all desktops are always visible
    if (idx.data(tasks::roles().IsOnAllVirtualDesktops).toBool()) {
        return true;
    }

    // Check if any of the task's desktops match the current desktop
    const QVariant currentDesktop = m_virtualDesktopInfo ? m_virtualDesktopInfo->property("currentDesktop") : QVariant();
    const QVariantList desktops = idx.data(tasks::roles().VirtualDesktops).toList();
    return desktops.contains(currentDesktop);
}

} // namespace krema
