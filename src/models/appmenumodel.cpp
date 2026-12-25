// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "appmenumodel.h"

#include <KApplicationTrader>
#include <KLocalizedString>
#include <KServiceGroup>
#include <KSycoca>

#include <QCollator>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <limits>
#include <numeric>

namespace krema
{

namespace
{

/// Trailing consonants and compound vowels of composed Hangul as the letters
/// they are typed with. An input method moves letters between syllables while
/// composing: "곗" on the way to "계산", "고" on the way to "과".
QStringView hangulLetters(QChar jamo)
{
    // U+1161..U+1175, medial vowels
    static constexpr const char16_t *vowels[] = {
        u"",
        u"",
        u"",
        u"",
        u"",
        u"",
        u"",
        u"",
        u"",
        u"\u1169\u1161",
        u"\u1169\u1162",
        u"\u1169\u1175",
        u"",
        u"",
        u"\u116e\u1165",
        u"\u116e\u1166",
        u"\u116e\u1175",
        u"",
        u"",
        u"\u1173\u1175",
        u"",
    };
    // U+11A8..U+11C2, final consonants
    static constexpr const char16_t *finals[] = {
        u"\u1100",       u"\u1101",       u"\u1100\u1109", u"\u1102",       u"\u1102\u110c", u"\u1102\u1112", u"\u1103", u"\u1105", u"\u1105\u1100",
        u"\u1105\u1106", u"\u1105\u1107", u"\u1105\u1109", u"\u1105\u1110", u"\u1105\u1111", u"\u1105\u1112", u"\u1106", u"\u1107", u"\u1107\u1109",
        u"\u1109",       u"\u110a",       u"\u110b",       u"\u110c",       u"\u110e",       u"\u110f",       u"\u1110", u"\u1111", u"\u1112",
    };
    const char16_t c = jamo.unicode();
    if (c >= 0x1161 && c <= 0x1175) {
        return vowels[c - 0x1161];
    }
    if (c >= 0x11a8 && c <= 0x11c2) {
        return finals[c - 0x11a8];
    }
    return {};
}

/// Case- and accent-insensitive form of @p text, Hangul as typed letters.
QString foldForSearch(const QString &text)
{
    const QString decomposed = text.normalized(QString::NormalizationForm_KD).toCaseFolded();
    QString folded;
    folded.reserve(decomposed.size());
    for (const QChar c : decomposed) {
        if (c.category() == QChar::Mark_NonSpacing) {
            continue;
        }
        if (const QStringView letters = hangulLetters(c); !letters.isEmpty()) {
            folded += letters;
        } else {
            folded += c;
        }
    }
    return folded;
}

bool startsWord(const QString &text, const QString &token)
{
    for (qsizetype at = text.indexOf(token); at >= 0; at = text.indexOf(token, at + 1)) {
        if (at == 0 || !text.at(at - 1).isLetterOrNumber()) {
            return true;
        }
    }
    return false;
}

/// Menu ids of the applications in @p group and its subgroups.
void collectMenuIds(const KServiceGroup::Ptr &group, KServiceGroup::EntriesOptions options, QSet<QString> &menuIds)
{
    const auto services = group->serviceEntries(options);
    for (const KService::Ptr &service : services) {
        menuIds.insert(service->menuId());
    }
    const auto subgroups = group->groupEntries(options);
    for (const KServiceGroup::Ptr &subgroup : subgroups) {
        collectMenuIds(subgroup, options, menuIds);
    }
}

} // namespace

AppCatalogue::AppCatalogue()
{
    connect(KSycoca::self(), &KSycoca::databaseChanged, this, [this]() {
        m_loaded = false;
        if (m_openMenus > 0) {
            ensureLoaded();
        }
    });
}

std::shared_ptr<AppCatalogue> AppCatalogue::acquire()
{
    static std::weak_ptr<AppCatalogue> shared;
    auto catalogue = shared.lock();
    if (!catalogue) {
        catalogue = std::make_shared<AppCatalogue>();
        shared = catalogue;
    }
    return catalogue;
}

void AppCatalogue::ensureLoaded()
{
    if (m_loaded) {
        return;
    }
    m_loaded = true;
    Q_EMIT aboutToReload();
    load();
    Q_EMIT reloaded();
}

void AppCatalogue::addOpenMenu()
{
    ++m_openMenus;
}

void AppCatalogue::removeOpenMenu()
{
    --m_openMenus;
}

const QList<AppCatalogue::App> &AppCatalogue::apps() const
{
    return m_apps;
}

const QList<AppCatalogue::Category> &AppCatalogue::categories() const
{
    return m_categories;
}

void AppCatalogue::load()
{
    KService::List services = KApplicationTrader::query([](const KService::Ptr &service) {
        return !service->noDisplay() && !service->exec().isEmpty() && !service->menuId().isEmpty();
    });

    // Applications the user removed from the menu (KMenuEdit) are only left in
    // hidden groups. Everything else the trader knows is offered, also when no
    // category claims it.
    QSet<QString> visible;
    QSet<QString> hidden;
    QList<std::pair<Category, QSet<QString>>> groups;
    if (const KServiceGroup::Ptr root = KServiceGroup::root()) {
        const auto topGroups = root->groupEntries(KServiceGroup::SortEntries);
        for (const KServiceGroup::Ptr &group : topGroups) {
            if (group->noDisplay()) {
                collectMenuIds(group, KServiceGroup::NoOptions, hidden);
                continue;
            }
            QSet<QString> menuIds;
            collectMenuIds(group, KServiceGroup::ExcludeNoDisplay, menuIds);
            visible.unite(menuIds);
            groups.append({Category{group->caption(), group->icon(), {}}, std::move(menuIds)});
        }
        const auto rootServices = root->serviceEntries(KServiceGroup::ExcludeNoDisplay);
        for (const KService::Ptr &service : rootServices) {
            visible.insert(service->menuId());
        }
    }
    hidden.subtract(visible);

    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::ranges::sort(services, [&collator](const KService::Ptr &a, const KService::Ptr &b) {
        const int order = collator.compare(a->name(), b->name());
        return order != 0 ? order < 0 : a->menuId() < b->menuId();
    });

    m_apps.clear();
    m_apps.reserve(services.size());
    for (const KService::Ptr &service : std::as_const(services)) {
        if (hidden.contains(service->menuId())) {
            continue;
        }
        const QString keywords = QStringList{service->genericName(), service->keywords().join(QLatin1Char(' ')), service->comment()}.join(QLatin1Char(' '));
        const QString executable = QFileInfo(service->exec().section(QLatin1Char(' '), 0, 0)).fileName();
        m_apps.append({service,
                       foldForSearch(service->name()),
                       foldForSearch(keywords),
                       foldForSearch(QStringList{service->desktopEntryName(), executable, service->untranslatedName()}.join(QLatin1Char(' ')))});
    }

    m_categories.clear();
    Category all{i18nc("@item:inlistbox all applications in the app menu", "All Applications"), QStringLiteral("applications-all"), {}};
    all.apps.resize(m_apps.size());
    std::iota(all.apps.begin(), all.apps.end(), 0);
    m_categories.append(std::move(all));
    for (auto &[category, menuIds] : groups) {
        for (int i = 0; i < m_apps.size(); ++i) {
            if (menuIds.contains(m_apps.at(i).service->menuId())) {
                category.apps.append(i);
            }
        }
        if (!category.apps.isEmpty()) {
            m_categories.append(std::move(category));
        }
    }
}

AppMenuModel::AppMenuModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_catalogue(AppCatalogue::acquire())
{
    m_rows = matchingApps(); // another menu may have loaded the catalogue
    connect(m_catalogue.get(), &AppCatalogue::aboutToReload, this, &AppMenuModel::beginResetModel);
    connect(m_catalogue.get(), &AppCatalogue::reloaded, this, [this]() {
        const auto &categories = m_catalogue->categories();
        const auto current = std::ranges::find(categories, m_categoryName, &AppCatalogue::Category::name);
        const int category = current == categories.end() ? 0 : static_cast<int>(current - categories.begin());
        const bool categoryMoved = category != m_category;
        m_category = category;
        m_rows = matchingApps();
        endResetModel();
        Q_EMIT categoriesChanged();
        if (categoryMoved) {
            Q_EMIT categoryChanged();
        }
        Q_EMIT countChanged();
    });
}

AppMenuModel::~AppMenuModel()
{
    setActive(false);
}

void AppMenuModel::ensureLoaded()
{
    m_catalogue->ensureLoaded();
}

void AppMenuModel::setActive(bool active)
{
    if (active == m_active) {
        return;
    }
    m_active = active;
    if (active) {
        m_catalogue->addOpenMenu();
    } else {
        m_catalogue->removeOpenMenu();
    }
}

int AppMenuModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant AppMenuModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const KService::Ptr &service = m_catalogue->apps().at(m_rows.at(index.row())).service;
    switch (role) {
    case Qt::DisplayRole:
        return service->name();
    case IconNameRole:
        return service->icon();
    case DescriptionRole:
        return service->genericName().isEmpty() ? service->comment() : service->genericName();
    default:
        return {};
    }
}

QHash<int, QByteArray> AppMenuModel::roleNames() const
{
    return {
        {Qt::DisplayRole, QByteArrayLiteral("display")},
        {IconNameRole, QByteArrayLiteral("iconName")},
        {DescriptionRole, QByteArrayLiteral("description")},
    };
}

QVariantList AppMenuModel::categories() const
{
    QVariantList list;
    list.reserve(m_catalogue->categories().size());
    for (const AppCatalogue::Category &category : m_catalogue->categories()) {
        list.append(QVariantMap{{QStringLiteral("name"), category.name}, {QStringLiteral("icon"), category.icon}});
    }
    return list;
}

int AppMenuModel::category() const
{
    return m_category;
}

void AppMenuModel::setCategory(int category)
{
    if (category == m_category || category < 0 || category >= m_catalogue->categories().size()) {
        return;
    }
    m_category = category;
    m_categoryName = m_catalogue->categories().at(category).name;
    Q_EMIT categoryChanged();
    updateRows();
}

QString AppMenuModel::searchText() const
{
    return m_searchText;
}

void AppMenuModel::setSearchText(const QString &text)
{
    if (text == m_searchText) {
        return;
    }
    m_searchText = text;
    Q_EMIT searchTextChanged();
    updateRows();
}

KService::Ptr AppMenuModel::service(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_catalogue->apps().at(m_rows.at(row)).service : KService::Ptr();
}

void AppMenuModel::updateRows()
{
    QList<int> rows = matchingApps();
    if (rows == m_rows) {
        return;
    }
    beginResetModel();
    m_rows = std::move(rows);
    endResetModel();
    Q_EMIT countChanged();
}

QList<int> AppMenuModel::matchingApps() const
{
    const QStringList tokens = foldForSearch(m_searchText).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (tokens.isEmpty()) {
        return m_category < m_catalogue->categories().size() ? m_catalogue->categories().at(m_category).apps : QList<int>();
    }

    // Every word must match; the application ranks by its weakest word.
    constexpr int noMatch = std::numeric_limits<int>::max();
    const auto rank = [&tokens](const AppCatalogue::App &app) {
        int worst = 0;
        for (const QString &token : tokens) {
            const int score = app.name.startsWith(token) ? 0
                : startsWord(app.name, token)            ? 1
                : app.name.contains(token)               ? 2
                : startsWord(app.identity, token)        ? 3
                : startsWord(app.keywords, token)        ? 4
                                                         : noMatch;
            worst = std::max(worst, score);
        }
        return worst;
    };

    QList<std::pair<int, int>> ranked; // rank, app: ties keep the name order
    for (int i = 0; i < m_catalogue->apps().size(); ++i) {
        if (const int score = rank(m_catalogue->apps().at(i)); score != noMatch) {
            ranked.append({score, i});
        }
    }
    std::ranges::sort(ranked);
    QList<int> rows;
    rows.reserve(ranked.size());
    for (const auto &entry : std::as_const(ranked)) {
        rows.append(entry.second);
    }
    return rows;
}

} // namespace krema
