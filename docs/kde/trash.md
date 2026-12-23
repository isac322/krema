# Trash (KIO)

Verified against the KF6 KIO headers (`KIOCore/KDirNotify`, `KIOCore/KIO/ListJob`,
`KIOWidgets/KIO/DeleteOrTrashJob`, `KIOGui/KIO/OpenUrlJob`), KCoreAddons
(`KDirWatch`) and KJobWidgets (`KNotificationJobUiDelegate`). The implementation
is `src/models/trashmanager.{h,cpp}`; `src/models/dockitemsmodel.{h,cpp}` puts the
item between the task rows.

## Is the trash empty?

`trash:/` merges the home trash (`$XDG_DATA_HOME/Trash`) with one trash per
mounted volume. The dock needs a yes/no answer, not the items, so it does not keep
a `KCoreDirLister` (which holds a `KFileItem` per trashed file):

1. One `info/*.trashinfo` record with its file in the home trash means "not empty".
2. Otherwise `KIO::listDir(QUrl("trash:/"), KIO::HideProgressInfo)` looks at every
   volume. The listing contains a `.` entry, which is not an item.

Refreshes are signal driven:

| Source | Covers |
|--------|--------|
| `OrgKdeKDirNotifyInterface` `FilesAdded`, `FilesRemoved`, `FileMoved` with `trash:` URLs | every KIO client, every volume |
| `KDirWatch::addDir()` on the home trash's `info` directory (it may not exist yet) | programs that do not use KIO (`gio trash`, browsers) |

## Moving to and emptying the trash

`KIO::DeleteOrTrashJob` (KF 5.100) is what Dolphin uses:

```cpp
auto *job = new KIO::DeleteOrTrashJob(urls, KIO::AskUserActionInterface::Trash,
                                      KIO::AskUserActionInterface::DefaultConfirmation, parent);
job->setUiDelegate(new KNotificationJobUiDelegate(KJobUiDelegate::AutoErrorHandlingEnabled));
job->start();
```

- `Trash` honors the user's confirmation setting, offers permanent deletion when
  the trash is too small and records the operation in `KIO::FileUndoManager`.
- `EmptyTrash` ignores the URL list and shows KDE's own confirmation dialog.
  Use `ForceConfirmation`: `DefaultConfirmation` skips it after "Do not ask
  again" in any other KDE application (`kiorc`, `ConfirmEmptyTrash=false`).
- The job must be started explicitly and deletes itself.

## Opening it

`KIO::OpenUrlJob(QUrl("trash:/"), "inode/directory")` starts the default file
manager; passing the MIME type skips the probe.

## Icons

`user-trash` and `user-trash-full` are full-color at dock sizes; the `-symbolic`
variants are the ones Plasma's widget uses in panels. Themes may lack
`user-trash-full`, so check `QIcon::hasThemeIcon()`.

## Drops

`decide()` in `src/qml/externaldrop.js` accepts or rejects a drop, while hovering
and again on release. `TrashManager::draggedFiles()` picks the files.

- **Never answer Move.** The trash job runs later and may fail, and a source that
  hears Move may delete the files itself. Krema answers Copy, but KWin
  (`datadevice.cpp`, `chooseDndAction()`) still picks Move when nothing else is
  offered or Shift is held, so both are refused. One gap is left: when Shift is
  first pressed over a resting pointer, no event follows in which to refuse. Krema
  then does nothing with the drop, but the source hears Move. `drag.accept(Qt.IgnoreAction)`
  accepts the event; set `accepted = false` to refuse.
- **Read the data on release only.** Hovering looks at formats, actions and keys.
  Reading asks the source application and redeems its
  `application/vnd.portal.filetransfer` key, which often works only once.
- **The portal resolves symbolic links.** With such a key Qt fills `text/uri-list`
  with the portal's files, and for a dragged link that is the file behind it. The
  list must name the same entries as the source's own one
  (`application/x-kde4-urilist` or plain text). Without the portal's answer Qt
  returns the bare key, which is no file.
- **All or nothing.** Every entry must be an existing local entry, no link, and
  not in a trash directory: Dolphin's Trash view drags the stored files. KIO uses
  only `path()`, so a URL with a host is refused too.
- An external drag gives the dock no keyboard focus, and Qt's drag events carry no
  modifiers; `KModifierKeyInfo` asks KWin (`org_kde_kwin_keystate`).
- Start jobs and applications after the drop handler has returned (queued call). A
  nested event loop inside it lets the end of the drag free what Qt Quick still
  uses, which crashes in `deliverDragEvent()`.
