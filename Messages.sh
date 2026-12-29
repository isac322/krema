#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
#
# Extracts every i18n() text into po/krema.pot and brings po/*/krema.po up to
# date with it. Needs gettext. See po/README.md.
set -eu
cd "$(dirname "$0")"

pot=po/krema.pot
# QML is read as C++, as in KDE's own scripts: only then xgettext marks the
# texts for the check of their placeholders.
find src -name '*.cpp' -o -name '*.h' -o -name '*.qml' -o -name '*.js' | LC_ALL=C sort |
    xgettext --files-from=- --language=C++ --from-code=UTF-8 --kde \
        --package-name=krema \
        --msgid-bugs-address=https://github.com/isac322/krema/issues \
        --copyright-holder='Krema Contributors' \
        -ki18n:1 -ki18nc:1c,2 -ki18np:1,2 -ki18ncp:1c,2,3 \
        -kkli18n:1 -kkli18nc:1c,2 -kkli18np:1,2 -kkli18ncp:1c,2,3 \
        --output="$pot"

for po in po/*/krema.po; do
    [ -e "$po" ] || continue
    msgmerge --quiet --update --backup=none --no-fuzzy-matching "$po" "$pot"
    # Texts that are gone.
    msgattrib --no-obsolete --output-file="$po" "$po"
done
