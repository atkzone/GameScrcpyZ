The "Sync" page keeps one folder on this computer and one folder on the phone in step. Screenshots, recordings, saves and your own material live happily on both sides.

One pair is one phone, one folder here and one folder there.

## Making a pair

Choose "Add pair" at the top right, then:

- **Phone**: only phones that are already connected are listed, and a pair belongs to one phone.
- **Folder on this computer**: choose a folder here.
- **Folder on the phone**: type the path, such as `/sdcard/DCIM/Screenshots`. It has to be under `/sdcard`.
- **Name**: optional; the folder's own name is used when left empty.

The same phone with the same two folders is not added twice.

You can also start from the files page: browse into the folder on the phone and choose
"Sync this folder…" from the "⋯" menu. The phone and its folder are filled in already; the only
question left is which folder here to keep in step with.

## The plan comes first

"Sync this pair" no longer copies anything straight away. It opens the **plan board**: this computer's folder on the left, the phone's on the right, and one column between them saying what would happen to that row. The board is the pair's sync list -- the run happens after the table has been read line by line.

- The four counts on top (copy, delete, conflict, same) are also filters: click one to see only those rows, click it again to see everything. Filtering changes what is on screen, never the plan.
- Clicking a row's action changes that one file: copy to the phone, copy here, delete both copies, or leave it to the plan.
- Hold <kbd>Ctrl</kbd> to add rows, <kbd>Shift</kbd> to take a run of them, then "Set them to..." gives the whole selection one action. Rows the action cannot mean stay as they were, and the board says how many it left alone.
- The list has a scroll bar, so a long plan can be dragged through.
- Nothing is copied or removed until "Run this plan"; "Back" changes nothing.

## Running it

- Tick the pairs on the left and choose "Sync selected"; they run **one after another**, never at once. Tick all of them to run everything.
- For one pair only, select it and choose "Sync this pair" in the details. It opens the plan board first (see below), so nothing is copied until you have looked.
- "Include in Sync all" decides whether the capsule button in the mirror window picks this pair up; a pair switched off there still runs when you tick it by hand.
- "Stop" ends the pair in flight only; the ones behind it still run.
- Choosing Sync again for a pair that is running does nothing.

When it finishes the details show counts and every line:

| Count | What it means |
|---|---|
| Up | New on the phone, or a newer version was sent there. |
| Down | New here, or a newer version came back. |
| Deleted | Entries removed on both sides. |
| Conflicts | Changed on both sides; both copies are kept. |
| Failed | This one did not go through; the line below says why. |
| Locked | Another program has the file open; it was retried and skipped this time. |

Each line names one file, what was done and how it ended. A run longer than 2000 lines keeps the first 2000; the counts above still cover everything.

With a quarantine window set, the run also clears the phone's outdated days, and one line under the counts says how many day folders went. When one of them refuses, that line becomes the reason instead; the sync's own result is unaffected.

A pair that has run keeps its history: the "Past runs" list above the lines swaps the details over to
an earlier run. The last twenty are kept; the options at the top right change that.

## Options

The gear at the top right holds three numbers, all of them taking effect at once:

| Option | Default | What it does |
|---|---|---|
| Reports kept for each pair | 20 | Older reports are deleted after the next sync, newest kept. |
| Tries before a file open elsewhere is skipped | 3 | The wait doubles each time, starting at 0.2 seconds. "Once, no waiting" reports the file as locked at once. |
| Days the quarantine keeps deleted files | Until removed by hand | With a number set, every sync also clears the days that fell out of the window. |

Both sides are cleaned: after every run the days outside the window go from this computer's quarantine and from the phone's. The report says how many day folders went from the phone, and why when one of them refused.

## Conflicts

When both sides changed the same file, both copies stay:

- The phone's version lands here with `.sync-conflict-remote-<time>` added to its name, so `note.txt` becomes `note.sync-conflict-remote-20261127-221530.txt`.
- This computer's version goes back to the phone under the original name.

The next run does not argue about the same file again. Keep the copy you want and delete the other.

## Deleting

This is sync, not mirroring. A deleted file does not vanish from the other side; it moves into a quarantine folder on that side — here if the other side is this computer, on the phone if the other side is the phone:

```
<folder here>\.gamescrcpy-sync\trash\<date>\<the old relative path>
<folder on the phone>/.gamescrcpy-sync/trash/<date>/<the old relative path>
```

Empty it yourself once you are sure. Nothing is deleted automatically unless a number of days is set in the options. So when a file seems to be missing after a sync, look in the quarantine first, not in the recycle bin.

## What gets synced

- Everything, by default. The `.gamescrcpy-sync` folder is always left out, so the quarantine and the lock never sync.
- Only size and modified time are compared, with a two-second slack, and file contents are never read; that keeps a scan of large files quick.
- A folder is followed 32 levels down and up to 200,000 entries; past that it stops and says so rather than grinding on.
- Permissions and modified times travel with the file. A failed attribute is noted and does not count as a failed file.

## The button in the mirror window

While mirroring, the status capsule at the bottom right ends with a sync icon, shown only when **this phone has a pair that is switched on**. One click runs every pair of this phone and reports back in a toast. For the line-by-line result, use the Sync page.

## Where the report goes

Each run writes a report under `%APPDATA%\GameScrcpy\folder-sync\logs\`, named after the pair and the time it started; the portable build keeps it in `data` next to the program. `folder-sync.json` holds the pairs and the options, and the folder next to it holds the baselines. Deleting a baseline makes the next run look at both sides afresh, at the cost of copying once more.
