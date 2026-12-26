#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <vector>

namespace gs::app {

// Folder sync keeps two folders equal. Either side is either a folder on this computer or a folder
// on a phone; the left side can also be a phone, which gives phone-to-phone sync. The name is spelled
// out everywhere because the program already uses "sync" for something else: SyncGroups runs one
// action on several phones at once. Confusing the two in code or in a settings file would be easy
// and expensive, so the manual (chapter 9) fixes the names.

// Which machine an endpoint lives on. The right endpoint is always a phone; the left endpoint is
// either this computer or a second phone.
enum class SyncEndpointKind : std::uint8_t { Local, Phone };

[[nodiscard]] QString syncEndpointKindName(SyncEndpointKind kind);

// One side of a pair: a local folder (path is an absolute path with '/' separators) or a folder on a
// phone (serial names the device, path is /sdcard/... on it).
struct SyncEndpoint {
    SyncEndpointKind kind = SyncEndpointKind::Local;
    QString serial; // phone serial when kind == Phone, empty otherwise
    QString path;

    friend bool operator==(const SyncEndpoint&, const SyncEndpoint&) = default;
};

enum class SyncDirection : std::uint8_t { TwoWay, Up, Down };
enum class SyncDeletePolicy : std::uint8_t {
    Quarantine, // a deletion on one side moves the other side's copy into the sync folder's trash
    Propagate,  // a deletion is carried out on the other side as it is
    Keep,       // deletions are only reported, nothing is removed
};

// What a run does with a file both sides changed. `KeepBoth` is what every pair did before this
// setting existed: both copies stay, the phone's one is renamed as `*.sync-conflict-remote-*`. The
// three "wins" policies are the SyncBackPro-style answer: decide once, per pair, instead of looking
// at every conflicting row.
enum class SyncConflictPolicy : std::uint8_t {
    KeepBoth,   // leave both, the phone's copy renamed
    LocalWins,  // this computer's copy overwrites the phone's
    RemoteWins, // the phone's copy overwrites this computer's
    NewerWins,  // whichever copy was modified last wins; a tie stays a conflict
};

// Unknown spellings fall back to the safe reading: both ways, quarantine, keep both.
[[nodiscard]] SyncDirection parseSyncDirection(const QString& text);
[[nodiscard]] SyncDeletePolicy parseSyncDeletePolicy(const QString& text);
[[nodiscard]] SyncConflictPolicy parseSyncConflictPolicy(const QString& text);
[[nodiscard]] QString syncDirectionName(SyncDirection direction);
[[nodiscard]] QString syncDeletePolicyName(SyncDeletePolicy policy);
[[nodiscard]] QString syncConflictPolicyName(SyncConflictPolicy policy);

// One file or folder as either side lists it. `mtime` counts seconds since the epoch because that is
// all adb reports; `mode` is POSIX permissions in decimal, 420 being 0644.
struct SyncEntry {
    std::int64_t size = 0;
    std::int64_t mtime = 0;
    std::int32_t mode = 0;
    bool directory = false;

    friend bool operator==(const SyncEntry&, const SyncEntry&) = default;
};

// A folder listing keyed by the path relative to the pair's root, always with '/' separators and
// never with a leading one. Both sides are described the same way, which is what makes the three-way
// comparison in FolderSyncPlan a table lookup instead of two special cases.
using SyncTree = std::map<QString, SyncEntry>;

// Longer than any sane folder name plus the folders above it. Anything past this is dropped by the
// state reader rather than kept and written back.
inline constexpr qsizetype kMostSyncRel = 1024;

// Both roots are handed back cleaned, so ".../DCIM" and ".../DCIM/" from two different writers compare
// equal and a pair is never opened twice over one spelling difference.
[[nodiscard]] std::optional<QString> cleanSyncRemoteRoot(const QString& path);
[[nodiscard]] std::optional<QString> cleanSyncLocalRoot(const QString& path);

// The one pattern that matches everything. A pair carrying it alone is what the page shows as an
// empty "Only sync" field, and an empty include list means the same thing to syncPathWanted.
inline const QString kEverythingPattern = QStringLiteral("**");
// One sync pair: which folder on the left, which folder on the right, and how far to bend.
struct SyncPair {
    QString id;
    QString name;
    // Left folder: this computer or a phone. The right folder is always a phone folder.
    SyncEndpoint left;
    SyncEndpoint right{SyncEndpointKind::Phone, QString(), QString()};
    SyncDirection direction = SyncDirection::TwoWay;
    bool enabled = true;
    bool preserveAttributes = true;
    SyncDeletePolicy deletePolicy = SyncDeletePolicy::Quarantine;
    // Decided once for the pair; a single row can still be overridden on the preview screen.
    SyncConflictPolicy conflictPolicy = SyncConflictPolicy::KeepBoth;
    // What stays behind, a line per rule in .gitignore syntax: `#` comments, `!` puts something back,
    // a leading `/` pins a rule to the pair's root, a trailing `/` is a folder and everything under
    // it, `**` crosses folders. Empty means everything travels.
    QStringList ignore;
    std::int64_t lastRunAt = 0;

    friend bool operator==(const SyncPair&, const SyncPair&) = default;
};

// A stable spelling of both endpoints, used to keep two pairs from pointing at the same place.
[[nodiscard]] QString syncPairPlaceKey(const SyncPair& pair);
// Whether the pair touches this phone on either side: a phone-to-phone pair belongs to both phones.
[[nodiscard]] bool syncPairTouchesPhone(const SyncPair& pair, const QString& serial);

// `**` crosses folders, `*` and `?` stop at a separator. A pattern without '/' is compared with the
// file name alone, so "*.tmp" catches temporary files wherever they sit, which is what people mean.
[[nodiscard]] bool syncPatternMatches(const QString& pattern, const QString& path);

// One line of a .gitignore, read. `pattern` is what is left after the decoration below.
struct GitIgnoreRule {
    QString pattern;
    bool negated = false;       // a leading '!' puts the match back
    bool anchored = false;      // a leading '/' pins the rule to the pair's root
    bool directoryOnly = false; // a trailing '/' is about folders, and everything under them
};

// Reads one rule per line. Blank lines and lines starting with '#' are skipped, a backslash escapes a
// leading '#' or '!', and anything past kMostSyncFilters rules or kMostSyncPattern characters is
// dropped: a rule list long enough to hold a whole file is a mistake, not a policy.
[[nodiscard]] std::vector<GitIgnoreRule> parseGitIgnoreRules(const QString& text);
[[nodiscard]] std::vector<GitIgnoreRule> parseGitIgnoreRules(const QStringList& lines);
// The rules back as lines, which is what the pair stores and the field shows.
[[nodiscard]] QStringList gitIgnoreLines(const std::vector<GitIgnoreRule>& rules);
[[nodiscard]] QString gitIgnoreText(const std::vector<GitIgnoreRule>& rules);

// Whether one rule speaks about this path. It does not know about the rules before it, so it answers
// only "this line matches", which is what makes the order below easy to reason about.
[[nodiscard]] bool gitIgnoreRuleMatches(const GitIgnoreRule& rule, const QString& rel, bool isDirectory);

// Whether the rules leave this path behind. The last rule that speaks wins, the way git reads them,
// and a folder that is left behind takes everything under it with it -- which is also why the scan
// can stop walking there instead of asking about every file below.
[[nodiscard]] bool gitIgnoreMatches(const std::vector<GitIgnoreRule>& rules, const QString& rel,
                                    bool isDirectory);
// The same question for a path whose folder has already been cleared, which is the case the scan
// asks about: it never walks into a folder that is behind an ignore rule.
[[nodiscard]] bool syncPathWanted(const QString& rel, const std::vector<GitIgnoreRule>& rules,
                                  bool isDirectory);

// A pattern longer than this is a pasted file name, not a rule; a pair carrying more than the limit
// is one somebody emptied an ignore file into.
inline constexpr qsizetype kMostSyncPattern = 260;
inline constexpr int kMostSyncFilters = 40;

// The rules a pair stores, cleaned: one per line, trimmed, no blanks, nothing longer than
// kMostSyncPattern, at most kMostSyncFilters. Nothing is refused outright: the field is redrawn from
// what was stored, so what the user sees is what the next run will use.
[[nodiscard]] QStringList cleanGitIgnoreLines(const QStringList& lines);
// The sync folder's own bookkeeping never travels, and neither does its run lock.
[[nodiscard]] bool syncPathIgnored(const QString& rel);

// One thing inside a folder of a pair, as the picker shows it. `rel` is the path below the pair's
// root, which is what a rule is made from.
struct SyncSubentry {
    QString name;
    QString rel;
    bool directory = false;
    std::int64_t bytes = 0;
};

// What sits directly inside `rel` below `root`, folders first and then by name, at most `most` of
// them. A path that climbs out of the root returns nothing: a rule made from it would never match a
// file, and the picker would be showing folders the pair does not cover. Links are left out because
// the scan does not follow them either.
[[nodiscard]] std::vector<SyncSubentry> listSyncSubentries(const std::filesystem::path& root, const QString& rel,
                                                           std::size_t most);

// The rules with one chosen subfolder or file left behind: a folder by `rel/`, which is the folder
// and everything under it, and a file by `rel`. A list that is already full, or already carries the
// line, comes back unchanged.
[[nodiscard]] QStringList gitIgnoreWithEntry(const QStringList& current, const QString& rel, bool directory);

// The rules that keep only the chosen subfolder or file: everything ignored, then the path and its
// contents put back. This is the three lines git needs for the same thing, because a folder that is
// ignored cannot be walked into to find the exception below it.
[[nodiscard]] QStringList gitIgnoreOnlyEntry(const QStringList& current, const QString& rel, bool directory);

// The rules with one line taken back off.
[[nodiscard]] QStringList gitIgnoreWithoutEntry(const QStringList& current, const QString& line);

// The knobs that belong to the feature rather than to one pair, and that a user may actually want to
// change: how much history to keep, how patient to be with a file another program has open, and how
// long the quarantine keeps what a deletion moved aside. They live in folder-sync.json, beside the
// pairs, because splitting one feature's state across two files is how the two drift apart.
inline constexpr int kMostKeptReports = 200;
inline constexpr int kMostLockRetries = 10;
inline constexpr int kMostQuarantineDays = 3650;
// How far two copies' modification times may drift and still be the same file. adb reports whole
// seconds and a phone's clock is its own, so the default of two seconds is what keeps a freshly
// copied file from looking changed on the next run; a phone whose clock is off wants more.
inline constexpr int kMostMtimeSlack = 60;
// How many past versions of one file the versioning keeps before the oldest are dropped. The floor
// of one keeps the single newest history, which is the smallest "versioning" that still means
// anything; the ceiling keeps the folder from growing without a bound.
inline constexpr int kMostKeptVersions = 50;

struct SyncTuning {
    int keepReports = 20;   // 1..200, older reports are deleted after a run
    int lockRetries = 3;    // 0..10, how often a busy file is tried again
    int quarantineDays = 0; // 0 keeps the trash until the user removes it
    int mtimeSlack = 2;     // 0..60 seconds, "the same file" means the times are this close
    // When on, every time a run overwrites one side's copy of a file, the copy that is about to be
    // lost is parked under `.gamescrcpy-sync/versions/` first, so a mistaken overwrite can be undone.
    // Off by default, because it doubles the storage of every changed file.
    bool versioning = false;
    // How many versions of one file the park keeps, newest first. Only read when `versioning` is on.
    int keepVersions = 5; // 1..50

    friend bool operator==(const SyncTuning&, const SyncTuning&) = default;
};

// The knob that decides what "the same file" means on both sides, and the one thing that can defeat
// it: a phone whose clock is minutes off makes every fresh copy look changed.
//
// "date +%s" on the phone, in seconds, or zero when the answer is not a number. Zero is also what an
// unreadable clock reports, which is why the caller treats it as "nothing could be read".
[[nodiscard]] std::int64_t parseClockSeconds(const QString& text);
// The local instant that a phone reading is compared against. The reading is taken during a round
// trip, so the middle of the trip is the closest thing to "at the same moment"; either end would fold
// the lag into the difference.
[[nodiscard]] std::int64_t clockReferenceMs(std::int64_t beforeMs, std::int64_t afterMs);
// Whether the drift is worth a warning. Two copies count as the same file when their times are within
// `slackSeconds` of each other, so a clock further off than that makes copies look changed for ever.
[[nodiscard]] bool clockDriftMatters(std::int64_t offsetMs, int slackSeconds);

// Values outside the allowed range are pulled back rather than rejected: a hand-edited file that asks
// for 5000 reports should keep twenty, not refuse to load. Zero reports would leave nothing to look
// at, so it means one.
[[nodiscard]] SyncTuning cleanSyncTuning(SyncTuning tuning) noexcept;

struct FolderSyncConfig {
    std::vector<SyncPair> pairs;
    SyncTuning tuning;
    // Where the file comparison program lives, if the user pointed at one. Empty means the preview
    // offers no "compare" action rather than guessing at an installation path.
    QString compareTool;

    friend bool operator==(const FolderSyncConfig&, const FolderSyncConfig&) = default;
};

// Long enough for any real installation path, short enough that a hand-edited file cannot use the
// field to store a whole document.
inline constexpr qsizetype kMostCompareToolLength = 512;

// Reads what the user configured. A broken file is reported through `problem` and yields no pairs;
// single unusable pairs (no id, a path outside the phone, a repeat) are dropped on their own, because
// one bad entry must not take the other pairs with it.
[[nodiscard]] FolderSyncConfig parseFolderSyncConfig(const QByteArray& json, QString* problem);
[[nodiscard]] QByteArray writeFolderSyncConfig(const FolderSyncConfig& config);
// A file that is not there yet is an empty configuration and no problem; a file that is there but
// cannot be read is a problem, because guessing would silently drop the user's pairs.
[[nodiscard]] FolderSyncConfig loadFolderSyncConfig(const std::filesystem::path& file, QString* problem);
// Written beside the target and renamed into place, so a crash mid-write leaves the old file whole.
[[nodiscard]] bool saveFolderSyncConfig(const std::filesystem::path& file, const FolderSyncConfig& config);

// The copy of a pair, as "copy this one" makes it: the same settings under a new id, a name that can
// be told apart in the list, switched off and with no last run, so an unedited copy cannot quietly
// run the folder its original already runs. `suffix` is the word the page shows for a copy, passed in
// so this stays free of translation and can be tested.
[[nodiscard]] SyncPair copiedSyncPair(const SyncPair& pair, const QString& id, const QString& suffix);

// `adb push` keeps neither the mode nor the mtime, so both are set afterwards (manual K5). The mode
// mapping works both ways: the same numbers describe a pull into this computer.
[[nodiscard]] std::int32_t syncModeFromPermissions(std::filesystem::perms permissions);
[[nodiscard]] std::filesystem::perms syncPermissionsFromMode(std::int32_t mode);
[[nodiscard]] QString syncChmodCommand(const QString& remotePath, std::int32_t mode);
// `touch -t` reads its argument in the device's own time zone, so the command pins TZ to UTC and
// hands over the same instant the baseline recorded.
[[nodiscard]] QString syncTouchCommand(const QString& remotePath, std::int64_t mtime);

// A deletion carried with quarantine puts the surviving copy under the sync folder, keeping its
// relative path so it can be put back by hand. The folder is named after the day of the run, which is
// also what makes "keep 30 days" a matter of removing old folders.
//
// Both machines keep the same folder, so both sweeps can name it the same way; the prefix is a
// function rather than a literal because three places spell it and a typo would silently create a
// second trash beside the first.
[[nodiscard]] QString syncTrashRoot();
[[nodiscard]] QString syncTrashFolder(std::int64_t when);
[[nodiscard]] QString syncTrashPath(const QString& rel, std::int64_t when);

// Versioning parks the copy a run is about to overwrite under the sync folder, so a mistake can be
// undone. One file keeps its own subfolder (`versions/<rel>/`) with one entry per overwrite, named
// `<yyyyMMdd-HHmmss>-<name>`, which sorts the history oldest first and cannot collide across two
// overwrites in the same second.
[[nodiscard]] QString syncVersionsRoot();
// The folder that holds every past copy of one file, relative to the pair's root.
[[nodiscard]] QString syncVersionsFolder(const QString& rel);
// The path of the parked copy made at `when`, relative to the pair's root.
[[nodiscard]] QString syncVersionPath(const QString& rel, std::int64_t when);

// Which of the day folders in a trash listing fall outside the window. Kept apart from the two
// sweeps because this computer reads a QDir and the phone reads an adb listing, while the answer is
// the same question: names that are not a day of this program's writing are never touched.
[[nodiscard]] QStringList staleSyncTrashDays(const QStringList& names, int keepDays, std::int64_t now);

// Drops the day folders under the sync folder's trash that fall outside `keepDays`, counting today as
// the first: three keeps today and the two days before it. Zero means keep everything, because
// deleting something the user might want back is worse than a large folder. Folders not named after a
// day are left alone. The caller decides when housekeeping runs; returns how many day folders went.
[[nodiscard]] int pruneSyncTrash(const std::filesystem::path& localRoot, int keepDays, std::int64_t now);

// Drops every past version of a file beyond the newest `keep`, walking the versions tree. One entry
// per overwrite adds up quietly, and a folder that grows without a limit is the kind of thing nobody
// notices until it is large. Returns how many version files went.
[[nodiscard]] int pruneSyncVersions(const std::filesystem::path& localRoot, int keep);

}
