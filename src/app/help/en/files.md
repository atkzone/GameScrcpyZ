Pick a phone on the Devices page and its files appear below: this computer on the left, the phone on the right. Drag files across, make folders, rename and delete.

| Part | What it is |
|---|---|
| Tab strip | One tab is one place in the phone; keep several open. |
| Path bar | Where you are; click a level to go back up. Clicking the current folder turns it into a field for typing a path, and the drawer icon beside it browses the phone. |
| Favorites bar | Pinned under the path bar once turned on, for the folders you use most. |
| List | Name, modified time and size; double-click a folder to enter it, right-click for "Download to…" and the rest. |

## The folders you go to most

The top-right "More" menu has shortcuts so you do not have to walk down the tree:

- **Android/data**: game saves and the files apps keep for themselves.
- **Android/obb**: the data packs some large games ship with.
- **Download**: what the phone's browser and chat apps downloaded.

Since Android 11 the system keeps other programs out of `Android/data`. GameScrcpy gets in through adb, so USB debugging is enough; a few phones (some Chinese ROMs in particular) block adb as well, and the page then says it cannot be read and points at the phone's own file manager. GameScrcpy only touches what you can see under `/sdcard`; it does not read system folders and never asks for root.

## Favorites

"More > Add to favorites" remembers the folder you are in. Come back to it from "More > Favorites…"; the `x` on a row forgets it.

Two switches in the same menu:

- **Show favorites at the top**: a bar under the path bar lists them side by side.
- **Remember last folder**: the next time you connect this phone, the page opens where you left off. If that folder has since been deleted, it climbs to the nearest one that still exists instead of showing an empty list.

## Tabs

Each tab remembers its own folder. "+" opens one at the current folder, the `x` on a tab closes it, and a middle click closes it too.

| Keys | What they do |
|---|---|
| <kbd>Ctrl</kbd>+<kbd>T</kbd> | New tab |
| <kbd>Ctrl</kbd>+<kbd>W</kbd> | Close the current tab |
| <kbd>Ctrl</kbd>+<kbd>Tab</kbd> | Next tab |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Tab</kbd> | Previous tab |

Twelve tabs at most. Closing the last one goes back to Phone storage rather than leaving an empty strip. Tabs belong to a phone, so another phone starts with its own.

## Two panes

"More > Split view" splits the file area in two, which makes moving between two folders of the phone easier.

- The panes sit side by side; "Stack the panes" puts one above the other.
- Drag the bar between them: as narrow as 25%, as wide as 75%. Double-click the bar to put it back in the middle.
- Each pane keeps its own tabs, folder and selection. The pane you clicked last owns <kbd>Ctrl</kbd>+<kbd>T</kbd> and the other tab keys.
- While the split is off the second pane does not read any folder, so nothing is spent on it.

> [!TIP]
> Dragging from one pane to the other copies inside the phone: the files never pass through this computer, and they land in the folder that pane is showing. Dropping outside the window, on Explorer for instance, downloads them. Panes showing two different phones refuse the drop, and the menu says why.

## Dropping

- Dropping on a **folder row** puts the files in that subfolder; dropping on the empty space puts them in the folder the pane is showing.
- **Within one pane a drop moves; from one pane to the other it copies** -- tidying up and carrying a copy over are two different things.
- Hold <kbd>Ctrl</kbd> to force a copy and <kbd>Shift</kbd> to force a move. With both held it copies, because a copy cannot lose anything.
- Dropping outside the window, on Explorer, still downloads: that side wants a copy of its own.
- A drag let go where nothing wants it drops the temporary copies made for dragging out, so nothing is left behind.

## Keys

Every action in the file manager has a key, and the right-click menu prints it beside the action. The last entry in that menu, "Change shortcut keys…", records a new one in place: change, clear and restore all live in that dialog.

## Finding a file in a folder

A folder with a thousand files needs a way to narrow it down. <kbd>Ctrl</kbd>+<kbd>F</kbd> opens a filter box: the list narrows as you type, keeping the rows whose name contains those letters, ignoring case. Folders are filtered the same way.

- The filter only narrows this pane's list; it does not change the folder. Opening another folder clears it, so a new folder never comes up empty for no visible reason.
- The count above the list becomes "3 of 9" (the second pane of a split has no title row, so it does not show that count).
- Selecting, deleting and copying only ever touch rows you can see: changing the words drops the selection rather than leave files selected out of sight.
- <kbd>Esc</kbd> clears the words first; pressing it again clears the selection.

## Ordering the list

The three column heads are buttons. Clicking one orders the folder by it; clicking it again turns the order around, and the caret beside it points at the direction it now reads in.

- **Name** reads A to Z, the way a folder starts. Numbers inside names are compared as numbers, so `IMG_9` comes before `IMG_10`.
- **Modified** reads newest first, and **Size** largest first, because those are the two questions people actually ask of them.
- Folders always stay on top, whichever column is chosen: a folder's size is not a size, and its date is the date of the last thing put inside it.
- The filter and the order work together; narrowing the list does not change what it is ordered by.
- The order is one setting for the phone, remembered with the tabs, so both panes read the same way and it survives a restart.

## Uploading and downloading

- Drag a file from this computer into the phone side to upload; drag it out to download.
- "Upload…" takes files or a whole folder, and a folder arrives with its levels intact.
- The transfers panel sits under the list with a progress bar per file; finished ones can be cleared and running ones cancelled one by one.

## Deleting

Select and press <kbd>Delete</kbd>, or right-click and choose "Delete…". It asks once and says it cannot be undone; a folder goes with everything inside it. There is no recycle bin here.
