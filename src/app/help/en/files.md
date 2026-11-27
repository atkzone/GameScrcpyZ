Pick a phone on the Devices page and its files appear below: this computer on the left, the phone on the right. Drag files across, make folders, rename and delete.

| Part | What it is |
|---|---|
| Tab strip | One tab is one place in the phone; keep several open. |
| Path bar | Where you are; click a level to go back up. |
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
> Dragging from one pane to the other exports to this computer rather than moving inside the phone. To move a file on the phone, download it first and upload it to the folder you want.

## Uploading and downloading

- Drag a file from this computer into the phone side to upload; drag it out to download.
- "Upload…" takes files or a whole folder, and a folder arrives with its levels intact.
- The transfers panel sits under the list with a progress bar per file; finished ones can be cleared and running ones cancelled one by one.

## Deleting

Select and press <kbd>Delete</kbd>, or right-click and choose "Delete…". It asks once and says it cannot be undone; a folder goes with everything inside it. There is no recycle bin here.
