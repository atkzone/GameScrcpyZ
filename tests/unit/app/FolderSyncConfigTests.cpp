#include "FolderSync.h"

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <doctest/doctest.h>

#include <filesystem>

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
