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

/// Whether the chosen language is another one than that of Plasma.
bool &differsFromPlasma()
{
    static bool differs = false;
    return differs;
}

/// Kirigami's texts in the chosen language. It answers for every text that Qt
/// translates: one without a translation is shown in English, like Krema's own,
/// and not in the language of Plasma.
class KirigamiTranslator : public QTranslator
{
public:
    KirigamiTranslator(const QString &language, QObject *parent)
        : QTranslator(parent)
    {
        // The English file has the plural forms only.
        const QString directory = language == originalCode() ? QStringLiteral("en") : language;
        const QString path =
            QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("locale/%1/LC_MESSAGES/libkirigami6_qt.qm").arg(directory));
        if (!path.isEmpty()) {
            (void)load(path);
        }
    }

    [[nodiscard]] bool isEmpty() const override
    {
        return false;
    }

    [[nodiscard]] QString translate(const char *context, const char *sourceText, const char *disambiguation, int n) const override
    {
        const QString text = QTranslator::translate(context, sourceText, disambiguation, n);
        // Otherwise the translator of Plasma's language would be asked.
        return text.isNull() && n < 0 ? QString::fromUtf8(sourceText) : text;
    }
};

} // namespace

void applyStored()
{
    // Not KremaSettings: its shared configuration belongs to the application.
    const KConfig config(QStringLiteral("kremarc"), KConfig::NoGlobals);
    const QString language = config.group(QStringLiteral("General")).readEntry("Language", QString());
    if (!language.isEmpty() && KLocalizedString::isApplicationTranslatedInto(language)) {
        chosenLanguage() = language;
        // Plasma's may be one that Krema is not translated into. It can name a
        // country, an encoding or a variant, as in "de_AT.UTF-8" for "de".
        const QString plasma = KLocalizedString::languages().value(0);
        differsFromPlasma() = !plasma.startsWith(language) || (plasma.size() > language.size() && plasma.at(language.size()).isLetter());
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
    if (!differsFromPlasma()) {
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
