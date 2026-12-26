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
    pair.left = SyncEndpoint{SyncEndpointKind::Local, QString(),
                             QStringLiteral("D:/PhoneSync/Screenshots")};
    pair.right = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("R58M12345AB"),
                              QStringLiteral("/sdcard/DCIM/Screenshots")};
    pair.direction = SyncDirection::TwoWay;
    pair.deletePolicy = SyncDeletePolicy::Quarantine;
    pair.ignore = {QStringLiteral(".thumbnails/"), QStringLiteral("*.tmp")};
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

TEST_CASE("the rules leave a path behind only when the last line that speaks says so")
{
    const auto rules = [](const QStringList& lines) { return parseGitIgnoreRules(lines); };
    CHECK(syncPathWanted(QStringLiteral("a.png"), rules({}), false)); // nothing left out means everything

    const std::vector<GitIgnoreRule> pictures = rules({QStringLiteral("*.tmp")});
    CHECK_FALSE(syncPathWanted(QStringLiteral("DCIM/a.tmp"), pictures, false));
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.png"), pictures, false));

    // Only DCIM travels: the three lines git needs for that.
    const std::vector<GitIgnoreRule> onlyDcim =
        rules({QStringLiteral("/*"), QStringLiteral("!/DCIM"), QStringLiteral("!/DCIM/**")});
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.png"), onlyDcim, false));
    CHECK(syncPathWanted(QStringLiteral("DCIM/2026/a.png"), onlyDcim, false));
    CHECK_FALSE(syncPathWanted(QStringLiteral("Music/a.mp3"), onlyDcim, false));
    CHECK_FALSE(syncPathWanted(QStringLiteral("Music"), onlyDcim, true));

    // The sync folder's own bookkeeping is refused whatever the rules say.
    CHECK_FALSE(syncPathWanted(QStringLiteral(".gamescrcpy-sync/trash/20261127/a.png"), rules({}), false));
    CHECK_FALSE(syncPathWanted(QStringLiteral("DCIM/.gamescrcpy-sync.lock"), rules({}), false));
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

TEST_CASE("a phone-to-phone pair survives a round trip and old files still load")
{
    SyncPair pair = samplePair();
    pair.id = QStringLiteral("p-phones");
    pair.name = QStringLiteral("Phones");
    pair.left = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("PHONE-A"),
                             QStringLiteral("/sdcard/DCIM")};
    pair.right = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("PHONE-B"),
                              QStringLiteral("/sdcard/Backup/DCIM")};
    const FolderSyncConfig config{{pair}};
    const QByteArray json = writeFolderSyncConfig(config);

    // The legacy triple is left out for a phone-to-phone pair: an older build must skip the entry
    // rather than mistake the left phone's path for a folder on this computer.
    const QJsonObject stored = QJsonDocument::fromJson(json).object()
                                   .value(QStringLiteral("pairs")).toArray().first().toObject();
    CHECK_FALSE(stored.contains(QStringLiteral("serial")));

    QString problem;
    const FolderSyncConfig back = parseFolderSyncConfig(json, &problem);
    CHECK(problem.isEmpty());
    REQUIRE(back.pairs.size() == 1);
    CHECK(back.pairs.front().left == pair.left);
    CHECK(back.pairs.front().right == pair.right);
    CHECK(back == config);

    // The old `serial`/`local`/`remote` triple maps to a local left side and a phone right side.
    const QByteArray old = R"({
        "format": "gamescrcpy.folder-sync",
        "version": 2,
        "pairs": [{
            "id": "old", "serial": "PHONE-B",
            "local": "D:/PhoneSync", "remote": "/sdcard/DCIM"
        }]
    })";
    const FolderSyncConfig legacy = parseFolderSyncConfig(old, &problem);
    REQUIRE(legacy.pairs.size() == 1);
    CHECK(legacy.pairs.front().left ==
          SyncEndpoint{SyncEndpointKind::Local, QString(), QStringLiteral("D:/PhoneSync")});
    CHECK(legacy.pairs.front().right ==
          SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("PHONE-B"), QStringLiteral("/sdcard/DCIM")});

    // Two pairs pointing at the same two endpoints, and a pair whose two sides are identical, are
    // dropped on their own.
    const QByteArray repeats = R"({
        "format": "gamescrcpy.folder-sync",
        "version": 3,
        "pairs": [
            {"id": "one", "left": {"kind": "phone", "serial": "A", "path": "/sdcard/x"},
             "right": {"kind": "phone", "serial": "B", "path": "/sdcard/y"}},
            {"id": "two", "left": {"kind": "phone", "serial": "A", "path": "/sdcard/x/"},
             "right": {"kind": "phone", "serial": "B", "path": "/sdcard/y/"}},
            {"id": "same", "left": {"kind": "phone", "serial": "A", "path": "/sdcard/z"},
             "right": {"kind": "phone", "serial": "A", "path": "/sdcard/z"}}
        ]
    })";
    const FolderSyncConfig deduped = parseFolderSyncConfig(repeats, &problem);
    REQUIRE(deduped.pairs.size() == 1);
    CHECK(deduped.pairs.front().id == QStringLiteral("one"));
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
    CHECK(back.pairs.front().ignore == samplePair().ignore);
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
    CHECK(pair.ignore.isEmpty());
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
    const QByteArray newer = R"({"format":"gamescrcpy.folder-sync","version":4,"pairs":[]})";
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
    CHECK(config.pairs.front().left.path == QStringLiteral("D:/x"));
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
    other.left.path = QStringLiteral("D:/PhoneSync/Documents");
    other.right.path = QStringLiteral("/sdcard/Documents");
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

TEST_CASE("the ignore field is read one rule per line, the way a .gitignore is")
{
    // A comma is part of a file name, not a separator: only the end of a line ends a rule.
    CHECK(cleanGitIgnoreLines({QStringLiteral("*.tmp, Thumbs.db")})
          == QStringList{QStringLiteral("*.tmp, Thumbs.db")});
    CHECK(cleanGitIgnoreLines({QStringLiteral("*.tmp"), QStringLiteral("Cache/")})
          == QStringList({QStringLiteral("*.tmp"), QStringLiteral("Cache/")}));
    // Space is not a separator either: a folder may well have one in its name.
    CHECK(cleanGitIgnoreLines({QStringLiteral("My Folder/")}) == QStringList{QStringLiteral("My Folder/")});

    // Notes and blank lines are not rules, and nothing is kept twice.
    CHECK(cleanGitIgnoreLines({}).isEmpty());
    CHECK(cleanGitIgnoreLines({QString(), QStringLiteral("   "), QStringLiteral("# a note")}).isEmpty());
    CHECK(cleanGitIgnoreLines({QStringLiteral("*.tmp"), QStringLiteral("*.tmp")})
          == QStringList{QStringLiteral("*.tmp")});
    CHECK(cleanGitIgnoreLines({QStringLiteral("  Cache/  ")}) == QStringList{QStringLiteral("Cache/")});

    // A rule longer than a file name, and more rules than anyone would mean, are capped rather than
    // stored as typed.
    CHECK(cleanGitIgnoreLines({QString(kMostSyncPattern + 1, u'a')}).isEmpty());
    QStringList many;
    for (int index = 0; index < kMostSyncFilters + 5; ++index) {
        many.append(QStringLiteral("f%1.tmp").arg(index));
    }
    CHECK(cleanGitIgnoreLines(many) == many.mid(0, kMostSyncFilters));

    // The field shows what was stored, one per line, so a dropped rule is visible.
    const std::vector<GitIgnoreRule> rules = parseGitIgnoreRules(
        QStringList({QStringLiteral("cache/"), QStringLiteral("!cache/keep.txt"), QStringLiteral("*.tmp")}));
    CHECK(gitIgnoreText(rules) == QStringLiteral("cache/\n!cache/keep.txt\n*.tmp"));
}

TEST_CASE("an empty rule list means everything travels, and only-this keeps its three lines")
{
    // Nothing left out is the same as a fresh pair: everything travels.
    for (const QString path : {QStringLiteral("a.jpg"), QStringLiteral("DCIM/b.jpg"),
                               QStringLiteral("Music/C/d.flac")}) {
        CAPTURE(path);
        CHECK(syncPathWanted(path, parseGitIgnoreRules(QString()), false));
        CHECK(syncPathWanted(path, parseGitIgnoreRules(QString()), true));
    }

    // A pair carrying "only DCIM" keeps what the three lines let through and nothing else.
    const std::vector<GitIgnoreRule> onlyDcim =
        parseGitIgnoreRules(gitIgnoreOnlyEntry(QStringList{}, QStringLiteral("DCIM"), true));
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.jpg"), onlyDcim, false));
    CHECK(syncPathWanted(QStringLiteral("DCIM/2026/b.jpg"), onlyDcim, false));
    CHECK_FALSE(syncPathWanted(QStringLiteral("Music/a.flac"), onlyDcim, false));
    CHECK_FALSE(syncPathWanted(QStringLiteral("Music"), onlyDcim, true));

    // And the ignore list still wins over what "only" put back.
    const std::vector<GitIgnoreRule> withTmp =
        parseGitIgnoreRules(gitIgnoreOnlyEntry(QStringList{}, QStringLiteral("DCIM"), true)
                            << QStringLiteral("*.tmp"));
    CHECK_FALSE(syncPathWanted(QStringLiteral("DCIM/a.tmp"), withTmp, false));
    CHECK(syncPathWanted(QStringLiteral("DCIM/a.jpg"), withTmp, false));
}

TEST_CASE("the pair's own ignore list survives a round trip")
{
    for (const QStringList rules : {QStringList{},
                                    QStringList{QStringLiteral("/*"), QStringLiteral("!/DCIM"),
                                                QStringLiteral("!/DCIM/**"), QStringLiteral("*.tmp")}}) {
        CAPTURE(rules.join(QChar(u',')));
        SyncPair pair = samplePair();
        pair.ignore = rules;

        const FolderSyncConfig back = parseFolderSyncConfig(
            writeFolderSyncConfig(FolderSyncConfig{{pair}}), nullptr);
        REQUIRE(back.pairs.size() == 1);
        // The whole pair, not just the field: a new member that never gets serialized fails here.
        CHECK(back.pairs.front() == pair);
    }

    // An ignore list emptied by hand means everything travels, which is the reading that cannot
    // silently stop a run from copying anything.
    SyncPair pair = samplePair();
    pair.ignore = {};
    const QByteArray json = writeFolderSyncConfig(FolderSyncConfig{{pair}});
    const QJsonArray written = QJsonDocument::fromJson(json)
                                   .object()
                                   .value(QStringLiteral("pairs"))
                                   .toArray();
    REQUIRE(written.size() == 1);
    CHECK(written.at(0).toObject().value(QStringLiteral("filters")).toObject().isEmpty());
    const FolderSyncConfig back = parseFolderSyncConfig(json, nullptr);
    REQUIRE(back.pairs.size() == 1);
    CHECK(back.pairs.front().ignore.isEmpty());
}

TEST_CASE("the rules that never travel are stored with the pair, and cleaned on the way in")
{
    FolderSyncConfig config;
    config.pairs.push_back(samplePair());

    const std::optional<FolderSyncConfig> back = parseFolderSyncConfig(writeFolderSyncConfig(config), nullptr);
    REQUIRE(back.has_value());
    REQUIRE(back->pairs.size() == 1);
    CHECK(back->pairs.front().ignore == QStringList{QStringLiteral(".thumbnails/"), QStringLiteral("*.tmp")});
    CHECK(back->pairs.front() == config.pairs.front());

    // A hand-edited file may carry anything; the caps and the trimming hold there too.
    const QByteArray json = writeFolderSyncConfig(config);
    QByteArray edited = json;
    edited.replace(".thumbnails/", "  .thumbnails/   ");
    edited.replace("\"*.tmp\"", "\"*.tmp\", \"*.tmp\", \"" + QByteArray(kMostSyncPattern + 1, 'a') + "\", \"\"");
    const std::optional<FolderSyncConfig> cleaned = parseFolderSyncConfig(edited, nullptr);
    REQUIRE(cleaned.has_value());
    REQUIRE(cleaned->pairs.size() == 1);
    CHECK(cleaned->pairs.front().ignore == QStringList{QStringLiteral(".thumbnails/"), QStringLiteral("*.tmp")});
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
    pair.ignore = QStringList{QStringLiteral("cache/")};
    pair.conflictPolicy = SyncConflictPolicy::RemoteWins;

    const SyncPair copy = copiedSyncPair(pair, QStringLiteral("second"), QStringLiteral("(copy)"));

    CHECK(copy.id == QStringLiteral("second"));
    // An unedited copy must not run the folder its original already runs.
    CHECK_FALSE(copy.enabled);
    CHECK(copy.lastRunAt == 0);
    CHECK(copy.name == pair.name + QStringLiteral(" (copy)"));
    // Everything the user set on the original travels with the copy.
    CHECK(copy.left == pair.left);
    CHECK(copy.right == pair.right);
    CHECK(copy.direction == SyncDirection::Up);
    CHECK(copy.conflictPolicy == SyncConflictPolicy::RemoteWins);
    CHECK(copy.ignore == pair.ignore);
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
    // The quarantine, the kept versions and the run lock sit in there and never travel, so the
    // picker must not offer them: a rule about them would look like it did something.
    std::filesystem::create_directories(root / ".gamescrcpy-sync" / "trash");
    {
        std::ofstream lock(root / ".gamescrcpy-sync.lock");
        lock << "x";
    }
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

TEST_CASE("a rule keeps a folder and everything under it, and the last line that speaks wins")
{
    const std::vector<GitIgnoreRule> rules = parseGitIgnoreRules(QStringLiteral(
        "# a note to the reader\n"
        "*.tmp\n"
        "build/\n"
        "!keep.tmp\n"
        "/top-only.log\n"
        "docs/**/draft.md\n"));

    CHECK(gitIgnoreMatches(rules, QStringLiteral("a.tmp"), false));
    CHECK(gitIgnoreMatches(rules, QStringLiteral("deep/down/a.tmp"), false));
    // '!' puts one name back, wherever it sits.
    CHECK_FALSE(gitIgnoreMatches(rules, QStringLiteral("keep.tmp"), false));
    CHECK_FALSE(gitIgnoreMatches(rules, QStringLiteral("deep/keep.tmp"), false));

    // A folder and everything below it, which is also what lets the scan stop walking there.
    CHECK(gitIgnoreMatches(rules, QStringLiteral("build"), true));
    CHECK(gitIgnoreMatches(rules, QStringLiteral("build/out/a.o"), false));

    // A leading '/' pins the rule to the pair's root.
    CHECK(gitIgnoreMatches(rules, QStringLiteral("top-only.log"), false));
    CHECK_FALSE(gitIgnoreMatches(rules, QStringLiteral("sub/top-only.log"), false));

    // '**' crosses folders.
    CHECK(gitIgnoreMatches(rules, QStringLiteral("docs/a/draft.md"), false));
    CHECK(gitIgnoreMatches(rules, QStringLiteral("docs/a/b/c/draft.md"), false));
    CHECK_FALSE(gitIgnoreMatches(rules, QStringLiteral("docs/a/b/final.md"), false));

    // Nothing to read means nothing is left behind, and an escaped '#' is a name.
    CHECK(parseGitIgnoreRules(QString()).empty());
    CHECK(parseGitIgnoreRules(QStringLiteral("# only a note\n")).empty());
    CHECK(gitIgnoreMatches(parseGitIgnoreRules(QStringLiteral("\\#hash.txt")), QStringLiteral("#hash.txt"), false));
}

TEST_CASE("choosing a folder leaves it out by its trailing slash, and only-that takes three lines")
{
    CHECK(gitIgnoreWithEntry(QStringList{}, QStringLiteral("pics"), true) == QStringList{"pics/"});
    CHECK(gitIgnoreWithEntry(QStringList{}, QStringLiteral("note.txt"), false) == QStringList{"note.txt"});
    // A leading slash is not part of a rule, and the same choice twice is the same rule.
    CHECK(gitIgnoreWithEntry(QStringList{"note.txt"}, QStringLiteral("/note.txt"), false)
          == QStringList{"note.txt"});

    // git cannot walk into a folder that is ignored, so "only this one" is everything, then the path
    // and its contents put back.
    CHECK(gitIgnoreOnlyEntry(QStringList{}, QStringLiteral("pics"), true)
          == QStringList({"/*", "!/pics", "!/pics/**"}));
    CHECK(gitIgnoreOnlyEntry(QStringList{}, QStringLiteral("note.txt"), false)
          == QStringList({"/*", "!/note.txt"}));

    CHECK(gitIgnoreWithoutEntry(QStringList{"a.tmp", "b.tmp"}, QStringLiteral("a.tmp")) == QStringList{"b.tmp"});
    CHECK(gitIgnoreWithoutEntry(QStringList{"a.tmp"}, QStringLiteral("gone")).size() == 1);
}

TEST_CASE("a pair set up before the ignore list keeps leaving the same things behind")
{
    const auto configOf = [](const QByteArray& filters) {
        const QByteArray json = QByteArray(R"({"format":"gamescrcpy.folder-sync","version":1,"pairs":[)")
            + R"({"id":"p-1","name":"Pics","serial":"R58M","local":"D:/Sync/Pics",)"
            + R"("remote":"/sdcard/DCIM/Pics","filters":)" + filters + "}]}";
        QString problem;
        const FolderSyncConfig config = parseFolderSyncConfig(json, &problem);
        CHECK(problem.isEmpty());
        return config;
    };

    // Everything travelled except the ignore list: it carries over as it was.
    const FolderSyncConfig plain = configOf(R"({"include":["**"],"exclude":["*.tmp","build/"]})");
    REQUIRE(plain.pairs.size() == 1);
    CHECK(plain.pairs.front().ignore == QStringList({"*.tmp", "build/"}));

    // Only two folders travelled: everything is left behind, and those two are put back.
    const FolderSyncConfig only = configOf(R"({"include":["DCIM/**","notes.txt"],"exclude":["*.tmp"]})");
    REQUIRE(only.pairs.size() == 1);
    CHECK(only.pairs.front().ignore
          == QStringList({"/*", "!/DCIM", "!/DCIM/**", "!/notes.txt", "*.tmp"}));

    // A pair stored by this version reads straight back.
    const FolderSyncConfig fresh = configOf(R"({"ignore":["cache/","!cache/keep.txt"]})");
    REQUIRE(fresh.pairs.size() == 1);
    CHECK(fresh.pairs.front().ignore == QStringList({"cache/", "!cache/keep.txt"}));
}
