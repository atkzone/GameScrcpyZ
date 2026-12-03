#include "FolderSync.h"

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

namespace {

using namespace gs::app;

SyncPair samplePair()
{
    SyncPair pair;
    pair.id = QStringLiteral("p-01HX9Z3K7Q");
    pair.name = QStringLiteral("Screenshots");
    pair.serial = QStringLiteral("R58M12345AB");
    pair.local = QStringLiteral("D:/PhoneSync/Screenshots");
    pair.remote = QStringLiteral("/sdcard/DCIM/Screenshots");
    pair.direction = SyncDirection::TwoWay;
    pair.deletePolicy = SyncDeletePolicy::Quarantine;
    pair.exclude = {QStringLiteral(".thumbnails/**"), QStringLiteral("*.tmp")};
    pair.lastRunAt = 1764260000;
    return pair;
}

}

TEST_CASE("a pattern with ** crosses folders and one without it does not")
{
    CHECK(syncPatternMatches(QStringLiteral("**"), QStringLiteral("a.png")));
    CHECK(syncPatternMatches(QStringLiteral("**"), QStringLiteral("a/b/c.png")));
    CHECK(syncPatternMatches(QStringLiteral("DCIM/**"), QStringLiteral("DCIM/a.png")));
    CHECK(syncPatternMatches(QStringLiteral("DCIM/**"), QStringLiteral("DCIM/2026/11/a.png")));
    CHECK_FALSE(syncPatternMatches(QStringLiteral("DCIM/**"), QStringLiteral("Music/a.png")));

    // A pattern without a separator is compared with the file name, wherever the file sits.
    CHECK(syncPatternMatches(QStringLiteral("*.tmp"), QStringLiteral("a.tmp")));
    CHECK(syncPatternMatches(QStringLiteral("*.tmp"), QStringLiteral("deep/down/a.tmp")));
    CHECK_FALSE(syncPatternMatches(QStringLiteral("*.tmp"), QStringLiteral("deep/down/a.png")));

    // A single star never crosses a separator, but '**' in the middle of a pattern does.
    CHECK_FALSE(syncPatternMatches(QStringLiteral("DCIM/*.png"), QStringLiteral("DCIM/2026/a.png")));
    CHECK(syncPatternMatches(QStringLiteral("a/**/b.png"), QStringLiteral("a/b.png")));
    CHECK(syncPatternMatches(QStringLiteral("a/**/b.png"), QStringLiteral("a/x/y/b.png")));
    CHECK_FALSE(syncPatternMatches(QStringLiteral("a/**/b.png"), QStringLiteral("a/x/y/c.png")));

    // '?' is one character, and a trailing slash means everything below the folder.
    CHECK(syncPatternMatches(QStringLiteral("?.png"), QStringLiteral("a.png")));
    CHECK_FALSE(syncPatternMatches(QStringLiteral("?.png"), QStringLiteral("ab.png")));
    CHECK(syncPatternMatches(QStringLiteral("cache/"), QStringLiteral("cache/a/b.bin")));
    CHECK(syncPatternMatches(QStringLiteral("/a.png"), QStringLiteral("a.png")));

    CHECK_FALSE(syncPatternMatches(QString(), QStringLiteral("a.png")));
    CHECK_FALSE(syncPatternMatches(QStringLiteral("a.png"), QString()));
}

TEST_CASE("include comes first, exclude has the last word")
{
    const QStringList all{QStringLiteral("**")};
    CHECK(syncPathWanted(QStringLiteral("a.png"), all, {}));
    CHECK(syncPathWanted(QStringLiteral("a.png"), {}, {})); // no include list means everything

    const QStringList include{QStringLiteral("DCIM/**")};
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.png"), include, {}));
    CHECK_FALSE(syncPathWanted(QStringLiteral("Music/a.png"), include, {}));

    CHECK_FALSE(syncPathWanted(QStringLiteral("DCIM/a.tmp"), include, {QStringLiteral("*.tmp")}));
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.png"), include, {QStringLiteral("*.tmp")}));

    // The sync folder's own bookkeeping is refused even when the include list asks for everything.
    CHECK_FALSE(syncPathWanted(QStringLiteral(".gamescrcpy-sync/trash/20261127/a.png"), all, {}));
    CHECK_FALSE(syncPathWanted(QStringLiteral("DCIM/.gamescrcpy-sync.lock"), all, {}));
    CHECK(syncPathIgnored(QStringLiteral("a/.gamescrcpy-sync/b")));
    CHECK_FALSE(syncPathIgnored(QStringLiteral("a/b.png")));
}

TEST_CASE("a remote root has to be a real folder under the phone's storage")
{
    CHECK(cleanSyncRemoteRoot(QStringLiteral("/sdcard")) == QStringLiteral("/sdcard"));
    CHECK(cleanSyncRemoteRoot(QStringLiteral("/sdcard/")) == QStringLiteral("/sdcard"));
    CHECK(cleanSyncRemoteRoot(QStringLiteral(" /sdcard/DCIM/ ")) == QStringLiteral("/sdcard/DCIM"));
    CHECK(cleanSyncRemoteRoot(QStringLiteral("/sdcard/DCIM/2026/")) == QStringLiteral("/sdcard/DCIM/2026"));

    CHECK_FALSE(cleanSyncRemoteRoot(QStringLiteral("/data/local/tmp")).has_value());
    CHECK_FALSE(cleanSyncRemoteRoot(QStringLiteral("sdcard/DCIM")).has_value());
    CHECK_FALSE(cleanSyncRemoteRoot(QStringLiteral("/sdcard/../etc")).has_value());
    CHECK_FALSE(cleanSyncRemoteRoot(QStringLiteral("/sdcard/./DCIM")).has_value());
    CHECK_FALSE(cleanSyncRemoteRoot(QStringLiteral("/sdcardx")).has_value());
    CHECK_FALSE(cleanSyncRemoteRoot(QString()).has_value());
}

TEST_CASE("a local root is stored in one spelling")
{
    CHECK(cleanSyncLocalRoot(QStringLiteral("D:/PhoneSync")) == QStringLiteral("D:/PhoneSync"));
    CHECK(cleanSyncLocalRoot(QStringLiteral("D:/PhoneSync/")) == QStringLiteral("D:/PhoneSync"));
    CHECK(cleanSyncLocalRoot(QStringLiteral("D:/PhoneSync/./Screenshots")) ==
          QStringLiteral("D:/PhoneSync/Screenshots"));
    CHECK(cleanSyncLocalRoot(QStringLiteral("D:\\PhoneSync\\Screenshots")) ==
          QStringLiteral("D:/PhoneSync/Screenshots"));

    CHECK_FALSE(cleanSyncLocalRoot(QStringLiteral("PhoneSync")).has_value());
    CHECK_FALSE(cleanSyncLocalRoot(QStringLiteral("../PhoneSync")).has_value());
    CHECK_FALSE(cleanSyncLocalRoot(QString()).has_value());
}

TEST_CASE("direction and delete policy survive a round trip and never guess wildly")
{
    CHECK(syncDirectionName(SyncDirection::TwoWay) == QStringLiteral("two-way"));
    CHECK(syncDirectionName(SyncDirection::Up) == QStringLiteral("up"));
    CHECK(syncDirectionName(SyncDirection::Down) == QStringLiteral("down"));
    CHECK(parseSyncDirection(QStringLiteral("up")) == SyncDirection::Up);
    CHECK(parseSyncDirection(QStringLiteral("down")) == SyncDirection::Down);
    CHECK(parseSyncDirection(QStringLiteral("two-way")) == SyncDirection::TwoWay);
    CHECK(parseSyncDirection(QStringLiteral("sideways")) == SyncDirection::TwoWay);

    CHECK(syncDeletePolicyName(SyncDeletePolicy::Quarantine) == QStringLiteral("quarantine"));
    CHECK(syncDeletePolicyName(SyncDeletePolicy::Propagate) == QStringLiteral("propagate"));
    CHECK(syncDeletePolicyName(SyncDeletePolicy::Keep) == QStringLiteral("keep"));
    CHECK(parseSyncDeletePolicy(QStringLiteral("propagate")) == SyncDeletePolicy::Propagate);
    CHECK(parseSyncDeletePolicy(QStringLiteral("keep")) == SyncDeletePolicy::Keep);
    CHECK(parseSyncDeletePolicy(QStringLiteral("nonsense")) == SyncDeletePolicy::Quarantine);
}

TEST_CASE("the configuration file survives being written and read")
{
    const FolderSyncConfig config{{samplePair()}};
    const QByteArray json = writeFolderSyncConfig(config);

    QString problem;
    const FolderSyncConfig back = parseFolderSyncConfig(json, &problem);
    CHECK(problem.isEmpty());
    CHECK(back == config);
    CHECK(back.pairs.size() == 1);
    CHECK(back.pairs.front().exclude == samplePair().exclude);
    CHECK(back.pairs.front().lastRunAt == 1764260000);
}

TEST_CASE("a missing optional key falls back to the documented default")
{
    const QByteArray minimal = R"({
        "format": "gamescrcpy.folder-sync",
        "version": 1,
        "pairs": [{"id": "a", "serial": "SERIAL", "local": "D:/x", "remote": "/sdcard/x"}]
    })";
    QString problem;
    const FolderSyncConfig config = parseFolderSyncConfig(minimal, &problem);
    REQUIRE(config.pairs.size() == 1);
    const SyncPair& pair = config.pairs.front();
    CHECK(problem.isEmpty());
    CHECK(pair.name == QStringLiteral("x")); // named after the folder when no name is given
    CHECK(pair.direction == SyncDirection::TwoWay);
    CHECK(pair.deletePolicy == SyncDeletePolicy::Quarantine);
    CHECK(pair.conflictPolicy == SyncConflictPolicy::KeepBoth);
    CHECK(pair.enabled);
    CHECK(pair.preserveAttributes);
    CHECK(pair.include == QStringList{QStringLiteral("**")});
    CHECK(pair.exclude.isEmpty());
    CHECK(pair.lastRunAt == 0);
}

TEST_CASE("a broken file is refused whole, a broken pair only in part")
{
    QString problem;
    CHECK(parseFolderSyncConfig(QByteArrayLiteral("{"), &problem).pairs.empty());
    CHECK_FALSE(problem.isEmpty());

    problem.clear();
    CHECK(parseFolderSyncConfig(QByteArrayLiteral("{}"), &problem).pairs.empty());
    CHECK(problem.contains(QStringLiteral("not a folder sync file")));

    problem.clear();
    const QByteArray newer = R"({"format":"gamescrcpy.folder-sync","version":2,"pairs":[]})";
    CHECK(parseFolderSyncConfig(newer, &problem).pairs.empty());
    CHECK(problem.contains(QStringLiteral("newer")));

    problem.clear();
    CHECK(parseFolderSyncConfig(QByteArray(), &problem).pairs.empty());
    CHECK(problem.isEmpty()); // a file that is not there yet is not an error

    const QByteArray mixed = R"({
        "format": "gamescrcpy.folder-sync",
        "version": 1,
        "pairs": [
            {"id": "good", "serial": "SERIAL", "local": "D:/x", "remote": "/sdcard/x"},
            {"id": "", "serial": "SERIAL", "local": "D:/y", "remote": "/sdcard/y"},
            {"id": "no-serial", "local": "D:/y", "remote": "/sdcard/y"},
            {"id": "outside", "serial": "SERIAL", "local": "D:/z", "remote": "/data/local/tmp"},
            {"id": "relative", "serial": "SERIAL", "local": "z", "remote": "/sdcard/z"},
            {"id": "up", "serial": "SERIAL", "local": "D:/u", "remote": "/sdcard/../u"},
            {"id": "good", "serial": "SERIAL", "local": "D:/repeat", "remote": "/sdcard/repeat"},
            {"id": "same-place", "serial": "SERIAL", "local": "D:/x/", "remote": "/sdcard/x/"}
        ]
    })";
    problem.clear();
    const FolderSyncConfig config = parseFolderSyncConfig(mixed, &problem);
    REQUIRE(config.pairs.size() == 1);
    CHECK(config.pairs.front().id == QStringLiteral("good"));
    CHECK(config.pairs.front().local == QStringLiteral("D:/x"));
    CHECK(problem.isEmpty()); // dropped pairs are not a broken file
}

TEST_CASE("the configuration reaches the disk and comes back")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file(folder.filePath(QStringLiteral("folder-sync.json")).toStdWString());

    QString problem;
    CHECK(loadFolderSyncConfig(file, &problem).pairs.empty());
    CHECK(problem.isEmpty()); // nothing saved yet is the first run, not an error

    const FolderSyncConfig config{{samplePair()}};
    REQUIRE(saveFolderSyncConfig(file, config));
    CHECK(QFile::exists(folder.filePath(QStringLiteral("folder-sync.json"))));
    CHECK(loadFolderSyncConfig(file, &problem) == config);
    CHECK(problem.isEmpty());

    // A file that cannot be understood is reported, and the caller gets no pairs rather than guesses.
    QFile broken(folder.filePath(QStringLiteral("folder-sync.json")));
    REQUIRE(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
    broken.write("{not json");
    broken.close();
    CHECK(loadFolderSyncConfig(file, &problem).pairs.empty());
    CHECK_FALSE(problem.isEmpty());
}

TEST_CASE("the configuration file is replaced, never half written")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file(folder.filePath(QStringLiteral("folder-sync.json")).toStdWString());
    const FolderSyncConfig one{{samplePair()}};
    REQUIRE(saveFolderSyncConfig(file, one));

    SyncPair other = samplePair();
    other.id = QStringLiteral("p-second");
    other.name = QStringLiteral("Documents");
    other.local = QStringLiteral("D:/PhoneSync/Documents");
    other.remote = QStringLiteral("/sdcard/Documents");
    const FolderSyncConfig two{{other}};
    REQUIRE(saveFolderSyncConfig(file, two));

    QString problem;
    const FolderSyncConfig back = loadFolderSyncConfig(file, &problem);
    REQUIRE(back.pairs.size() == 1);
    CHECK(back.pairs.front().id == QStringLiteral("p-second"));
    CHECK(problem.isEmpty());
}

TEST_CASE("modes and their commands keep the phone's permissions honest")
{
    using std::filesystem::perms;
    CHECK(syncModeFromPermissions(perms::owner_read | perms::owner_write | perms::group_read |
                                  perms::others_read) == 0644);
    CHECK(syncModeFromPermissions(perms::owner_all | perms::group_read | perms::group_exec | perms::others_read |
                                  perms::others_exec) == 0755);
    CHECK(syncModeFromPermissions(perms::owner_read | perms::group_read | perms::others_read) == 0444);
    CHECK(syncModeFromPermissions(perms::none) == 0);

    for (const std::int32_t mode : {0644, 0755, 0444, 0600, 0777, 0}) {
        CHECK(syncModeFromPermissions(syncPermissionsFromMode(mode)) == mode);
    }

    CHECK(syncChmodCommand(QStringLiteral("/sdcard/DCIM/a.png"), 0644) ==
          QStringLiteral("chmod 0644 '/sdcard/DCIM/a.png'"));
    CHECK(syncChmodCommand(QStringLiteral("/sdcard/DCIM/a.png"), 0755) ==
          QStringLiteral("chmod 0755 '/sdcard/DCIM/a.png'"));
    // A name with a quote in it must not end the quoting early.
    CHECK(syncChmodCommand(QStringLiteral("/sdcard/it's.png"), 0644) ==
          QStringLiteral("chmod 0644 '/sdcard/it'\\''s.png'"));

    // 1764260000 is 2025-11-27 16:13:20 UTC.
    CHECK(syncTouchCommand(QStringLiteral("/sdcard/DCIM/a.png"), 1764260000) ==
          QStringLiteral("TZ=UTC touch -t 202511271613.20 '/sdcard/DCIM/a.png'"));
    CHECK(syncTouchCommand(QStringLiteral("/sdcard/my photos/a b.png"), 0) ==
          QStringLiteral("TZ=UTC touch -t 197001010000.00 '/sdcard/my photos/a b.png'"));
}

TEST_CASE("a quarantined copy keeps its place under the trash of the day")
{
    CHECK(syncTrashFolder(1764260000) == QStringLiteral(".gamescrcpy-sync/trash/20251127"));
    CHECK(syncTrashPath(QStringLiteral("2026/11/a.png"), 1764260000) ==
          QStringLiteral(".gamescrcpy-sync/trash/20251127/2026/11/a.png"));
    // Whatever lands there is the sync folder's own business and must never sync back.
    CHECK(syncPathIgnored(syncTrashPath(QStringLiteral("a.png"), 1764260000)));
}

TEST_CASE("the knobs keep their defaults, are pulled back into range and survive a round trip")
{
    QString problem;
    // A file written before the knobs existed has no tuning object at all, and must still load.
    const FolderSyncConfig old = parseFolderSyncConfig(
        R"({"format":"gamescrcpy.folder-sync","version":1,"pairs":[]})", &problem);
    CHECK(problem.isEmpty());
    CHECK(old.tuning == SyncTuning{});
    CHECK(old.tuning.keepReports == 20);
    CHECK(old.tuning.lockRetries == 3);
    // Zero days keeps the quarantine until the user removes it, which is the safe way round.
    CHECK(old.tuning.quarantineDays == 0);
    // Two seconds is what adb's whole-second mtimes need to stop a fresh copy looking changed.
    CHECK(old.tuning.mtimeSlack == 2);
    // Versioning is off until it is asked for: doubling the storage of every changed file is a cost
    // nobody should pay by accident.
    CHECK_FALSE(old.tuning.versioning);
    CHECK(old.tuning.keepVersions == 5);

    // Values outside the range are pulled back rather than refused: a hand-edited file that asks for
    // five thousand reports should keep the maximum, not stop loading.
    const FolderSyncConfig wild = parseFolderSyncConfig(
        R"({"format":"gamescrcpy.folder-sync","version":1,"pairs":[],
            "tuning":{"keepReports":5000,"lockRetries":-4,"quarantineDays":99999,"mtimeSlack":900,
                      "versioning":true,"keepVersions":5000}})",
        &problem);
    CHECK(problem.isEmpty());
    CHECK(wild.tuning.keepReports == kMostKeptReports);
    CHECK(wild.tuning.lockRetries == 0);
    CHECK(wild.tuning.quarantineDays == kMostQuarantineDays);
    CHECK(wild.tuning.mtimeSlack == kMostMtimeSlack);
    CHECK(wild.tuning.versioning);
    CHECK(wild.tuning.keepVersions == kMostKeptVersions);

    // Zero reports would leave the page with nothing to show, so it means one.
    CHECK(cleanSyncTuning(SyncTuning{.keepReports = 0, .lockRetries = 0, .quarantineDays = 0}).keepReports == 1);
    CHECK(cleanSyncTuning(SyncTuning{.keepReports = -7, .lockRetries = 99, .quarantineDays = -1}).lockRetries ==
          kMostLockRetries);
    CHECK(cleanSyncTuning(SyncTuning{.keepReports = 5, .lockRetries = 3, .quarantineDays = -1}).quarantineDays == 0);
    // Zero seconds is a legitimate answer ("only identical times are the same file"), so it is kept;
    // a negative one is not, and negative drift cannot be asked for by accident.
    CHECK(cleanSyncTuning(SyncTuning{.mtimeSlack = 0}).mtimeSlack == 0);
    CHECK(cleanSyncTuning(SyncTuning{.mtimeSlack = -3}).mtimeSlack == 0);
    CHECK(cleanSyncTuning(SyncTuning{.mtimeSlack = 9999}).mtimeSlack == kMostMtimeSlack);
    // One version is the smallest "versioning" that still means anything; the ceiling stops growth.
    CHECK(cleanSyncTuning(SyncTuning{.keepVersions = 0}).keepVersions == 1);
    CHECK(cleanSyncTuning(SyncTuning{.keepVersions = -4}).keepVersions == 1);
    CHECK(cleanSyncTuning(SyncTuning{.keepVersions = 9999}).keepVersions == kMostKeptVersions);

    FolderSyncConfig written;
    written.pairs = {samplePair()};
    written.tuning = SyncTuning{.keepReports = 7,
                                .lockRetries = 5,
                                .quarantineDays = 30,
                                .mtimeSlack = 9,
                                .versioning = true,
                                .keepVersions = 12};
    const FolderSyncConfig back = parseFolderSyncConfig(writeFolderSyncConfig(written), &problem);
    CHECK(problem.isEmpty());
    CHECK(back.tuning == written.tuning);
    CHECK(back.tuning.mtimeSlack == 9);
    CHECK(back.tuning.versioning);
    CHECK(back.tuning.keepVersions == 12);
    CHECK(back.pairs == written.pairs);
}

TEST_CASE("the quarantine drops the days outside the window and nothing else")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const std::filesystem::path root(dir.path().toStdWString());

    const auto writeDay = [&root](const QString& day, const QString& rel) {
        const std::filesystem::path path =
            root / L".gamescrcpy-sync" / L"trash" / day.toStdWString() / rel.toStdWString();
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        QFile file(QString::fromStdWString(path.wstring()));
        REQUIRE(file.open(QIODevice::WriteOnly));
        CHECK(file.write("x") == 1);
    };
    const auto exists = [&root](const QString& day, const QString& rel) {
        std::error_code error;
        return std::filesystem::exists(
            root / L".gamescrcpy-sync" / L"trash" / day.toStdWString() / rel.toStdWString(), error);
    };

    // 1764260000 is 2025-11-27 16:13:20 UTC, so keeping three days covers 25, 26 and 27.
    writeDay(QStringLiteral("20251124"), QStringLiteral("old/a.png"));
    writeDay(QStringLiteral("20251125"), QStringLiteral("edge/b.png"));
    writeDay(QStringLiteral("20251127"), QStringLiteral("today/c.png"));
    // Not a day this program wrote: whatever the user keeps in there is theirs.
    writeDay(QStringLiteral("notes"), QStringLiteral("mine.txt"));

    CHECK(pruneSyncTrash(root, 3, 1764260000) == 1);
    CHECK_FALSE(exists(QStringLiteral("20251124"), QStringLiteral("old/a.png")));
    CHECK(exists(QStringLiteral("20251125"), QStringLiteral("edge/b.png")));
    CHECK(exists(QStringLiteral("20251127"), QStringLiteral("today/c.png")));
    CHECK(exists(QStringLiteral("notes"), QStringLiteral("mine.txt")));

    // Zero means keep everything, and running it again must not creep.
    CHECK(pruneSyncTrash(root, 0, 1764260000) == 0);
    CHECK(exists(QStringLiteral("20251125"), QStringLiteral("edge/b.png")));
    CHECK(pruneSyncTrash(root, 3, 1764260000) == 0);

    // A folder with no trash at all is a normal state, not a problem.
    QTemporaryDir bare;
    REQUIRE(bare.isValid());
    CHECK(pruneSyncTrash(std::filesystem::path(bare.path().toStdWString()), 3, 1764260000) == 0);
}

TEST_CASE("a parked version is named by stamp then file, under its own file's folder")
{
    // `DCIM/a.png` keeps its history in `versions/DCIM/`, one entry per overwrite, named so it sorts
    // oldest first and cannot collide across two overwrites in the same second.
    CHECK(syncVersionsRoot() == QStringLiteral(".gamescrcpy-sync/versions"));
    CHECK(syncVersionsFolder(QStringLiteral("a.png")) == QStringLiteral(".gamescrcpy-sync/versions"));
    CHECK(syncVersionsFolder(QStringLiteral("DCIM/a.png")) ==
          QStringLiteral(".gamescrcpy-sync/versions/DCIM"));
    CHECK(syncVersionPath(QStringLiteral("DCIM/a.png"), 1764260000) ==
          QStringLiteral(".gamescrcpy-sync/versions/DCIM/20251127-161320-a.png"));
    // Whatever lands there is the sync folder's own business and must never sync back.
    CHECK(syncPathIgnored(syncVersionPath(QStringLiteral("a.png"), 1764260000)));
}

TEST_CASE("version pruning drops the oldest of each file and touches nothing else")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const std::filesystem::path root(dir.path().toStdWString());

    const auto writeVersion = [&root](const QString& folder, const QString& name) {
        const std::filesystem::path path =
            root / L".gamescrcpy-sync" / L"versions" / folder.toStdWString() / name.toStdWString();
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        QFile file(QString::fromStdWString(path.wstring()));
        REQUIRE(file.open(QIODevice::WriteOnly));
        CHECK(file.write("x") == 1);
    };
    const auto exists = [&root](const QString& folder, const QString& name) {
        std::error_code error;
        return std::filesystem::exists(
            root / L".gamescrcpy-sync" / L"versions" / folder.toStdWString() / name.toStdWString(), error);
    };

    // One file with three versions, another with one: keeping two drops only the oldest of the first.
    writeVersion(QStringLiteral("DCIM"), QStringLiteral("20251124-101010-a.png"));
    writeVersion(QStringLiteral("DCIM"), QStringLiteral("20251125-101010-a.png"));
    writeVersion(QStringLiteral("DCIM"), QStringLiteral("20251126-101010-a.png"));
    writeVersion(QStringLiteral("Music"), QStringLiteral("20251126-101010-b.mp3"));

    CHECK(pruneSyncVersions(root, 2) == 1);
    CHECK_FALSE(exists(QStringLiteral("DCIM"), QStringLiteral("20251124-101010-a.png")));
    CHECK(exists(QStringLiteral("DCIM"), QStringLiteral("20251125-101010-a.png")));
    CHECK(exists(QStringLiteral("DCIM"), QStringLiteral("20251126-101010-a.png")));
    CHECK(exists(QStringLiteral("Music"), QStringLiteral("20251126-101010-b.mp3")));

    // Running it again must not creep once nothing is over the limit.
    CHECK(pruneSyncVersions(root, 2) == 0);

    // Zero means drop nothing; a folder with no versions tree is a normal state.
    CHECK(pruneSyncVersions(root, 0) == 0);
    QTemporaryDir bare;
    REQUIRE(bare.isValid());
    CHECK(pruneSyncVersions(std::filesystem::path(bare.path().toStdWString()), 2) == 0);
}

TEST_CASE("only day folders outside the window are named for removal")
{
    // The same instant the local sweep test uses: 2025-11-27 16:13:20 UTC, so three days cover 25,
    // 26 and 27 and the 24th is the one that goes.
    const QStringList names{QStringLiteral("20251124"), QStringLiteral("20251125"),
                            QStringLiteral("20251127"), QStringLiteral("notes"),
                            QStringLiteral("2025112"), QStringLiteral("2025112401"),
                            QStringLiteral("00000000"), QStringLiteral("20251301")};
    CHECK(staleSyncTrashDays(names, 3, 1764260000) == QStringList{QStringLiteral("20251124")});

    // One day is today alone: everything older goes, and the cutoff day itself is older.
    CHECK(staleSyncTrashDays(names, 1, 1764260000)
          == QStringList{QStringLiteral("20251124"), QStringLiteral("20251125")});

    // Zero or below means the user asked for the trash to stay; nothing is even named.
    CHECK(staleSyncTrashDays(names, 0, 1764260000).isEmpty());
    CHECK(staleSyncTrashDays(names, -1, 1764260000).isEmpty());

    // Names that are not eight digits, not a date, or not there at all never come back.
    CHECK(staleSyncTrashDays({QStringLiteral("notes"), QStringLiteral("2025112"),
                              QStringLiteral("2025112401"), QStringLiteral("20251301")},
                             3, 1764260000)
              .isEmpty());
    CHECK(staleSyncTrashDays({}, 3, 1764260000).isEmpty());
}

TEST_CASE("the comparison program is remembered, and a nonsense path is dropped")
{
    FolderSyncConfig config;
    config.pairs.push_back(samplePair());
    config.compareTool = QStringLiteral("C:/Program Files/Beyond Compare 5/BCompare.exe");
    const std::optional<FolderSyncConfig> back =
        parseFolderSyncConfig(writeFolderSyncConfig(config), nullptr);
    REQUIRE(back.has_value());
    CHECK(back->compareTool == config.compareTool);

    // No path at all writes no key, and reads back as "comparison is off".
    FolderSyncConfig plain;
    plain.pairs.push_back(samplePair());
    const std::optional<FolderSyncConfig> empty = parseFolderSyncConfig(writeFolderSyncConfig(plain), nullptr);
    REQUIRE(empty.has_value());
    CHECK(empty->compareTool.isEmpty());

    // A hand-written value with a newline in it would only be a mistake, so it is ignored rather
    // than carried into a process launch.
    QByteArray handWritten = writeFolderSyncConfig(plain);
    handWritten.replace("\"tuning\"", "\"compareTool\": \"bad\\npath\", \"tuning\"");
    const std::optional<FolderSyncConfig> cleaned =
        parseFolderSyncConfig(handWritten, nullptr);
    REQUIRE(cleaned.has_value());
    CHECK(cleaned->compareTool.isEmpty());
}

TEST_CASE("the conflict policy of a pair is stored with it")
{
    FolderSyncConfig config;
    config.pairs.push_back(samplePair());
    config.pairs.back().conflictPolicy = SyncConflictPolicy::NewerWins;

    const std::optional<FolderSyncConfig> back = parseFolderSyncConfig(writeFolderSyncConfig(config), nullptr);
    REQUIRE(back.has_value());
    REQUIRE(back->pairs.size() == 1);
    CHECK(back->pairs.front().conflictPolicy == SyncConflictPolicy::NewerWins);
    CHECK(back->pairs.front() == config.pairs.front());

    // A hand-written name nobody knows must not be read as "overwrite something": keeping both is the
    // only reading that cannot lose a version.
    QByteArray handWritten = writeFolderSyncConfig(config);
    handWritten.replace("\"newer-wins\"", "\"newest-wins\"");
    const std::optional<FolderSyncConfig> fallback = parseFolderSyncConfig(handWritten, nullptr);
    REQUIRE(fallback.has_value());
    REQUIRE(fallback->pairs.size() == 1);
    CHECK(fallback->pairs.front().conflictPolicy == SyncConflictPolicy::KeepBoth);
}

TEST_CASE("the filter field is read into the patterns a run will use")
{
    // One per line, or several on a line: both are what people paste from a note.
    CHECK(parseSyncFilterList(QStringLiteral("*.tmp, Thumbs.db"))
          == QStringList{QStringLiteral("*.tmp"), QStringLiteral("Thumbs.db")});
    CHECK(parseSyncFilterList(QStringLiteral("*.tmp;Thumbs.db\nCache/"))
          == QStringList{QStringLiteral("*.tmp"), QStringLiteral("Thumbs.db"), QStringLiteral("Cache/")});
    // Space is not a separator: a folder may well have one in its name.
    CHECK(parseSyncFilterList(QStringLiteral("My Folder/**"))
          == QStringList{QStringLiteral("My Folder/**")});

    // Nothing is refused, but nothing is kept twice either, and an empty field means no filters.
    CHECK(parseSyncFilterList(QString()).isEmpty());
    CHECK(parseSyncFilterList(QStringLiteral(" , ; \n")).isEmpty());
    CHECK(parseSyncFilterList(QStringLiteral("*.tmp,*.tmp, *.tmp"))
          == QStringList{QStringLiteral("*.tmp")});
    CHECK(parseSyncFilterList(QStringLiteral("  Cache/  ")) == QStringList{QStringLiteral("Cache/")});

    // A pattern longer than a file name, and more patterns than anyone would mean, are capped rather
    // than stored as typed.
    CHECK(parseSyncFilterList(QString(kMostSyncPattern + 1, u'a')).isEmpty());
    QStringList many;
    for (int index = 0; index < kMostSyncFilters + 5; ++index) {
        many.append(QStringLiteral("f%1.tmp").arg(index));
    }
    CHECK(parseSyncFilterList(many.join(QChar(u','))) == many.mid(0, kMostSyncFilters));

    // The field shows what was stored, one per line, so a dropped pattern is visible.
    CHECK(syncFilterListText({QStringLiteral("*.tmp"), QStringLiteral("Cache/")})
          == QStringLiteral("*.tmp\nCache/"));
    CHECK(syncFilterListText({}).isEmpty());
}

TEST_CASE("the only-sync field means everything when left empty, and a pair never reads as sync nothing")
{
    // An empty list would be a pair that syncs nothing; the field stores `**` instead, which is what
    // a fresh pair already carries, so clearing the field returns the pair to where it started.
    CHECK(parseSyncIncludeList(QString()) == QStringList{kEverythingPattern});
    CHECK(parseSyncIncludeList(QStringLiteral(" , ; \n")) == QStringList{kEverythingPattern});

    // Everything else is the same reading as the "never sync" field, caps included.
    CHECK(parseSyncIncludeList(QStringLiteral("DCIM/**, *.jpg"))
          == QStringList{QStringLiteral("DCIM/**"), QStringLiteral("*.jpg")});
    CHECK(parseSyncIncludeList(QStringLiteral("  DCIM/**  , DCIM/**"))
          == QStringList{QStringLiteral("DCIM/**")});

    // `**` and an empty list have to mean the same thing to the scan, or "everything" would depend
    // on which of the two spellings a pair happened to store.
    for (const QString path : {QStringLiteral("a.jpg"), QStringLiteral("DCIM/b.jpg"),
                               QStringLiteral("Music/C/d.flac")}) {
        CAPTURE(path);
        CHECK(syncPathWanted(path, {kEverythingPattern}, {}) == syncPathWanted(path, {}, {}));
        CHECK(syncPathWanted(path, {kEverythingPattern}, {}));
    }

    // And a pair carrying specific rules keeps only what they let through.
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.jpg"), {QStringLiteral("DCIM/**")}, {}));
    CHECK_FALSE(syncPathWanted(QStringLiteral("Music/a.flac"), {QStringLiteral("DCIM/**")}, {}));
}

TEST_CASE("the pair's own include list survives a round trip, and a hand-edited empty one means everything")
{
    for (const QStringList rules : {QStringList{kEverythingPattern},
                                    QStringList{QStringLiteral("DCIM/**"), QStringLiteral("*.jpg")}}) {
        CAPTURE(rules.join(QChar(u',')));
        SyncPair pair = samplePair();
        pair.include = rules;

        const FolderSyncConfig back = parseFolderSyncConfig(
            writeFolderSyncConfig(FolderSyncConfig{{pair}}), nullptr);
        REQUIRE(back.pairs.size() == 1);
        // The whole pair, not just the field: a new member that never gets serialized fails here.
        CHECK(back.pairs.front() == pair);
    }

    // An include list emptied by hand is read back as everything, which is the reading that cannot
    // silently stop a run from copying anything.
    SyncPair pair = samplePair();
    pair.include = {};
    const QByteArray json = writeFolderSyncConfig(FolderSyncConfig{{pair}});
    const QJsonArray written = QJsonDocument::fromJson(json)
                                   .object()
                                   .value(QStringLiteral("pairs"))
                                   .toArray();
    REQUIRE(written.size() == 1);
    CHECK(written.at(0)
              .toObject()
              .value(QStringLiteral("filters"))
              .toObject()
              .value(QStringLiteral("include"))
              .toArray()
              .isEmpty());
    const FolderSyncConfig back = parseFolderSyncConfig(json, nullptr);
    REQUIRE(back.pairs.size() == 1);
    CHECK(back.pairs.front().include == QStringList{kEverythingPattern});
}

TEST_CASE("the patterns that never travel are stored with the pair, and cleaned on the way in")
{
    FolderSyncConfig config;
    config.pairs.push_back(samplePair());

    const std::optional<FolderSyncConfig> back = parseFolderSyncConfig(writeFolderSyncConfig(config), nullptr);
    REQUIRE(back.has_value());
    REQUIRE(back->pairs.size() == 1);
    CHECK(back->pairs.front().exclude == QStringList{QStringLiteral(".thumbnails/**"), QStringLiteral("*.tmp")});
    CHECK(back->pairs.front() == config.pairs.front());

    // A hand-edited file may carry anything; the caps and the trimming hold there too.
    const QByteArray json = writeFolderSyncConfig(config);
    QByteArray edited = json;
    edited.replace(".thumbnails/**", "  .thumbnails/**   ");
    edited.replace("\"*.tmp\"", "\"*.tmp\", \"*.tmp\", \"" + QByteArray(kMostSyncPattern + 1, 'a') + "\", \"\"");
    const std::optional<FolderSyncConfig> cleaned = parseFolderSyncConfig(edited, nullptr);
    REQUIRE(cleaned.has_value());
    REQUIRE(cleaned->pairs.size() == 1);
    CHECK(cleaned->pairs.front().exclude == QStringList{QStringLiteral(".thumbnails/**"), QStringLiteral("*.tmp")});
}

TEST_CASE("every deletion policy and the attribute switch survive a round trip")
{
    // Both are now reachable from the details pane, so a value the user picked has to be the value
    // the next run reads -- otherwise turning "delete on both sides" off would look like it took.
    for (const SyncDeletePolicy policy : {SyncDeletePolicy::Quarantine, SyncDeletePolicy::Propagate,
                                          SyncDeletePolicy::Keep}) {
        SyncPair pair = samplePair();
        pair.deletePolicy = policy;
        pair.preserveAttributes = false;

        const FolderSyncConfig config{{pair}};
        const FolderSyncConfig back = parseFolderSyncConfig(writeFolderSyncConfig(config), nullptr);
        REQUIRE(back.pairs.size() == 1);
        CHECK(back.pairs.front().deletePolicy == policy);
        CHECK_FALSE(back.pairs.front().preserveAttributes);
        CHECK(back.pairs.front() == pair);
    }

    // An old file that predates the switch keeps carrying attributes, which is what it always did.
    const QByteArray legacy = R"({
        "format": "gamescrcpy.folder-sync", "version": 1,
        "pairs": [{"id": "a", "serial": "S", "local": "D:/x", "remote": "/sdcard/x"}]
    })";
    REQUIRE(parseFolderSyncConfig(legacy, nullptr).pairs.size() == 1);
    CHECK(parseFolderSyncConfig(legacy, nullptr).pairs.front().preserveAttributes);

    // A hand-edited spelling nobody knows is read as the safe one rather than as "delete everywhere".
    QByteArray odd = writeFolderSyncConfig(FolderSyncConfig{{samplePair()}});
    odd.replace("\"quarantine\"", "\"remove\"");
    const FolderSyncConfig unknown = parseFolderSyncConfig(odd, nullptr);
    REQUIRE(unknown.pairs.size() == 1);
    CHECK(unknown.pairs.front().deletePolicy == SyncDeletePolicy::Quarantine);
}

TEST_CASE("a phone's clock is compared with the middle of the round trip, not with either end")
{
    // "date +%s" answers with a number and a newline; anything else is not a clock.
    CHECK(parseClockSeconds(QStringLiteral("1764260000\n")) == 1764260000);
    CHECK(parseClockSeconds(QStringLiteral("  1764260000  ")) == 1764260000);
    CHECK(parseClockSeconds(QString()) == 0);
    CHECK(parseClockSeconds(QStringLiteral("not a clock")) == 0);
    CHECK(parseClockSeconds(QStringLiteral("-5")) == 0);
    CHECK(parseClockSeconds(QStringLiteral("1764260000 1764260001")) == 0);

    // Asked at one second, answered at three: the phone was read at two. Using either end would put
    // half the adb lag into the difference and call two good clocks a second apart.
    CHECK(clockReferenceMs(1000, 3000) == 2000);
    CHECK(clockReferenceMs(5000, 5000) == 5000);

    // The tolerance is what makes a clock worth correcting: within it, a fresh copy still counts as
    // the same file, which is the whole point of the setting.
    CHECK_FALSE(clockDriftMatters(1500, 2));
    CHECK_FALSE(clockDriftMatters(-2000, 2));
    CHECK(clockDriftMatters(3000, 2));
    CHECK(clockDriftMatters(-3000, 2));
    // A zero tolerance means only the same instant is the same file, so any drift at all matters.
    CHECK_FALSE(clockDriftMatters(0, 0));
    CHECK(clockDriftMatters(1, 0));
    // And a wider tolerance forgives more, which is what it is for.
    CHECK_FALSE(clockDriftMatters(3000, 5));
}

TEST_CASE("a copy of a pair keeps its settings and arrives switched off")
{
    SyncPair pair = samplePair();
    pair.enabled = true;
    pair.direction = SyncDirection::Up;
    pair.include = QStringList{QStringLiteral("**")};
    pair.conflictPolicy = SyncConflictPolicy::RemoteWins;

    const SyncPair copy = copiedSyncPair(pair, QStringLiteral("second"), QStringLiteral("(copy)"));

    CHECK(copy.id == QStringLiteral("second"));
    // An unedited copy must not run the folder its original already runs.
    CHECK_FALSE(copy.enabled);
    CHECK(copy.lastRunAt == 0);
    CHECK(copy.name == pair.name + QStringLiteral(" (copy)"));
    // Everything the user set on the original travels with the copy.
    CHECK(copy.local == pair.local);
    CHECK(copy.remote == pair.remote);
    CHECK(copy.serial == pair.serial);
    CHECK(copy.direction == SyncDirection::Up);
    CHECK(copy.conflictPolicy == SyncConflictPolicy::RemoteWins);
    CHECK(copy.include == pair.include);
    CHECK(copy.exclude == pair.exclude);
    CHECK(copy.deletePolicy == pair.deletePolicy);
    CHECK(copy.preserveAttributes == pair.preserveAttributes);

    // A pair with no name still gets a name than can be told apart in the list.
    SyncPair unnamed = samplePair();
    unnamed.name.clear();
    CHECK(copiedSyncPair(unnamed, QStringLiteral("third"), QStringLiteral("(copy)")).name ==
          QStringLiteral("(copy)"));
}

TEST_CASE("the picker walks a folder without ever leaving it, folders first")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const std::filesystem::path root(dir.path().toStdString());
    std::filesystem::create_directories(root / "pics" / "2026");
    std::filesystem::create_directories(root / "cache");
    {
        std::ofstream note(root / "note.txt");
        note << "x";
    }

    const std::vector<SyncSubentry> top = listSyncSubentries(root, QString(), 500);
    REQUIRE(top.size() == 3);
    CHECK(top[0].name == QStringLiteral("cache"));
    CHECK(top[0].directory);
    CHECK(top[1].name == QStringLiteral("pics"));
    CHECK(top[2].name == QStringLiteral("note.txt"));
    CHECK_FALSE(top[2].directory);
    CHECK(top[2].bytes == 1);

    const std::vector<SyncSubentry> pics = listSyncSubentries(root, QStringLiteral("pics"), 500);
    REQUIRE(pics.size() == 1);
    CHECK(pics[0].rel == QStringLiteral("pics/2026"));

    // A path that climbs out is refused rather than listed, and so is one that is not there.
    CHECK(listSyncSubentries(root, QStringLiteral("../.."), 500).empty());
    CHECK(listSyncSubentries(root, QStringLiteral("pics/../.."), 500).empty());
    CHECK(listSyncSubentries(root, QStringLiteral("gone"), 500).empty());
}

TEST_CASE("a chosen folder enters the list as the folder and everything below it")
{
    const QStringList everything{kEverythingPattern};
    // The first real choice replaces `**`, which would otherwise let everything through.
    CHECK(syncFilterWithPattern(everything, QStringLiteral("pics"), true, true) == QStringList{"pics/**"});
    CHECK(syncFilterWithPattern(QStringList{"pics/**"}, QStringLiteral("note.txt"), false, true)
          == QStringList({"pics/**", "note.txt"}));
    // A file is just itself, and a leading slash is not part of a rule.
    CHECK(syncFilterWithPattern(QStringList{}, QStringLiteral("/a.txt"), false, false) == QStringList{"a.txt"});
    // The same choice twice changes nothing, and an empty one is not a rule.
    CHECK(syncFilterWithPattern(QStringList{"a.txt"}, QStringLiteral("a.txt"), false, false) == QStringList{"a.txt"});
    CHECK(syncFilterWithPattern(QStringList{"a.txt"}, QString(), false, false) == QStringList{"a.txt"});

    // A full list takes nothing more.
    QStringList full;
    for (int index = 0; index < kMostSyncFilters; ++index)
        full.append(QStringLiteral("f%1").arg(index));
    CHECK(syncFilterWithPattern(full, QStringLiteral("one-more"), false, false) == full);
}

TEST_CASE("taking a rule back leaves an only-sync list as everything rather than nothing")
{
    CHECK(syncFilterWithoutPattern(QStringList{"pics/**", "a.txt"}, QStringLiteral("a.txt"), false)
          == QStringList{"pics/**"});
    // The last one falls back to `**`, because syncing nothing is never what somebody meant.
    CHECK(syncFilterWithoutPattern(QStringList{"pics/**"}, QStringLiteral("pics/**"), true)
          == QStringList{kEverythingPattern});
    // The ignore list may be emptied.
    CHECK(syncFilterWithoutPattern(QStringList{"*.tmp"}, QStringLiteral("*.tmp"), false).isEmpty());
    // Removing something that is not there changes nothing.
    CHECK(syncFilterWithoutPattern(QStringList{"a.txt"}, QStringLiteral("b.txt"), false) == QStringList{"a.txt"});
}
