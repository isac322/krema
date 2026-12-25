// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

#include <KService>
#include <QAbstractListModel>
#include <QStringList>
#include <QVariantList>

#include <memory>

namespace krema
{

/**
 * The installed applications and their categories, shared by the menus of all
 * docks.
 *
 * Applications come from KApplicationTrader (menu-visible ones only), their
 * categories from the desktop's application menu (KServiceGroup).
 *
 * Nothing is read until ensureLoaded(). After that the catalogue follows
 * KSycoca: at once while a menu is open, otherwise with the next
 * ensureLoaded().
 */
class AppCatalogue : public QObject
{
    Q_OBJECT

public:
    struct App {
        KService::Ptr service;
        // Folded for matching (see foldForSearch() in the source file)
        QString name;
        QString keywords; // generic name, keywords and comment
        QString identity; // desktop file name, executable and untranslated name
    };
    struct Category {
        QString name;
        QString icon;
        QList<int> apps; // indices into apps(), ascending (name order)
    };

    AppCatalogue();

    /// The one catalogue, alive while a menu holds it.
    [[nodiscard]] static std::shared_ptr<AppCatalogue> acquire();

    /// Read the applications if that has not happened yet or they changed since.
    void ensureLoaded();

    /// Every open menu counts: application changes apply at once while there is one.
    void addOpenMenu();
    void removeOpenMenu();

    [[nodiscard]] const QList<App> &apps() const;
    /// Index 0 holds all applications. Empty before the first load.
    [[nodiscard]] const QList<Category> &categories() const;

Q_SIGNALS:
    /// Indices into apps() and categories() stop being valid.
    void aboutToReload();
    void reloaded();

private:
    void load();

    QList<App> m_apps; // sorted by name
    QList<Category> m_categories;
    int m_openMenus = 0;
    bool m_loaded = false;
};

/**
 * Applications listed by one app menu.
 *
 * Rows are the applications of the current category in name order or, while a
 * search text is set, the matches among all applications, best match first.
 * Category and search belong to this menu, the applications to AppCatalogue.
 */
class AppMenuModel : public QAbstractListModel
{
    Q_OBJECT

    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    /// Category names and icons ({name, icon}); index 0 holds all applications.
    Q_PROPERTY(QVariantList categories READ categories NOTIFY categoriesChanged)
    Q_PROPERTY(int category READ category WRITE setCategory NOTIFY categoryChanged)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)

public:
    enum Role {
        IconNameRole = Qt::UserRole + 1,
        DescriptionRole,
    };

    explicit AppMenuModel(QObject *parent = nullptr);

    ~AppMenuModel() override;

    /// Read the applications if that has not happened yet or they changed since.
    void ensureLoaded();
    /// Whether application changes are applied immediately (the menu is open).
    void setActive(bool active);

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QVariantList categories() const;
    [[nodiscard]] int category() const;
    void setCategory(int category);
    [[nodiscard]] QString searchText() const;
    void setSearchText(const QString &text);

    /// The application at @p row, null when out of range.
    [[nodiscard]] KService::Ptr service(int row) const;

Q_SIGNALS:
    void countChanged();
    void categoriesChanged();
    void categoryChanged();
    void searchTextChanged();

private:
    void updateRows();
    [[nodiscard]] QList<int> matchingApps() const;

    std::shared_ptr<AppCatalogue> m_catalogue;
    QList<int> m_rows; // indices into the catalogue's applications
    QString m_searchText;
    QString m_categoryName; // finds the category again after a reload
    int m_category = 0;
    bool m_active = false;
};

} // namespace krema
