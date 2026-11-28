#include "FolderSyncState.h"

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>

namespace {

using namespace gs::app;

SyncEntry file(std::int64_t size, std::int64_t mtime, std::int32_t mode = 0644)
{
    return SyncEntry{.size = size, .mtime = mtime, .mode = mode};
}

FolderSyncState sampleState()
{
    FolderSyncState state;
    state.pairId = QStringLiteral("p-01HX9Z3K7Q");
    state.generatedAt = 1764260000;
    state.entries.insert_or_assign(
        QStringLiteral("2026/11/a.png"),
        SyncBaselineEntry{.local = file(184320, 1764250000),
                          .remote = file(184320, 1764250000),
                          .syncedAt = 1764260000});
    state.entries.insert_or_assign(QStringLiteral("DCIM"),
                                   SyncBaselineEntry{.local = SyncEntry{.directory = true},
                                                     .remote = SyncEntry{.directory = true},
                                                     .syncedAt = 1764260000});
    return state;
}

}

TEST_CASE("a baseline survives being written and read")
{
    const FolderSyncState state = sampleState();
    const QByteArray json = writeFolderSyncState(state);
    CHECK(json.contains("\"gamescrcpy.folder-sync.state\""));

    QString problem;
    const FolderSyncState back = parseFolderSyncState(json, &problem);
    CHECK(problem.isEmpty());
    CHECK(back == state);
    REQUIRE(back.entries.count(QStringLiteral("2026/11/a.png")) == 1);
    CHECK(back.entries.at(QStringLiteral("2026/11/a.png")).local.size == 184320);
    CHECK(back.entries.at(QStringLiteral("DCIM")).remote.directory);
}

TEST_CASE("a baseline reaches the disk and comes back")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file(folder.filePath(QStringLiteral("p.state.json")).toStdWString());

    QString problem;
    CHECK(loadFolderSyncState(file, &problem).entries.empty());
    CHECK(problem.isEmpty()); // the first run of a pair has no baseline yet

    const FolderSyncState state = sampleState();
    REQUIRE(saveFolderSyncState(file, state));
    CHECK(QFile::exists(folder.filePath(QStringLiteral("p.state.json"))));
    CHECK(loadFolderSyncState(file, &problem) == state);
    CHECK(problem.isEmpty());

    // The limit that protects memory also applies to a file read from the disk.
    CHECK(loadFolderSyncState(file, &problem, 1).entries.size() == 1);

    QFile broken(folder.filePath(QStringLiteral("p.state.json")));
    REQUIRE(broken.open(QIODevice::WriteOnly | QIODevice::Truncate));
    broken.write("{not json");
    broken.close();
    CHECK(loadFolderSyncState(file, &problem).entries.empty());
    CHECK_FALSE(problem.isEmpty());
}

TEST_CASE("the first run's baseline is written even though its folder does not exist yet")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    // The state file lives under <data>/folder-sync/, a folder nothing else has made before the very
    // first run of a pair. Losing this write makes the run move every file and then forget it, so the
    // next run pulls back whatever the user has deleted since.
    const std::filesystem::path file =
        std::filesystem::path(folder.path().toStdWString()) / L"folder-sync" / L"p.state.json";
    REQUIRE_FALSE(std::filesystem::exists(file.parent_path()));

    const FolderSyncState state = sampleState();
    CHECK(saveFolderSyncState(file, state));
    CHECK(std::filesystem::exists(file));
    QString problem;
    CHECK(loadFolderSyncState(file, &problem) == state);
    CHECK(problem.isEmpty());
}

TEST_CASE("a damaged baseline reads as empty, never as something wrong"){
    QString problem;
    // No file yet is the normal first run.
    CHECK(parseFolderSyncState(QByteArray(), &problem).entries.empty());
    CHECK(problem.isEmpty());

    CHECK(parseFolderSyncState(QByteArrayLiteral("{"), &problem).entries.empty());
    CHECK_FALSE(problem.isEmpty());

    problem.clear();
    const QByteArray foreign = R"({"format":"gamescrcpy.files","version":1,"entries":{}})";
    CHECK(parseFolderSyncState(foreign, &problem).entries.empty());
    CHECK(problem.contains(QStringLiteral("not a folder sync baseline")));

    problem.clear();
    const QByteArray newer = R"({"format":"gamescrcpy.folder-sync.state","version":9,"entries":{}})";
    CHECK(parseFolderSyncState(newer, &problem).entries.empty());
    CHECK(problem.contains(QStringLiteral("newer")));

    // Entries that could point anywhere, or that are missing a side, are dropped one by one.
    const QByteArray partlyBad = R"({
        "format": "gamescrcpy.folder-sync.state",
        "version": 1,
        "pairId": "p",
        "entries": {
            "../escape.png": {"local": {"size": 1, "mtime": 1}, "remote": {"size": 1, "mtime": 1}},
            "/root.png": {"local": {"size": 1, "mtime": 1}, "remote": {"size": 1, "mtime": 1}},
            "no-remote.png": {"local": {"size": 1, "mtime": 1}},
            "negative.png": {"local": {"size": -5, "mtime": 1}, "remote": {"size": -5, "mtime": 1}},
            "good.png": {"local": {"size": 3, "mtime": 10}, "remote": {"size": 4, "mtime": 11}, "syncedAt": 12}
        }
    })";
    problem.clear();
    const FolderSyncState state = parseFolderSyncState(partlyBad, &problem);
    REQUIRE(state.entries.size() == 1);
    CHECK(state.entries.count(QStringLiteral("good.png")) == 1);
    CHECK(state.entries.at(QStringLiteral("good.png")).remote.size == 4);
    CHECK(state.pairId == QStringLiteral("p"));
}

TEST_CASE("a baseline stops at the entry limit instead of eating memory")
{
    QByteArray json = R"({"format":"gamescrcpy.folder-sync.state","version":1,"pairId":"p","entries":{)";
    for (int i = 0; i < 6; ++i) {
        if (i > 0) {
            json.append(',');
        }
        json.append(QStringLiteral("\"f%1.png\":{\"local\":{\"size\":1,\"mtime\":1},"
                                   "\"remote\":{\"size\":1,\"mtime\":1}}")
                        .arg(i)
                        .toUtf8());
    }
    json.append("}}");
    QString problem;
    CHECK(parseFolderSyncState(json, &problem).entries.size() == 6);
    CHECK(parseFolderSyncState(json, &problem, 2).entries.size() == 2);
    CHECK(problem.isEmpty()); // a cut baseline is still a usable one
}

TEST_CASE("the baseline trees show each side as it was")
{
    const FolderSyncState state = sampleState();
    const SyncTree local = baselineLocalTree(state);
    const SyncTree remote = baselineRemoteTree(state);
    REQUIRE(local.size() == 2);
    REQUIRE(remote.size() == 2);
    CHECK(local.at(QStringLiteral("2026/11/a.png")).mtime == 1764250000);
    CHECK(remote.at(QStringLiteral("DCIM")).directory);
    CHECK(planFolderSync(SyncPair{}, local, remote, local, remote).size() == 2);
}

TEST_CASE("recordSynced folds each action the way the next run needs")
{
    FolderSyncState state;
    const QString rel = QStringLiteral("a.png");
    const SyncEntry local = file(10, 100);
    const SyncEntry remote = file(11, 120);

    SUBCASE("a finished copy becomes the new agreement")
    {
        recordSynced(state, SyncAction::Push, rel, local, remote, 500);
        REQUIRE(state.entries.size() == 1);
        CHECK(state.entries.at(rel) == SyncBaselineEntry{.local = local, .remote = remote, .syncedAt = 500});
        recordSynced(state, SyncAction::Adopt, rel, local, local, 600);
        CHECK(state.entries.at(rel).syncedAt == 600);
        CHECK(state.entries.at(rel).remote == local);
    }

    SUBCASE("a conflict keeps the old agreement so the next run sees it again")
    {
        state.entries.insert_or_assign(rel, SyncBaselineEntry{.local = local, .remote = local, .syncedAt = 100});
        recordSynced(state, SyncAction::Conflict, rel, local, remote, 500);
        CHECK(state.entries.at(rel).syncedAt == 100);
        recordSynced(state, SyncAction::Skipped, rel, local, remote, 500);
        CHECK(state.entries.at(rel).syncedAt == 100);
        recordSynced(state, SyncAction::None, rel, local, remote, 500);
        CHECK(state.entries.at(rel).syncedAt == 100);
    }

    SUBCASE("a deletion and a forget leave nothing to compare")
    {
        state.entries.insert_or_assign(rel, SyncBaselineEntry{.local = local, .remote = local, .syncedAt = 100});
        for (const SyncAction action : {SyncAction::QuarantineLocal, SyncAction::DeleteLocal, SyncAction::TrashRemote,
                                        SyncAction::DeleteRemote, SyncAction::Forget}) {
            state.entries.insert_or_assign(rel, SyncBaselineEntry{.local = local, .remote = local, .syncedAt = 100});
            recordSynced(state, action, rel, std::nullopt, std::nullopt, 500);
            CHECK(state.entries.count(rel) == 0);
        }
    }

    SUBCASE("a copy that only arrived on one side cannot be an agreement")
    {
        state.entries.insert_or_assign(rel, SyncBaselineEntry{.local = local, .remote = local, .syncedAt = 100});
        recordSynced(state, SyncAction::Push, rel, local, std::nullopt, 500);
        CHECK(state.entries.count(rel) == 0);
    }
}

TEST_CASE("a state file name cannot climb out of the state folder")
{
    CHECK(syncStateFileName(QStringLiteral("p-01HX9Z3K7Q")) == QStringLiteral("p-01HX9Z3K7Q.state.json"));
    const QString escape = syncStateFileName(QStringLiteral("../../etc/passwd"));
    CHECK_FALSE(escape.contains(u'/'));
    CHECK_FALSE(escape.contains(u'\\'));
    CHECK_FALSE(escape.startsWith(u'.'));
    CHECK(escape.endsWith(QStringLiteral(".state.json")));

    const QString empty = syncStateFileName(QString());
    CHECK(empty == QStringLiteral("pair.state.json"));

    const QString longName = syncStateFileName(QString(200, QChar(u'a')));
    CHECK(longName.size() == 64 + 11);
}
