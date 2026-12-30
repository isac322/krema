# Translations

Krema uses [KI18n](https://api.kde.org/ki18n-index.html), KDE's translation framework. The language follows **System Settings > Region & Language**, unless another one is chosen in Krema's **Settings > About**. A text without a translation is shown in English.

- `krema.pot`: every text of Krema, extracted from the source.
- `<language>/krema.po`: the translation, for example `ko/krema.po` or `pt_BR/krema.po`.
- The texts of the app launcher and the software center are translated in `src/com.bhyoo.krema.desktop.in`, `src/com.bhyoo.krema.autostart.desktop.in` and `src/com.bhyoo.krema.metainfo.xml`.

## Levels

Each translation states how well it is checked. **Settings > About** shows it to the user, and the table in the main [README](../README.md#languages) lists all of them.

| Level | Meaning |
|---|---|
| `maintained` | The maintainer of Krema speaks the language, has checked the texts in the app and checks new ones |
| `reviewed` | A native speaker has checked the texts |
| `machine` | Translated by AI; no native speaker has checked it |

The level is the translation of the message `source` in the `.po` file (its context starts with "NOT SHOWN, level of this translation"). Raise it to `reviewed` in the pull request in which you, as a native speaker, have checked the whole file, and change the row in the main README with it.

## Check a translation

Native speakers are very welcome: the `machine` translations wait for someone who reads them with a trained ear.

1. Choose the language in **Settings > About** and restart Krema with the button there.
2. Go through the pages of Settings, the right-click menus and the previews of the dock.
3. Correct what reads wrong as described below, or [open an issue](https://github.com/isac322/krema/issues/new?template=translation.yml) with your corrections. If nothing is wrong, say that too.

## Correct a translation

Edit `<language>/krema.po` with [Lokalize](https://apps.kde.org/lokalize/), [Poedit](https://poedit.net/) or a text editor and open a pull request. If you would rather not touch the file, [open an issue](https://github.com/isac322/krema/issues/new?template=translation.yml) with the text and your suggestion.

To see your change, build and install Krema and choose the language in **Settings > About**.

## Add a language

```sh
mkdir po/sv
msginit --locale=sv --input=po/krema.pot --output-file=po/sv/krema.po
```

Translate the file, set the level, and add the language to the table in the main README. Run CMake again so that it finds the new file.

## After changing texts in the source

`./Messages.sh` extracts the texts again and updates every `.po` file. Then fill in the new messages. Run it before a release at the latest.

`python3 scripts/check_translations.py` (also the test `krema_translations`) checks the files: valid syntax, placeholders, a level, and the row in the main README.
