#pragma once

#include "FolderSyncPlan.h"

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <map>
#include <optional>

namespace gs::app {

// What one path looked like on both sides when the last run finished with it. Keeping the two sides
// apart is what makes "the local file changed" answerable: a single merged entry would compare the
// phone against this computer instead of against the last agreement.
struct SyncBaselineEntry {
    SyncEntry local;
    SyncEntry remote;
    std::int64_t syncedAt = 0;

    friend bool operator==(const SyncBaselineEntry&, const SyncBaselineEntry&) = default;
};

struct FolderSyncState {
    QString pairId;
    std::int64_t generatedAt = 0;
    std::map<QString, SyncBaselineEntry> entries;

    friend bool operator==(const FolderSyncState&, const FolderSyncState&) = default;
};

// A baseline this big is already a phone's whole storage; anything larger is a broken file, not work
// to be done.
inline constexpr qsizetype kMostStateBytes = 64 * 1024 * 1024;
inline constexpr int kMostBaselineEntries = 200000;

// A damaged or foreign file yields an empty baseline plus a `problem`: the next run then treats every
// file as new on both sides, which produces conflicts rather than deletions, so nothing is lost.
[[nodiscard]] FolderSyncState parseFolderSyncState(const QByteArray& json, QString* problem,
                                                   int mostEntries = kMostBaselineEntries);
[[nodiscard]] QByteArray writeFolderSyncState(const FolderSyncState& state);
// A missing file is an empty baseline and no problem: that is the first run of a pair.
[[nodiscard]] FolderSyncState loadFolderSyncState(const std::filesystem::path& file, QString* problem,
                                                  int mostEntries = kMostBaselineEntries);
[[nodiscard]] bool saveFolderSyncState(const std::filesystem::path& file, const FolderSyncState& state);

[[nodiscard]] SyncTree baselineLocalTree(const FolderSyncState& state);
[[nodiscard]] SyncTree baselineRemoteTree(const FolderSyncState& state);

// Folds one finished step into the baseline. A conflict and a skip leave the old entry alone, so the
// next run sees the same disagreement until somebody decides; a deletion drops the entry, because
// there is nothing left to compare against.
void recordSynced(FolderSyncState& state, SyncAction action, const QString& rel,
                  const std::optional<SyncEntry>& local, const std::optional<SyncEntry>& remote,
                  std::int64_t now);

// The state file for one pair. Anything that could climb out of the state folder is replaced, so a
// hand-written pair id cannot choose where the file lands.
[[nodiscard]] QString syncStateFileName(const QString& pairId);

}
