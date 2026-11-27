#pragma once

#include "FolderSync.h"

#include <cstdint>
#include <vector>

namespace gs::app {

// What the plan says to do with one path. The names follow the manual's decision table (9.4) so a
// report line can be read next to the table without translating in one's head.
enum class SyncAction : std::uint8_t {
    None,            // the two sides already agree
    Adopt,           // both sides hold the same file but the baseline never heard of it
    Push,            // copy this computer's file to the phone
    Pull,            // copy the phone's file here
    Conflict,        // two versions, both kept: the local one keeps its name
    QuarantineLocal, // move this computer's copy into the sync folder's trash
    DeleteLocal,     // delete this computer's copy outright
    TrashRemote,     // move the phone's copy into its trash folder
    DeleteRemote,    // delete the phone's copy outright
    Forget,          // both sides are gone; drop the baseline entry
    Skipped,         // the pair's direction or delete policy said no
};

// Why the action was chosen. Kept apart from the action because a report wants to say "skipped,
// one-way up" and because two tables rows can share an action but not a story.
enum class SyncReason : std::uint8_t {
    Unchanged,
    NewLocal,
    NewRemote,
    SameContent,
    BothNew,
    ChangedLocal,
    ChangedRemote,
    BothChanged,
    DeletedLocal,
    DeletedRemote,
    DeletedBoth,
    RemoteChangedLocalDeleted,
    LocalChangedRemoteDeleted,
    OneWayUp,
    OneWayDown,
    DeletesKept,
};

struct SyncStep {
    QString rel;
    SyncAction action = SyncAction::None;
    SyncReason reason = SyncReason::Unchanged;

    friend bool operator==(const SyncStep&, const SyncStep&) = default;
};

// adb rounds mtimes to the whole second on push, so a file synced a moment ago would look changed on
// every following run without a slack (manual K5).
inline constexpr std::int64_t kSyncMtimeSlack = 2;

// Same size, same kind, and mtime within the slack. Contents are never read: this is what keeps a
// scan cheap enough to run on every folder.
[[nodiscard]] bool syncEntriesAgree(const SyncEntry& one, const SyncEntry& other,
                                    std::int64_t slack = kSyncMtimeSlack);

[[nodiscard]] QString syncActionName(SyncAction action);
[[nodiscard]] QString syncReasonName(SyncReason reason);

// `a.png` + `remote` + 1764260000 -> `a.png.sync-conflict-remote-20261127-221530.png`. The suffix
// goes before the extension so a picture still opens as a picture. Times are UTC, so two computers
// name the same copy the same way.
[[nodiscard]] QString syncConflictName(const QString& rel, const QString& from, std::int64_t when);

struct SyncPlanOptions {
    std::int64_t mtimeSlack = kSyncMtimeSlack;
};

// The three-way comparison of 9.4: baseline, this computer, the phone. `baselineLocal` and
// `baselineRemote` are the two halves of the last successful sync; the plan needs both because
// "changed" is only meaningful per side.
//
// Two rows of the table are deliberately not called conflicts: when one side deleted and the other
// changed (rows 10 and 12) only one version still exists, so the surviving one is pulled or pushed
// back and the reason says why. A conflict copy is only made when there really are two versions
// (rows 4 and 8).
//
// One-way pairs keep protecting data: a changed-everywhere file is still a conflict, while the
// actions the direction forbids are reported as skipped rather than silently dropped.
[[nodiscard]] std::vector<SyncStep> planFolderSync(const SyncPair& pair, const SyncTree& baselineLocal,
                                                   const SyncTree& baselineRemote, const SyncTree& local,
                                                   const SyncTree& remote, SyncPlanOptions options = {});

// What the report shows on top. Locked and failed need a run, so the plan leaves them at zero.
struct SyncCounts {
    int addedUp = 0;
    int addedDown = 0;
    int updatedUp = 0;
    int updatedDown = 0;
    int deletedLocal = 0;
    int deletedRemote = 0;
    int conflicts = 0;
    int locked = 0;
    int failed = 0;
    int skipped = 0;

    friend bool operator==(const SyncCounts&, const SyncCounts&) = default;
};

[[nodiscard]] SyncCounts countSyncSteps(const std::vector<SyncStep>& steps);

}
