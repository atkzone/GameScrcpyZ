#pragma once

#include "FolderSyncPlan.h"
#include "FolderSyncScan.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

namespace gs::app {

// The plan says what to do; this file does it. The two are kept apart because the plan is a table
// lookup that can be reasoned about, while a run touches real files on two machines and can fail,
// stall on a locked file, or be cancelled half way. Everything a run produces ends up in a report the
// UI shows and the log file keeps.

// How one planned step turned out. `Done` means the step was carried out or needed nothing doing.
enum class SyncOutcome : std::uint8_t {
    Done,
    Skipped,   // the direction or the delete policy said no, or the run was already cancelled
    Failed,    // the transfer or the file operation refused
    Locked,    // the file is open elsewhere; the next run will try again
    Cancelled, // the user stopped the run before this step
};

[[nodiscard]] QString syncOutcomeName(SyncOutcome outcome);
[[nodiscard]] SyncOutcome parseSyncOutcome(const QString& text);

struct SyncRunItem {
    QString rel;
    SyncAction action = SyncAction::None;
    SyncReason reason = SyncReason::Unchanged;
    SyncOutcome outcome = SyncOutcome::Done;
    // A sentence for the report: why it failed, what was skipped, which attribute could not be set.
    QString detail;
    // The data arrived but the mode or the mtime could not be carried over. Not a failure, but the
    // report says so rather than pretending the file is fully in step.
    bool attributeSkipped = false;

    friend bool operator==(const SyncRunItem&, const SyncRunItem&) = default;
};

// What a run needs from the phones. Handed over as functions so a test can stand in for adb: no unit
// test may need a device, and the run itself then has one obvious seam. Every call returns an empty
// string on success and a readable reason otherwise.
//
// The first block talks to the right-hand phone. When the left side is a phone too (phone-to-phone
// sync), the `*Left` block talks to that phone: `pushLeft`/`pullLeft` have the same local/remote
// argument order as their right-side twins, and `stagingRoot` names a local folder the run may use
// to pull one phone's file down before pushing it up to the other.
struct SyncTransport {
    std::function<QString(const QString& localPath, const QString& remotePath, std::stop_token stop)> push;
    std::function<QString(const QString& remotePath, const QString& localPath, std::stop_token stop)> pull;
    // chmod and touch after a push: `adb push` carries neither.
    std::function<QString(const QString& command)> shell;
    std::function<QString(const QString& remoteFolder)> makeRemoteFolder;
    std::function<QString(const QString& remotePath)> removeRemote;
    std::function<QString(const QString& from, const QString& to)> renameRemote;

    // Left-hand phone, used only when the pair's left endpoint is a phone.
    std::function<QString(const QString& localPath, const QString& remotePath, std::stop_token stop)> pushLeft;
    std::function<QString(const QString& remotePath, const QString& localPath, std::stop_token stop)> pullLeft;
    std::function<QString(const QString& command)> shellLeft;
    std::function<QString(const QString& remoteFolder)> makeLeftFolder;
    std::function<QString(const QString& remotePath)> removeLeft;
    std::function<QString(const QString& from, const QString& to)> renameLeft;
    std::filesystem::path stagingRoot;

    [[nodiscard]] bool complete() const noexcept;
    [[nodiscard]] bool completeLeft() const noexcept;
};

struct SyncRunContext {
    SyncPair pair;
    // Both listings that the plan was made from. A run reads its modes and mtimes from here instead
    // of asking again: a second listing could already disagree with the plan.
    SyncTree local;
    SyncTree remote;
    std::filesystem::path localRoot;
    std::int64_t now = 0;
    // How often a file another program has open is tried again before it is reported as locked. Zero
    // means give up at once, which is what a user who set it to zero asked for.
    int lockRetries = 3;
    // When true, a run parks the copy it is about to overwrite before doing so (see
    // `parkLocalVersion`), and `keepVersions` is how many per file stay before the oldest go.
    bool versioning = false;
    int keepVersions = 5;
};

struct SyncRunResult {
    std::vector<SyncRunItem> items;
    bool cancelled = false;
    // Set when the run never started properly (a missing local folder, an incomplete transport).
    // Per-file trouble lives in the items instead.
    QString problem;

    [[nodiscard]] bool ok() const noexcept { return problem.isEmpty(); }
};

// Counts what actually happened, which is not what the plan predicted: a step can turn out locked.
[[nodiscard]] SyncCounts countSyncItems(const std::vector<SyncRunItem>& items);

// Carries out every actionable step. Folders are created before their children and removed after
// them; folder attributes are set last, because writing a child moves the folder's mtime. A failing
// file does not stop the run: it is recorded and the next file is tried. Cancelling stops between
// files and marks the rest `Cancelled`.
[[nodiscard]] SyncRunResult executeSyncPlan(const SyncRunContext& context, const std::vector<SyncStep>& steps,
                                            const SyncTransport& transport, std::stop_token stop = {});

// The phone keeps a trash of its own beside the folder it synced; a deletion travelling up moves the
// phone's copy there. Sweeping it needs a listing and one removal per day folder, so both come in the
// same way the run's do. A folder that this program did not name is never removed.
struct SyncTrashSweep {
    QStringList removed; // day folders that are gone now
    // The first reason a removal refused, or why the listing failed. Empty when the trash was read
    // and swept. Two folders can fail for different reasons; the report needs one line, so the first
    // one is kept and the count of removed days still tells the rest of the story.
    QString problem;

    [[nodiscard]] bool ok() const noexcept { return problem.isEmpty(); }
};

// `keepDays <= 0` means the user asked for the trash to stay, so nothing is read at all: a listing on
// a phone costs a round trip even when the answer would be "nothing to do".
[[nodiscard]] SyncTrashSweep sweepRemoteSyncTrash(const QString& trashRoot, int keepDays, std::int64_t now,
                                                  const SyncLister& lister, const SyncTransport& transport);

// A report that keeps the plan's story: what was attempted, why, and how it ended.
inline constexpr int kMostReportItems = 2000;

struct SyncReport {
    QString pairId;
    QString pairName;
    std::int64_t startedAt = 0;
    std::int64_t finishedAt = 0;
    SyncCounts counts;
    std::vector<SyncRunItem> items;
    // True when the run produced more lines than the report keeps; the counts stay complete.
    bool truncated = false;
    QString problem;
    // Housekeeping that touched the phone rather than this computer: the day folders taken out of its
    // trash, and why the sweep stopped if it did. A run that leaves these empty says nothing about it,
    // which is what a user who never set a quarantine window expects to see.
    QStringList trashedDays;
    QString trashProblem;

    friend bool operator==(const SyncReport&, const SyncReport&) = default;
};

[[nodiscard]] SyncReport makeSyncReport(const SyncPair& pair, std::int64_t startedAt, const SyncRunResult& result,
                                        std::int64_t finishedAt, int mostItems = kMostReportItems);

[[nodiscard]] QByteArray writeSyncReport(const SyncReport& report);
[[nodiscard]] std::optional<SyncReport> parseSyncReport(const QByteArray& json, QString* problem);

// `<pairId>-<yyyyMMdd-HHmmss>.json`, with anything that could climb out of the folder replaced, so a
// hand-written pair id cannot choose where the log lands.
[[nodiscard]] QString syncReportFileName(const QString& pairId, std::int64_t when);
// Written beside the target and renamed into place; the folder is made if it is not there.
[[nodiscard]] bool saveSyncReport(const std::filesystem::path& logFolder, const SyncReport& report,
                                  QString* problem = nullptr);
// Newest first. Used by the sync page to offer the last run without opening the report by hand.
[[nodiscard]] QStringList listSyncReports(const std::filesystem::path& logFolder, const QString& pairId);
// Deletes every report of a pair beyond the newest `keep`. One report per run adds up quietly, and a
// folder that grows without a limit is the kind of thing nobody notices until it is large.
[[nodiscard]] int pruneSyncReports(const std::filesystem::path& logFolder, const QString& pairId, int keep);

}
