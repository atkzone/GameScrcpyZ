#include "FileBookmarks.h"

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <doctest/doctest.h>

namespace {

using gs::app::FileBookmarks;
using gs::app::FileMemory;
using gs::app::FilePlace;

QByteArray memoryOf(const QString& id, const QString& json)
{
    Q_UNUSED(id)
    return json.toUtf8();
}

}

TEST_CASE("an empty files file means nothing is remembered")
{
    const FileMemory memory = gs::app::parseFileMemory({});
    CHECK(memory.devices.empty());
    CHECK(gs::app::writeFileMemory(memory).contains("gamescrcpy.files"));
}

TEST_CASE("a files file that cannot be read is reported and dropped")
{
    QString problem;
    const FileMemory memory = gs::app::parseFileMemory("{ this is not json", &problem);
    CHECK(memory.devices.empty());
    CHECK(!problem.isEmpty());

    problem.clear();
    CHECK(gs::app::parseFileMemory(R"({"format":"something.else","version":1})", &problem).devices.empty());
    CHECK(!problem.isEmpty());

    problem.clear();
    CHECK(gs::app::parseFileMemory(R"({"format":"gamescrcpy.files","version":99})", &problem).devices.empty());
    CHECK(problem.contains("newer"));
}

TEST_CASE("favorites are cleaned, deduplicated and capped on reading")
{
    // One short of the cap, so the entries appended below are the ones the cap has to judge: the
    // one that fits is kept, the one after it is refused.
    const int fillers = static_cast<int>(gs::app::kMostFavorites) - 1;
    QString favorites;
    for (int i = 0; i < fillers; ++i) {
        if (i > 0) {
            favorites += QLatin1Char(',');
        }
        favorites += QStringLiteral("\"/sdcard/Folder%1\"").arg(i);
    }
    // The conversion has to cover the whole concatenation: applying .toUtf8() to the last literal
    // only would leave a QString + QByteArray expression that has no operator+ (C2440).
    const QByteArray json =
        (QStringLiteral(R"({"format":"gamescrcpy.files","version":1,"devices":{"A":{"favorites":[)") +
         favorites +
         QStringLiteral(R"(,"/sdcard/DCIM/","/sdcard/DCIM","sdcard/Nope","/sdcard/../etc","","/sdcard/Extra"]}}})"))
            .toUtf8();

    const FileMemory memory = gs::app::parseFileMemory(json);
    REQUIRE(memory.devices.contains(QStringLiteral("A")));
    const FilePlace& place = memory.devices.at(QStringLiteral("A"));
    CHECK(place.favorites.size() == static_cast<qsizetype>(gs::app::kMostFavorites));
    CHECK(place.favorites.at(0) == QStringLiteral("/sdcard/Folder0"));
    CHECK(place.favorites.contains(QStringLiteral("/sdcard/DCIM")));
    CHECK(!place.favorites.contains(QStringLiteral("/sdcard/DCIM/")));
    CHECK(!place.favorites.contains(QStringLiteral("sdcard/Nope")));
    CHECK(!place.favorites.contains(QStringLiteral("/sdcard/../etc")));
    CHECK(!place.favorites.contains(QStringLiteral("/sdcard/Extra")));
    CHECK(std::count(place.favorites.begin(), place.favorites.end(), QStringLiteral("/sdcard/DCIM")) == 1);
}

TEST_CASE("a place that remembers nothing is not stored")
{
    const QByteArray json = R"({"format":"gamescrcpy.files","version":1,"devices":{
        "Empty":{},
        "Kept":{"lastFolder":"/sdcard/Music"}}})";
    const FileMemory memory = gs::app::parseFileMemory(json);
    CHECK(!memory.devices.contains(QStringLiteral("Empty")));
    CHECK(memory.devices.at(QStringLiteral("Kept")).lastFolder == QStringLiteral("/sdcard/Music"));
}

TEST_CASE("a place survives a write and a read")
{
    FileMemory memory;
    FilePlace place;
    place.favorites = {QStringLiteral("/sdcard/DCIM"), QStringLiteral("/sdcard/Music")};
    place.lastFolder = QStringLiteral("/sdcard/DCIM/Camera");
    place.pinned = true;
    place.rememberLast = true;
    memory.devices.emplace(QStringLiteral("serial-1"), place);

    const QByteArray written = gs::app::writeFileMemory(memory);
    const FileMemory read = gs::app::parseFileMemory(written);
    REQUIRE(read.devices.contains(QStringLiteral("serial-1")));
    CHECK(read.devices.at(QStringLiteral("serial-1")) == place);
}

TEST_CASE("defaults are left out of the file")
{
    FileMemory memory;
    memory.devices.emplace(QStringLiteral("A"), FilePlace{});
    const QByteArray written = gs::app::writeFileMemory(memory);
    CHECK(!written.contains("pinned"));
    CHECK(!written.contains("rememberLast"));
    CHECK(!written.contains("lastFolder"));
}

TEST_CASE("adding a favorite refuses what cannot work")
{
    FilePlace place;
    CHECK(gs::app::addFavorite(place, QStringLiteral("/sdcard/DCIM")));
    CHECK(place.favorites == QStringList{QStringLiteral("/sdcard/DCIM")});
    CHECK(!gs::app::addFavorite(place, QStringLiteral("/sdcard/DCIM")));
    CHECK(!gs::app::addFavorite(place, QStringLiteral("/sdcard/DCIM/")));
    CHECK(!gs::app::addFavorite(place, QStringLiteral("/data/local/tmp")));
    CHECK(!gs::app::addFavorite(place, QString()));

    FilePlace full;
    for (int i = 0; i < static_cast<int>(gs::app::kMostFavorites); ++i) {
        REQUIRE(gs::app::addFavorite(full, QStringLiteral("/sdcard/F%1").arg(i)));
    }
    CHECK(!gs::app::addFavorite(full, QStringLiteral("/sdcard/OneMore")));

    CHECK(gs::app::removeFavorite(full, QStringLiteral("/sdcard/F0")));
    CHECK(!gs::app::removeFavorite(full, QStringLiteral("/sdcard/F0")));
    CHECK(full.favorites.size() == static_cast<qsizetype>(gs::app::kMostFavorites) - 1);
}

TEST_CASE("a favorite is titled by its last folder")
{
    CHECK(gs::app::favoriteTitle(QStringLiteral("/sdcard")).isEmpty());
    CHECK(gs::app::favoriteTitle(QStringLiteral("/sdcard/")) .isEmpty());
    CHECK(gs::app::favoriteTitle(QStringLiteral("/sdcard/DCIM/Camera")) == QStringLiteral("Camera"));
    CHECK(gs::app::favoriteTitle(QStringLiteral("nonsense")).isEmpty());
}

TEST_CASE("the remembered folder is used only when it can be")
{
    FilePlace place;
    place.lastFolder = QStringLiteral("/sdcard/DCIM");
    CHECK(gs::app::rememberedFolder(place, QStringLiteral("/sdcard")) == QStringLiteral("/sdcard/DCIM"));

    place.rememberLast = false;
    CHECK(gs::app::rememberedFolder(place, QStringLiteral("/sdcard")) == QStringLiteral("/sdcard"));

    place.rememberLast = true;
    place.lastFolder = QStringLiteral("/sdcard/../etc");
    CHECK(gs::app::rememberedFolder(place, QStringLiteral("/sdcard")) == QStringLiteral("/sdcard"));

    place.lastFolder.clear();
    CHECK(gs::app::rememberedFolder(place, QStringLiteral("/sdcard")) == QStringLiteral("/sdcard"));
}

TEST_CASE("a folder that has gone climbs one step at a time")
{
    const QString root = QStringLiteral("/sdcard");
    CHECK(gs::app::restoreFallback(QStringLiteral("/sdcard/A/B/C"), root) == QStringLiteral("/sdcard/A/B"));
    CHECK(gs::app::restoreFallback(QStringLiteral("/sdcard/A"), root) == root);
    CHECK(gs::app::restoreFallback(root, root) == root);
    CHECK(gs::app::restoreFallback(QStringLiteral("/data/local/tmp"), root) == root);
}

TEST_CASE("bookmarks keep their place between runs")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("serial-1"));
        CHECK(bookmarks.favorites().isEmpty());
        CHECK(bookmarks.rememberLast());

        bookmarks.add(QStringLiteral("/sdcard/DCIM"));
        bookmarks.add(QStringLiteral("/sdcard/Music"));
        bookmarks.add(QStringLiteral("/sdcard/DCIM"));
        CHECK(bookmarks.favorites().size() == 2);
        CHECK(bookmarks.contains(QStringLiteral("/sdcard/DCIM")));
        CHECK(bookmarks.title(QStringLiteral("/sdcard/DCIM")) == QStringLiteral("DCIM"));

        bookmarks.toggle(QStringLiteral("/sdcard/Music"));
        CHECK(!bookmarks.contains(QStringLiteral("/sdcard/Music")));

        bookmarks.setPinned(true);
        bookmarks.setRememberLast(true);
        bookmarks.rememberFolder(QStringLiteral("serial-1"), QStringLiteral("/sdcard/DCIM/Camera"));
        CHECK(bookmarks.lastFolderFor(QStringLiteral("serial-1")) == QStringLiteral("/sdcard/DCIM/Camera"));

        bookmarks.setRememberLast(false);
        CHECK(bookmarks.lastFolderFor(QStringLiteral("serial-1")).isEmpty());
        bookmarks.rememberFolder(QStringLiteral("serial-1"), QStringLiteral("/sdcard/Music"));
        CHECK(bookmarks.lastFolderFor(QStringLiteral("serial-1")).isEmpty());
    }
    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("serial-1"));
        CHECK(bookmarks.favorites() == QStringList{QStringLiteral("/sdcard/DCIM")});
        CHECK(bookmarks.pinned());
        CHECK(!bookmarks.rememberLast());
        // Another phone starts empty.
        bookmarks.openDevice(QStringLiteral("serial-2"));
        CHECK(bookmarks.favorites().isEmpty());
        CHECK(!bookmarks.pinned());
        CHECK(bookmarks.rememberLast());
    }
}
