# Folders in the Dock (KIO, inotify)

Verified against the KF 6 headers and a running KWin 6.8 session, partly with a FUSE
file system that stops answering. Krema uses it in `src/models/foldercontents.cpp`,
`folderstacks.cpp`, `filepreviewprovider.cpp` and `openpath.cpp`.

## A mount that does not answer

- Any `stat()` on it blocks. `KCoreDirLister` and `KDirWatch` look the folder up in the
  calling thread, so a dock that used them would stand still. Krema reads and watches
  with plain calls inside `offThread()`; `inotify_add_watch()` blocks as well and
  belongs there, while reading the events does not.
- `offThread()` allows 8 threads. A stuck one never returns, so every user of it limits
  how many it can lose: two per folder, two for the icons of all entries, and one for
  each file that is clicked, dragged or dropped (`offThreadOnce()`). A folder that
  files are dropped on is looked at first and by itself, so it holds one, too.
- Left open: a FUSE mount that answers `stat()` but stalls on `access(W_OK)` passes the
  check of the destination, and then holds a thread for each different file dropped on it.
- `KIO::OpenUrlJob` with a MIME type does not have to look at the file. Ask for the type
  in another thread first; its answer also proves that the mount is alive.
- On an overlay file system (containers, live systems, our CI) a file can have another
  `st_dev` than its folder, and a rename still works. Compare folders, and ask
  `STATX_ATTR_MOUNT_ROOT` whether something is mounted on a file.
- `KFileSystemType::fileSystemType()` tells disks from network mounts. `Fuse` can be both
  (NTFS-3G, sshfs), so it counts as slow: no previews, types by name only.
- `statx()` with `AT_SYMLINK_NOFOLLOW | AT_NO_AUTOMOUNT | AT_STATX_DONT_SYNC` describes the
  entries of a folder without asking what is mounted on them or behind a link.
  `QDirIterator` and `KIO::iconNameForUrl()` can follow both, the latter to read a folder's
  own `.directory`, so it is asked only for folders on the same device. What a link leads
  to is looked up when it is opened.
- `KIO::iconNameForUrl()` returns what `Icon=` says in `.directory` or a `.desktop` file,
  which can be the path of an image. `QIcon::fromTheme()` and `Kirigami.Icon` then load
  that file in the calling process: a dead mount or a pipe there stops the dock.
  `themeIconFor()` passes on theme names only.
- `QFile::decodeName()` reads every invalid UTF-8 byte as the same character, so two files
  can get one name, and neither can be opened by it. Krema leaves them out.
- An `int` model of a `Repeater` creates all delegates again when it changes, which cancels
  a press; a model of rows keeps them.
- A thread that waits for a FUSE server keeps the process in the table after it has
  quit, until the server answers. Its windows and D-Bus names are gone at once.

## Opening

- `OpenUrlJob::setShowOpenOrExecuteDialog()` asks unless the user chose "always run" for
  scripts in Dolphin (`behaviourOnLaunch` in kiorc), which counts here too.

## Previews

- `KIO::PreviewJob` belongs to the GUI thread, a `QQuickImageResponse` is created in
  another one: move it. `cancel()` comes from that thread too, and `finished()` has to
  follow all the same.
- The plugins the user chose in Dolphin are in the group `PreviewSettings` of
  kdeglobals, which `KSharedConfig::openConfig()` includes. Without the entry Dolphin
  uses `PreviewJob::defaultPlugins()`; the job itself would use only three.

## Moving, copying, undo

- `KIO::move()` and `KIO::copy()` without `Overwrite` ask when a name is taken, through
  the delegate that KIOWidgets installs.
- `KIO::FileUndoManager` keeps its history per process: Dolphin cannot undo a drop on the
  dock. `currentCommandSerialNumber()` identifies the latest job once its `result` has
  been delivered to the manager, which connects first (`recordCopyJob()`).
  Compare it with the one before: a job of which everything was skipped succeeds and
  records nothing. If only some files were skipped, the others can be undone.
- Undo goes by name: of a move it takes back whatever has the name by then, and it deletes
  copied links without a look. Only for copied files it compares the time and asks. So
  Krema notes inode and time of birth of each file in `copyingDone()` and
  `copyingLinkDone()`, and checks them before an undo. A rename keeps both, which proves
  that a moved file is the one that was dropped. A copy must also have the time it had.
  KIO's own question about that (`copiedFileWasModified()`) would open in the middle of
  the undo, which then goes on by name: `PlainTextUndo` ends the undo there instead.
- `copyingDone()` of a directory comes for one that KIO made and for one that was there
  and got the files, and undo removes both when they are empty. One that KIO made was born
  after the step before it; with any other, no undo is offered. One that another program
  makes at that moment looks the same: then an undo removes it, but only when it is
  empty, as KIO uses `rmdir()` there and never deletes what is inside.
- KIO compares the time of a copy in seconds: it could do so in milliseconds, but neither
  its copy nor its undo asks for them (6.33). No undo is offered on a disk that did not
  keep the time that exactly, such as FAT with its steps of two seconds.
- A disk that tells no time of birth uses inode numbers again unnoticed: no undo there.
  For a drag out of the popup the inode has to do.
- If a move merged folders, or the folder is not on a local disk, no undo is offered.
- KIO moves file by file and asks at the first name that is taken: canceled there, the
  files before it are moved already, and KIO records nothing to undo (observed with KF
  6.33). Dolphin does the same.
- While KDE's question about a name is open, the files that follow are known by URL only:
  if one is replaced meanwhile, the other file is moved. Krema notices and offers no undo.
- An application in a sandbox can offer a plain URL list without a portal key, and so name
  a file that it cannot read. The file moves if the user drops it on a folder, as in
  Dolphin and Plasma.
- The errors of KIO's delegate are message boxes that take a file name for markup.
  `showErrorInPlainText()` leaves the delegate its questions and shows the error itself.

## Qt Quick

- A `GridView` with `reuseItems` whose model is set to null and back showed entries over the
  rows of others (Qt 6.12.1): a click opened another file than the one it named.
- The highlight color of `Kirigami.Theme` is dim in a window without the focus, as the dock
  is during a drag. `focusColor` keeps its strength.
