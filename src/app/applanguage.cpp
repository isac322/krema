// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "applanguage.h"

#include <KConfig>
#include <KConfigGroup>
#include <KLocalizedString>

#include <QCollator>
#include <QCoreApplication>
#include <QEvent>
#include <QStandardPaths>
#include <QTranslator>

#include <algorithm>

namespace krema::AppLanguage
{

namespace
{

const QString &originalCode()
{
    static const QString code = QStringLiteral("en_US");
    return code;
}

QString &chosenLanguage()
{
    static QString language;
    return language;
}

/// Kirigami's texts in the chosen language.
class KirigamiTranslator : public QTranslator
{
public:
    KirigamiTranslator(const QString &language, QObject *parent)
        : QTranslator(parent)
        , m_isOriginal(language == originalCode())
    {
        // The English file has the plural forms only.
        const QString directory = m_isOriginal ? QStringLiteral("en") : language;
        const QString path =
            QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("locale/%1/LC_MESSAGES/libkirigami6_qt.qm").arg(directory));
        if (!path.isEmpty()) {
            (void)load(path);
        }
    }

    [[nodiscard]] bool isEmpty() const override
    {
        return !m_isOriginal && QTranslator::isEmpty();
    }

    [[nodiscard]] QString translate(const char *context, const char *sourceText, const char *disambiguation, int n) const override
    {
        const QString text = QTranslator::translate(context, sourceText, disambiguation, n);
        // Otherwise the translator of Plasma's language would be asked.
        return text.isNull() && m_isOriginal && n < 0 ? QString::fromUtf8(sourceText) : text;
    }

private:
    bool m_isOriginal;
};

} // namespace

void applyStored()
{
    // Not KremaSettings: its shared configuration belongs to the application.
    const KConfig config(QStringLiteral("kremarc"), KConfig::NoGlobals);
    const QString language = config.group(QStringLiteral("General")).readEntry("Language", QString());
    if (!language.isEmpty() && KLocalizedString::isApplicationTranslatedInto(language)) {
        chosenLanguage() = language;
        KLocalizedString::setLanguages({language});
    }
}

QString chosen()
{
    return chosenLanguage();
}

QString current()
{
    const QStringList languages = KLocalizedString::languages();
    const auto used = std::ranges::find_if(languages, &KLocalizedString::isApplicationTranslatedInto);
    return used == languages.end() ? originalCode() : *used;
}

QList<Translation> available()
{
    QList<Translation> translations;
    const QSet<QString> codes = KLocalizedString::availableApplicationTranslations();
    for (const QString &code : codes) {
        // The same texts as in AboutPage.qml.
        const auto in = [&code](const KLocalizedString &text) {
            return text.withLanguages({code}).toString();
        };
        const QString level = in(ki18nc("NOT SHOWN, level of this translation: maintained, reviewed or machine, see po/README.md", "source"));
        if (code == originalCode() || level != QLatin1String("source")) {
            translations.append({code, in(ki18nc("the name of your language, in your language", "English")), level});
        }
    }
    std::ranges::sort(translations, QCollator(), &Translation::name);
    return translations;
}

void applyToKirigami()
{
    if (chosenLanguage().isEmpty()) {
        return;
    }
    static QTranslator *translator = nullptr;
    if (translator) {
        return;
    }
    // Qt asks the translator installed last first. QML loads Kirigami in a thread
    // of its own, from where its translator is only queued for this one.
    QCoreApplication::sendPostedEvents(QCoreApplication::instance(), QEvent::MetaCall);
    translator = new KirigamiTranslator(chosenLanguage(), QCoreApplication::instance());
    QCoreApplication::installTranslator(translator);
}

} // namespace krema::AppLanguage
