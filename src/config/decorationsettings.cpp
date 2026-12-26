// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#include "decorations.h"
#include "krema.h"

#include <KConfigGroup>

#include <QtQml>

using namespace Qt::StringLiterals;

namespace krema
{

DecorationSet *createDecorations(KremaSettings *settings)
{
    auto *decorations = new DecorationSet(settings);
    const auto bind = [settings](Decoration *decoration, auto read, auto write, auto stored) {
        decoration->setSpec((settings->*read)());
        // Replaces what the parser dropped.
        (settings->*write)(decoration->spec());
        QObject::connect(settings, stored, decoration, [settings, decoration, read] {
            decoration->setSpec((settings->*read)());
        });
        QObject::connect(decoration, &Decoration::changed, settings, [settings, decoration, write] {
            (settings->*write)(decoration->spec());
        });
    };
    bind(decorations->windows(), &KremaSettings::windowDecoration, &KremaSettings::setWindowDecoration, &KremaSettings::WindowDecorationChanged);
    bind(decorations->badge(), &KremaSettings::badgeDecoration, &KremaSettings::setBadgeDecoration, &KremaSettings::BadgeDecorationChanged);
    bind(decorations->status(), &KremaSettings::statusDecoration, &KremaSettings::setStatusDecoration, &KremaSettings::StatusDecorationChanged);
    bind(decorations->progress(), &KremaSettings::progressDecoration, &KremaSettings::setProgressDecoration, &KremaSettings::ProgressDecorationChanged);
    bind(decorations->audio(), &KremaSettings::audioDecoration, &KremaSettings::setAudioDecoration, &KremaSettings::AudioDecorationChanged);
    return decorations;
}

void registerDecorations(DecorationSet *decorations)
{
    constexpr auto uri = "com.bhyoo.krema";
    qmlRegisterUncreatableType<Decoration>(uri, 1, 0, "Decoration", u"Part of a DecorationSet"_s);
    qmlRegisterType<DecorationSet>(uri, 1, 0, "DecorationSet");
    qmlRegisterSingletonType<DecorationSet>(uri, 1, 0, "Decorations", [decorations](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(decorations, QQmlEngine::CppOwnership);
        return decorations;
    });
}

DecorationSet *registerDecorations(KremaSettings *settings)
{
    auto *decorations = createDecorations(settings);
    registerDecorations(decorations);
    return decorations;
}

bool migrateDecorationSettings(KremaSettings *settings)
{
    KConfigGroup group = settings->config()->group(u"General"_s);
    const QString indicatorKey = u"RunningIndicator"_s;
    const QString displayKey = u"BadgeDisplayMode"_s;
    const QString positionKey = u"BadgePosition"_s;
    const QString accentKey = u"BadgeUseAccentColor"_s;
    const QString colorKey = u"BadgeCustomColor"_s;
    const QString audioKey = u"AudioIndicator"_s;
    // An empty look is not stored, so its absence does not tell whether the
    // settings were taken over before. The old keys stay for older versions,
    // whose later changes to them must not come back here: a configuration
    // without any of them counts as taken over, too.
    const QString doneKey = u"DecorationsMigrated"_s;
    if (group.readEntry(doneKey, false)) {
        return false;
    }
    group.writeEntry(doneKey, true);

    // A look that is already stored in the new form wins.
    const DecorationSet looks;
    if (!group.hasKey(u"WindowDecoration"_s) && group.readEntry(indicatorKey, 0) == 1) {
        looks.windows()->setStyle(Decoration::Number);
        settings->setWindowDecoration(looks.windows()->spec());
    }
    if (!group.hasKey(u"BadgeDecoration"_s)) {
        auto *badge = looks.badge();
        const int display = group.readEntry(displayKey, 0);
        // "Off" kept the dot of an application that calls for attention.
        badge->setStyle(display == 1 ? Decoration::Dot : display == 2 ? Decoration::Urgent : Decoration::Number);
        const int position = group.readEntry(positionKey, 0);
        badge->setSlot(position == 1 ? Decoration::TopLeft : position == 2 ? Decoration::Auto : Decoration::TopRight);
        if (!group.readEntry(accentKey, true)) {
            badge->setBackgroundColor(group.readEntry(colorKey, u"#e93a40"_s));
        }
        settings->setBadgeDecoration(badge->spec());
    }
    if (!group.hasKey(u"StatusDecoration"_s) && group.readEntry(displayKey, 0) == 2) {
        looks.status()->setStyle(Decoration::Urgent);
        settings->setStatusDecoration(looks.status()->spec());
    }
    if (!group.hasKey(u"AudioDecoration"_s) && !group.readEntry(audioKey, true)) {
        looks.audio()->setShown(false);
        settings->setAudioDecoration(looks.audio()->spec());
    }
    return true;
}

} // namespace krema
