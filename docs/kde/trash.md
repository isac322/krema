# Trash (KIO)

Verified against the KF6 KIO headers (`KIOCore/KDirNotify`, `KIOCore/KMountPoint`,
`KIOWidgets/KIO/DeleteOrTrashJob`, `KIOGui/KIO/OpenUrlJob`), KCoreAddons
(`KDirWatch`) and KJobWidgets (`KNotificationJobUiDelegate`). The implementation
is `src/models/trashmanager.{h,cpp}`; `src/models/dockitemsmodel.{h,cpp}` puts the
item between the task rows, or last, behind the background players.

## Is the trash empty?

`trash:/` merges the home trash (`$XDG_DATA_HOME/Trash`) with one trash per
mounted volume. The dock needs a yes/no answer, not the items, so it does not keep
a `KCoreDirLister` (which holds a `KFileItem` per trashed file):

1. One `info/*.trashinfo` record with its file in the home trash means "not empty".
2. Otherwise the same question for the trash of every other mounted volume,
   read directly in a thread (`TrashManager::volumeTrash()`). Which directories
   count follows `TrashImpl::trashForMountPoint()`.

Never list `trash:/` for this. A program writes the `.trashinfo` first and moves
the file afterwards, for a large folder more than a second later. A listing in
between finds no file and deletes the `.trashinfo` (`createUDSEntry()`, KIO 6.0
to 6.33): the Trash does not show the file, and emptying it deletes the file.

Refreshes are signal driven:

| Source | Covers |
|--------|--------|
| `OrgKdeKDirNotifyInterface` `FilesAdded`, `FilesRemoved`, `FileMoved` with `trash:` URLs | every KIO client, every volume |
| `KDirWatch::addDir()` on the home trash's `info` and `files` directories | programs that do not use KIO (`gio trash`, browsers) |

## Flatpak

The Trash is not offered inside a Flatpak (`TrashManager::isAvailable()`): `ShowTrash` is ignored and
its switch is disabled. The package has no access to the user's files, and its `trash:/` would be the
sandbox's own. `org.freedesktop.portal.Trash` only has `TrashFile`, which moves one file by descriptor.
It cannot tell whether the trash is empty, open it or empty it.

## Moving to and emptying the trash

`KIO::DeleteOrTrashJob` (KF 5.100) is what Dolphin uses:

```cpp
auto *job = new KIO::DeleteOrTrashJob(urls, KIO::AskUserActionInterface::Trash,
                                      KIO::AskUserActionInterface::DefaultConfirmation, parent);
job->setUiDelegate(new PlainTextErrors); // KNotificationJobUiDelegate, but escaped
job->start();
```

- `KNotificationJobUiDelegate` puts the error into the notification body unescaped, where a file
  name can act as markup. `src/utils/plaintexterrors.h` escapes it.
- `Trash` honors the user's confirmation setting, offers permanent deletion when
  the trash is too small and records the operation in `KIO::FileUndoManager`.
- `EmptyTrash` ignores the URL list and shows KDE's own confirmation dialog.
  Use `ForceConfirmation`: `DefaultConfirmation` skips it after "Do not ask
  again" in any other KDE application (`kiorc`, `ConfirmEmptyTrash=false`).
- The job must be started explicitly and deletes itself.

## Undoing a drop

`src/models/trashundo.{h,cpp}`. Checked against `KIOWidgets/KIO/FileUndoManager` and the source of KIO 6.33.

`DeleteOrTrashJob` records itself in `KIO::FileUndoManager`, a last-in-first-out history. `undo()` moves the files
back without overwriting (`ERR_FILE_ALREADY_EXIST`). What it does not do:

- **Its URLs do not identify a file.** `trash:/0-notes.txt` is volume 0 and the stored name. After the trash was
  emptied, the next `notes.txt` gets the same URL, and `undo()` would move that one. The `.trashinfo` does not settle it:
  its time has whole seconds. `TrashUndo` takes device, inode, type, size and modification time of each file before it is
  trashed, expects them in the trash, and compares them and the `.trashinfo` before every undo.
- **The number of a volume other than home is its mount ID** and changes with every mount. `special()` command 4 of
  `kio_trash` answers with the metadata `TRASH_DIRECTORIES`, JSON of number to directory (6.0 and later). Ask before an
  undo. A drive that is away keeps its Undo. Mounted again, it can be undone as long as KIO's worker still knows it by
  the old number.
- **Each worker of `kio_trash` looks for trash directories once** and lives until it was idle for some minutes. One that
  looked before a drive got its trash does not know it. So `TrashUndo` finds the trash of a dropped file on the drive
  itself, and keeps Undo while the worker that answers does not list the drive.
- **`KIO::stat()` and listings change the trash:** `createUDSEntry()` deletes the `.trashinfo` of an entry whose file it
  cannot `lstat()`, for whatever reason. Do not use them to look whether a file is still there.
- **It follows the original path**, also through a folder that is a symbolic link by now. The canonical path, device and
  inode of the folder have to be those at the drop.
- **It forgets a command before running it.** If one file of several fails, the rest stays in the trash and cannot be
  undone any more. `TrashUndo` checks all files first and starts only if every one can go back.
- **It takes a command as a whole.** Files that change while a long undo runs are not checked again, in any KIO
  application. A check before each file would need an undo of our own beside KIO's.
- **It cannot drop a command.** While the last drop is no longer complete in the trash, there is no Undo, also not for
  the drop before it.
- **The history belongs to one process.** The object has D-Bus signals (`push`, `pop`, `lock`), but KIO 6 never emits
  them. Dolphin's Undo does not know drops on the dock, and the dock does not offer what Dolphin did.

The default `UiInterface` opens a message box; ours uses `PlainTextErrors`. The job that names the trashed URLs
(`CopyJob::copyingDone`) is a child of `DeleteOrTrashJob`, created after the confirmation. `DeleteOrTrashJob::started()`
exists only since KF 6.15, so `jobRecordingStarted()` announces it.

## Opening it

`KIO::OpenUrlJob(QUrl("trash:/"), "inode/directory")` starts the default file
manager; passing the MIME type skips the probe.

## Icons

`user-trash` and `user-trash-full` are full-color at dock sizes; the `-symbolic`
variants are the ones Plasma's widget uses in panels. Themes may lack
`user-trash-full`, so check `QIcon::hasThemeIcon()`.

## Drops

`decide()` in `src/qml/externaldrop.js` accepts or rejects a drop, while hovering
and again on release. `krema::DragFiles` finds out which files a drop on Trash means.

- **Never answer Move.** The trash job runs later and may fail, and a source that hears Move may
  delete the files itself. Preferring Copy is not enough: KWin (`datadevice.cpp`, `chooseDndAction()`)
  picks Move while Shift is held if both sides name it, and Qt accepts a drag with every action of the
  source (`QWaylandDataDevice::sendResponse()`). `DockView::keepDragCopyOnly()` therefore refuses each
  event and accepts the offer itself with `set_actions(copy, copy)`. KWin then has no Move to pick, also
  when a key is pressed over a resting pointer, which sends the dock no event. A source that offers only
  Move is refused. This holds for all drops on the dock, also without the Trash.
  `drag.accept(Qt.IgnoreAction)` accepts the event; set `accepted = false` to refuse.
- **Redeem the transfer key in the drop handler, neither earlier nor later.** An
  `application/vnd.portal.filetransfer` key often works only once, so hovering looks
  at formats, actions and keys, and never reads `DropEvent.urls` or `text/uri-list`,
  which redeem it. Once the handler returns, Dolphin ends the transfer.
  `DragFiles::release()` asks the portal (at most 250 ms) and returns false if it
  gets no answer; the drop is then refused. Looking at the files happens in another
  thread.
- **Qt 6.12.0 and 6.12.1 give the portal 10 ms.** After that, `DropEvent.urls` holds the transfer
  key, a relative URL that KIO turns into `http://<key>`. `normalizedUrls()` then takes the source's
  own list from `DragFiles::awaitUrls()` (at most 250 ms), as the later fix on Qt's 6.12 branch does.
- **The portal resolves symbolic links**, and Qt replaces the source's list with the
  portal's answer, so a dragged link looks like the file behind it. `DragFiles` acts
  on the source's own list, if the portal granted exactly those files and none was
  replaced since the drag came in. Reading that list needs private QtWayland API.
- **A drag without a transfer key is trusted**, as nothing proves that its source can access the files it
  lists. A sandboxed application can leave the key out and name any path; if the user drops that drag
  on Trash, the file goes there with the user's permissions. The platform behaves the same:
  Plasma's Trash widget (plasma-desktop 6.8.4, `applets/trash/main.qml` and `trash.cpp`) passes
  `mimeData.urls` to `DeleteOrTrashJob` if the files are writable, and Dolphin uses `KIO::DropJob`
  (KIO 6.33), whose `KUrlMimeData::urlsFromMimeData()` falls back to `text/uri-list` without a key and
  also when the portal fails. Krema refuses the drop when an advertised key cannot be redeemed.
  Requiring a key would refuse applications that do not send one.
  `wl_data_offer` does not name the source client, and `wp_security_context_v1` gives the sandbox's
  identity to the compositor only, so a drop target cannot tell a sandboxed source. The active window
  is no substitute: it is not tied to the offer. What limits the damage: the user must make the drop,
  and it only moves files to the trash, where they can be restored. If the trash is too small or missing,
  KIO asks before it deletes a file permanently, and names a single file by its path.
- Drags without a URI list are refused when they enter the dock: an editor may
  delete dragged text when it hears Move.
- **All or nothing.** Every entry must be an existing local entry, no link, and
  not in a trash directory: Dolphin's Trash view drags the stored files. KIO uses
  only `path()`, so a URL with a host is refused too.
- An external drag gives the dock no keyboard focus, and Qt's drag events carry no
  modifiers; `KModifierKeyInfo` asks KWin (`org_kde_kwin_keystate`). KWin before 6.6 gives that
  interface only to apps whose desktop file lists it in `X-KDE-Wayland-Interfaces`, and
  `KModifierKeyInfo` then reports no key as held, without an error. Ours lists it. A binary that KWin
  cannot match to the installed desktop file, such as one run from the build tree, therefore ignores
  held keys on such a KWin: the drop moves the files to the Trash, and the source still hears Copy.
- KWin 6.3 keeps the offer of the window that the pointer just left, and applies a late
  `accept(null)` from it to the drag. If that arrives after the dock has accepted, KWin cancels a
  release until the pointer moves again. The dock gets no event about it. Nothing is lost: the drop
  does nothing. KWin 6.4 deletes the old offer (`DataDeviceInterface::updateDragTarget()`).
- Start jobs and applications after the drop handler has returned (queued call). A
  nested event loop inside it lets the end of the drag free what Qt Quick still
  uses, which crashes in `deliverDragEvent()`.
