#include "FolderSyncScan.h"

#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <doctest/doctest.h>

#include <map>

namespace {

using namespace gs::app;

SyncPair pairOf()
{
    SyncPair pair;
    pair.id = QStringLiteral("p");
    return pair;
}

void writeFile(const QString& path, int bytes)
{
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(QByteArray(bytes, 'x'));
}

SyncListing listing(std::initializer_list<std::pair<const char*, SyncEntry>> entries)
{
    SyncListing out;
    for (const auto& [name, entry] : entries) {
        out.entries.emplace_back(QString::fromLatin1(name), entry);
    }
    return out;
}

SyncEntry fileEntry(std::int64_t size, std::int64_t mtime)
{
    return SyncEntry{.size = size, .mtime = mtime, .mode = 0644};
}

SyncEntry dirEntry()
{
    return SyncEntry{.mtime = 1, .mode = 0755, .directory = true};
}

}

TEST_CASE("a local folder is walked without its bookkeeping")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    REQUIRE(QDir(folder.path()).mkpath(QStringLiteral("DCIM/2026")));
    REQUIRE(QDir(folder.path()).mkpath(QStringLiteral(".gamescrcpy-sync/trash/20261127")));
    writeFile(folder.filePath(QStringLiteral("DCIM/a.png")), 10);
    writeFile(folder.filePath(QStringLiteral("DCIM/2026/b.png")), 20);
    writeFile(folder.filePath(QStringLiteral("top.txt")), 5);
    writeFile(folder.filePath(QStringLiteral(".gamescrcpy-sync/trash/20261127/c.png")), 30);
    writeFile(folder.filePath(QStringLiteral(".gamescrcpy-sync.lock")), 2);

    const SyncScanResult result = scanLocalFolder(std::filesystem::path(folder.path().toStdWString()), pairOf());
    CHECK(result.ok());
    CHECK(result.tree.count(QStringLiteral("DCIM")) == 1);
    CHECK(result.tree.at(QStringLiteral("DCIM")).directory);
    CHECK(result.tree.count(QStringLiteral("DCIM/2026/b.png")) == 1);
    CHECK(result.tree.at(QStringLiteral("DCIM/2026/b.png")).size == 20);
    CHECK(result.tree.at(QStringLiteral("DCIM/a.png")).size == 10);
    CHECK(result.tree.at(QStringLiteral("top.txt")).size == 5);
    CHECK(result.tree.count(QStringLiteral(".gamescrcpy-sync")) == 0);
    CHECK(result.tree.count(QStringLiteral(".gamescrcpy-sync.lock")) == 0);
    CHECK(result.tree.size() == 5); // DCIM, DCIM/2026, two pictures, top.txt
}

TEST_CASE("a local walk follows the pair's filters")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    REQUIRE(QDir(folder.path()).mkpath(QStringLiteral("DCIM")));
    REQUIRE(QDir(folder.path()).mkpath(QStringLiteral("Music")));
    writeFile(folder.filePath(QStringLiteral("DCIM/a.png")), 10);
    writeFile(folder.filePath(QStringLiteral("DCIM/a.png.tmp")), 10);
    writeFile(folder.filePath(QStringLiteral("Music/b.mp3")), 10);

    SyncPair pair = pairOf();
    pair.ignore = {QStringLiteral("*.tmp")};
    const SyncScanResult excluded = scanLocalFolder(std::filesystem::path(folder.path().toStdWString()), pair);
    CHECK(excluded.tree.count(QStringLiteral("DCIM/a.png.tmp")) == 0);
    CHECK(excluded.tree.count(QStringLiteral("DCIM/a.png")) == 1);

    // Only DCIM travels: everything left behind, then DCIM put back with its contents.
    pair.ignore = {QStringLiteral("/*"), QStringLiteral("!/DCIM"), QStringLiteral("!/DCIM/**")};
    const SyncScanResult only = scanLocalFolder(std::filesystem::path(folder.path().toStdWString()), pair);
    CHECK(only.tree.count(QStringLiteral("DCIM/a.png")) == 1);
    CHECK(only.tree.count(QStringLiteral("Music/b.mp3")) == 0);
    CHECK(only.tree.count(QStringLiteral("Music")) == 0);
}

TEST_CASE("a local folder that is not there says so instead of pretending to be empty")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path missing(folder.filePath(QStringLiteral("nope")).toStdWString());
    const SyncScanResult result = scanLocalFolder(missing, pairOf());
    CHECK_FALSE(result.ok());
    CHECK(result.problem == QStringLiteral("local folder is missing"));
    CHECK(result.tree.empty());
}

TEST_CASE("a local walk stops before it eats memory")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    for (int i = 0; i < 5; ++i) {
        writeFile(folder.filePath(QStringLiteral("f%1.png").arg(i)), 1);
    }
    const SyncScanResult limited = scanLocalFolder(std::filesystem::path(folder.path().toStdWString()), pairOf(),
                                                   SyncScanLimits{.mostEntries = 2, .mostDepth = 32});
    CHECK_FALSE(limited.ok());
    CHECK(limited.problem == QStringLiteral("Too many files"));
    CHECK(limited.tree.size() == 2);
}

TEST_CASE("the phone is walked one listing at a time")
{
    std::map<QString, SyncListing> folders;
    folders.insert_or_assign(QStringLiteral("/sdcard/DCIM"),
                             listing({{"Photos", dirEntry()}, {"a.png", fileEntry(10, 100)}}));
    folders.insert_or_assign(QStringLiteral("/sdcard/DCIM/Photos"),
                             listing({{"b.png", fileEntry(20, 200)}, {"c.tmp", fileEntry(1, 1)}}));

    SyncPair pair = pairOf();
    pair.ignore = {QStringLiteral("*.tmp")};
    const SyncScanResult result = scanRemoteFolder(
        QStringLiteral("/sdcard/DCIM"), pair,
        [&folders](const QString& folder) {
            const auto it = folders.find(folder);
            return it == folders.end() ? SyncListing{.problem = QStringLiteral("no such folder")} : it->second;
        });
    CHECK(result.ok());
    CHECK(result.tree.count(QStringLiteral("Photos")) == 1);
    CHECK(result.tree.at(QStringLiteral("Photos")).directory);
    CHECK(result.tree.count(QStringLiteral("Photos/b.png")) == 1);
    CHECK(result.tree.at(QStringLiteral("Photos/b.png")).size == 20);
    CHECK(result.tree.count(QStringLiteral("Photos/c.tmp")) == 0);
    CHECK(result.tree.count(QStringLiteral("a.png")) == 1);
    CHECK(result.tree.size() == 3);
}

TEST_CASE("a folder the phone refuses is reported and the rest still gets scanned")
{
    const SyncScanResult result = scanRemoteFolder(
        QStringLiteral("/sdcard/DCIM"), pairOf(),
        [](const QString& folder) {
            if (folder == QLatin1String("/sdcard/DCIM")) {
                return listing({{"a.png", fileEntry(10, 100)}, {"locked", dirEntry()}});
            }
            return SyncListing{.problem = QStringLiteral("Permission denied")};
        });
    CHECK_FALSE(result.ok());
    CHECK(result.problem == QStringLiteral("Permission denied"));
    CHECK(result.tree.count(QStringLiteral("a.png")) == 1);
    CHECK(result.tree.count(QStringLiteral("locked")) == 1);
}

TEST_CASE("the remote walk keeps to the depth and entry limits")
{
    std::map<QString, SyncListing> folders;
    folders.insert_or_assign(QStringLiteral("/sdcard/x"), listing({{"a", dirEntry()}}));
    folders.insert_or_assign(QStringLiteral("/sdcard/x/a"), listing({{"b", dirEntry()}}));
    folders.insert_or_assign(QStringLiteral("/sdcard/x/a/b"), listing({{"c.png", fileEntry(1, 1)}}));
    const auto lister = [&folders](const QString& folder) {
        const auto it = folders.find(folder);
        return it == folders.end() ? SyncListing{} : it->second;
    };

    const SyncScanResult shallow = scanRemoteFolder(QStringLiteral("/sdcard/x"), pairOf(), lister,
                                                    SyncScanLimits{.mostEntries = 200000, .mostDepth = 1});
    CHECK(shallow.tree.count(QStringLiteral("a")) == 1);
    CHECK(shallow.tree.count(QStringLiteral("a/b")) == 1);
    CHECK(shallow.tree.count(QStringLiteral("a/b/c.png")) == 0);

    const SyncScanResult wide = scanRemoteFolder(QStringLiteral("/sdcard/x"), pairOf(), lister,
                                                 SyncScanLimits{.mostEntries = 2, .mostDepth = 32});
    CHECK_FALSE(wide.ok());
    CHECK(wide.problem == QStringLiteral("Too many files"));
    CHECK(wide.tree.size() == 2);
}

TEST_CASE("names that would leave the folder are not taken from a listing")
{
    const SyncScanResult result = scanRemoteFolder(
        QStringLiteral("/sdcard/x"), pairOf(),
        [](const QString&) {
            return listing({{"../up.png", fileEntry(1, 1)}, {"/abs.png", fileEntry(1, 1)}, {".", dirEntry()},
                            {"ok.png", fileEntry(1, 1)}});
        });
    REQUIRE(result.tree.size() == 1);
    CHECK(result.tree.count(QStringLiteral("ok.png")) == 1);

    const SyncScanResult noRoot =
        scanRemoteFolder(QString(), pairOf(), [](const QString&) { return SyncListing{}; });
    CHECK_FALSE(noRoot.ok());
    CHECK(noRoot.problem == QStringLiteral("no folder on the phone"));
}
