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

`src/qml/externaldrop.js` `decide()` is the one place that accepts or rejects a
drop, both while hovering and on release.

- **The source must never hear "Move".** The trash job runs later and may fail,
  and a source that hears Move may delete the files itself. A preferred Copy is
  not enough: QtWayland offers every action the source supports, and KWin
  (`datadevice.cpp`, `chooseDndAction()`) picks Move when Shift is held or
  nothing else is possible. `krema::dragoffer::limitToCopy()` takes Move out of
  the offer, so KWin cannot choose it. A Move-only source is refused.
- `drag.accept(Qt.IgnoreAction)` still accepts the event. Set
  `accepted = false` to refuse.
- **Only files the portal vouches for are trashed.** The source's
  `application/vnd.portal.filetransfer` key is redeemed with
  `org.freedesktop.portal.FileTransfer.RetrieveFiles`
  (`krema::dragoffer::portalFiles()`). `QMimeData::urls()` cannot be trusted
  here: Qt waits 10 ms for the portal and then silently returns other data of
  the source, even the key itself as a URL.
- **The portal resolves symbolic links.** For a dragged link, Qt's sources make
  it return the file behind the link. The answer must therefore name the same
  files as the source's own `text/uri-list`, read past Qt with
  `krema::dragoffer::uriList()`. Dragged links are refused.
- **Ctrl means copy**, so Trash refuses it. An external drag gives the dock no
  keyboard focus, and Qt's drag events carry no modifiers;
  `KModifierKeyInfo` asks KWin (`org_kde_kwin_keystate`).
- Start jobs and applications after the drop handler has returned (queued
  call). A nested event loop inside it lets the end of the drag free what Qt
  Quick still uses, which crashes in `deliverDragEvent()`.
- KIO's trash worker uses only `path()`: `file://other-host/x` would trash the
  local `/x`. Only URLs without an authority are taken.
- A resting pointer sends no event when items move under it, so the acceptance
  is withdrawn (`refuse()`) and the release tests the position again.
- Dolphin's Trash view drags the stored files (`file:///.../Trash/files/x`);
  those are refused, since trashing them again would lose their original
  location.
