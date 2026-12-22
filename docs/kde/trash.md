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
- The job must be started explicitly and deletes itself.

## Opening it

`KIO::OpenUrlJob(QUrl("trash:/"), "inode/directory")` starts the default file
manager; passing the MIME type skips the probe.

## Icons

`user-trash` and `user-trash-full` are full-color at dock sizes; the `-symbolic`
variants are the ones Plasma's widget uses in panels. Themes may lack
`user-trash-full`, so check `QIcon::hasThemeIcon()`.

## Drops

A drag is judged by its MIME formats while it moves. Reading the URLs is a
round trip to the source application (and, for sandboxed ones, the FileTransfer
portal), so it happens only on the drop. A source that
offers no Move action is refused, and the drop is answered with Copy: the job runs
later and may fail, and a source that hears "Move" may remove the files itself.
Dolphin's Trash view drags the stored files (`file:///.../Trash/files/x`); those
are refused, since trashing them again would lose their original location.
