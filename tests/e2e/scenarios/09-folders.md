# Folders and Files in the Dock

## Features
- folder-items: folders and single files the user puts into the dock, behind the running apps
- folder-popup: a folder opens as a fan, a grid or a list, with previews and subfolders
- folder-drop: files dropped on a folder are moved or copied into it

## Affected Files
- src/qml/main.qml
- src/qml/externaldrop.js
- src/qml/StackPopup.qml
- src/qml/StackFan.qml
- src/qml/StackGrid.qml
- src/qml/StackIcon.qml
- src/qml/StackMouse.qml
- src/qml/settings/ItemsPage.qml
- src/qml/settings/ItemsStage.qml
- src/qml/settings/dockitems.js
- src/shell/dockpopup.h
- src/shell/dockpopup.cpp
- src/shell/stackpopupcontroller.h
- src/shell/stackpopupcontroller.cpp
- src/shell/multidockmanager.cpp
- src/models/folderstacks.h
- src/models/folderstacks.cpp
- src/models/foldercontents.h
- src/models/foldercontents.cpp
- src/models/filepreviewprovider.h
- src/models/filepreviewprovider.cpp
- src/utils/fileid.h
- src/models/openpath.h
- src/models/openpath.cpp
- src/models/dockitemsource.h
- src/models/dockactions.cpp
- src/models/trashmanager.cpp
- src/config/krema.kcfg

Entries are kept in `DockFolders`. Without one the dock is as before, except that it takes files held at the end of the last app's icon.

---

## TC FOLD-001: A Folder Dropped Beside the Apps Stays

**Precondition:** Two pinned apps, `DockFolders` empty.

**Steps:**
1. Drag a folder from Dolphin to the right end of the last app's icon, hold it there for a second and release. Do the same with Shift held first.
2. Restart Krema.
3. Drag a file to the same place.
4. Drag a file over the middle of an app's icon, and quickly over the end of the last one.

**Expected:**
- Step 1: with Shift the folder opens with the app, as on the rest of its icon, and nothing is added. Without, a line marks the place and "Keep in Dock" shows; the folder's icon appears there and `DockFolders` holds its URL
- Step 2: the folder is still there
- Step 3: the file gets an icon of its own in front of the folder; neither was moved on the disk
- Step 4: the app's icon is marked: the drop opens the file with it, at the end of the icon too

**Verification:** AT-SPI (dock item order), `kremarc`, file system

**Automated:** `tests/appium/test_14_folders.py::test_fold001_dropped_beside_the_apps_it_stays`; `tests/qml/tst_dock_main.qml` (`test_filesGoBetweenFolders`, `test_firstFolderGoesBehindTheAppsAndBeforeTrash`, `test_lastAppGivesItsEdgeOnlyToFilesHeldThere`); `tests/unit/test_folder_stacks.cpp`

---

## TC FOLD-002: Fan, Grid, Subfolder and Back

**Precondition:** A folder with one subfolder and two files in the dock, an app window active.

**Steps:**
1. Click the folder, then click it again.
2. Click it, press Up, then Return. Press Backspace, then Escape.
3. Type the first letters of a file's name while a folder is open.
4. Remove the folder on the disk while it is open.
5. Press a file in the open folder, let another one arrive in front of it, then release.
6. Open a folder with more than 5000 files.
7. Open a folder that holds links to a folder, to a file and to nothing, and one that leads to a drive that does not answer.

**Expected:**
- Step 1: the files rise from the icon as a fan; the second click closes it and the window is active again
- Step 2: the subfolder opens in a panel with a way back; Backspace returns to the folder with the subfolder selected; Escape closes and gives the focus back
- Step 3: the file is selected
- Step 4: the popup says that the folder is not there; the icon stays in the dock
- Step 5: the pressed file opens, or nothing
- Step 6: 5000 items show, with a note that there are more and the way to the file manager
- Step 7: the popup opens at once; the link to a folder has the icon of a folder and stands among the folders, the others stand among the files

**Verification:** AT-SPI (popup entries), KWin active window

**Automated:** `tests/appium/test_14_folders.py::test_fold002_fan_grid_subfolder_and_back`; `tests/qml/tst_stack_popup.qml`; `tests/unit/test_folder_stacks.cpp`

---

## TC FOLD-003: The Popup Opens Beside the Dock on Every Edge

**Steps:**
1. For each screen edge, click the folder.

**Expected:**
- The popup is next to the icon, on the screen, and covers no dock icon
- At the top and the bottom a few files show as a fan; at the left and the right they show as a grid

**Verification:** AT-SPI and KWin geometry

**Automated:** `tests/appium/test_14_folders.py::test_fold003_opens_beside_the_dock`; `tests/qml/tst_stack_popup.qml::test_view`

---

## TC FOLD-004: Files Dropped on a Folder

**Steps:**
1. Drop a file from the same drive on the folder.
2. Drop another one with Ctrl held.
3. Drop one with Shift held, and one from a source that offers only Move.
4. Drop a file whose name is taken in the folder.
5. Right-click the folder after step 1 and choose "Undo". Repeat, but first replace the moved file by another one of that name.
6. Drag a file out of the open popup onto another folder of the dock, and onto Trash. Repeat, but replace the file by another one of that name before releasing.
7. Copy a file onto the folder with Ctrl, change the copy and choose "Undo".
8. Copy a folder with Ctrl, choose to write into the one of that name that is there, and right-click the folder.

**Expected:**
- Step 1: "Put into" and the folder's name show; the file is moved
- Step 2: "Copy to" shows; the file is copied
- Step 3: nothing happens
- Step 4: KDE asks about the name; until then both files stay as they are
- Step 5: the file is back where it was; the other file stays in the folder and a notification says why
- Step 6: the popup makes way for the drag; the file goes into that folder, or into the Trash. The other file stays, and a notification says so
- Step 7: the copy stays, and a notification says why; no question opens
- Step 8: there is no "Undo"

**Verification:** file system, the action the source was told

**Automated:** `tests/appium/test_14_folders.py::test_fold004_files_dropped_on_it_move_or_copy`; `tests/qml/tst_dock_main.qml` (`test_dropDecision`, `test_filesGoIntoTheFolderTheyAreDroppedOn`, `test_ownFilesNeedNoTransfer`, `test_ownFileReplacedDuringTheDragStays`); `tests/unit/test_folder_stacks.cpp`. Step 6: by hand

---

## TC FOLD-005: Order, View and Removal

**Precondition:** Two folders in the dock.

**Steps:**
1. Drag one over the other, then over an app.
2. In Settings, Dock Items, click a folder in the picture of the dock and choose List. Press Ctrl+Z.
3. Drag a folder off the dock, wait for "Remove" and release.
4. Drag a folder out of the picture in Settings. Press Ctrl+Z.
5. Choose "Restore Defaults" on that page.

**Expected:**
- Step 1: the folders change places; they never stand among the apps
- Step 2: the view is saved with the entry and undone as one step
- Steps 3 and 4: the folder leaves the dock and stays on the disk; Ctrl+Z in Settings brings it back
- Step 5: the folders stay in the dock, as pinned apps do

**Verification:** AT-SPI (dock item order), `kremarc`, file system

**Automated:** `tests/appium/test_14_folders.py::test_fold005_order_view_and_removal`; `tests/qml/tst_settings_items.qml` (`test_foldersAreArrangedOnTheStage`, `test_viewIsThatOfTheChosenFolder`, `test_pickedFolderIsAddedAndChosen`), `tests/qml/tst_dock_main.qml::test_draggingAFolderOffTheDockRemovesOnlyTheEntry`

---

## TC FOLD-007: Together with Minimized Windows

**Precondition:** A folder in the dock, Trash, Minimized windows and the divider before the end on, one window minimized.

**Steps:**
1. Drop a file on the picture of the window.
2. Hold a file over the folder and let the window open meanwhile. Then release.

**Expected:**
- Before step 1 the end of the dock has the folder, the window and Trash, in this order
- Step 1: the file stays in the dock, between the folder and the window
- Step 2: the folder does not move under the file; the file goes into it, and then the window leaves the end of the dock

**Verification:** AT-SPI (dock item order), file system

**Automated:** `tests/appium/test_14_folders.py::test_fold007_with_minimized_windows`; `tests/qml/tst_dock_main.qml` (`test_firstFolderGoesInFrontOfMinimizedWindows`, `test_newFolderNeverGoesBetweenMinimizedWindows`); `tests/qml/tst_settings_items.qml::test_foldersAreInFrontOfMinimizedWindows`

---

## TC FOLD-006: A Mount That Does Not Answer

**Precondition:** A folder on a network or FUSE mount in the dock.

**Steps:**
1. Stop the server, start Krema and click the folder.
2. Use the other items of the dock meanwhile.

**Expected:**
- Krema starts as fast as before; the popup shows that it waits and can be closed
- Hovering, clicking and dragging elsewhere on the dock stay smooth

**Verification:** by hand
