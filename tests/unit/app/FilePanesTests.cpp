#include "FileBookmarks.h"
#include "FilePanes.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include <doctest/doctest.h>

#include <filesystem>
#include <initializer_list>
#include <limits>

namespace {

using gs::app::FileBookmarks;
using gs::app::FilePaneTabs;
using gs::app::FilePanes;
using gs::app::FilePanesState;
using gs::app::FileTab;

const QString kRoot = QStringLiteral("/sdcard");

FilePaneTabs paneOf(std::initializer_list<const char*> paths)
{
    FilePaneTabs pane;
    for (const char* path : paths) {
        pane.tabs.push_back(FileTab{.path = QString::fromLatin1(path)});
    }
    return pane;
}

}

TEST_CASE("a split keeps both panes visible")
{
    CHECK(gs::app::clampSplitRatio(0.5) == doctest::Approx(0.5));
    CHECK(gs::app::clampSplitRatio(0.1) == doctest::Approx(0.25));
    CHECK(gs::app::clampSplitRatio(0.9) == doctest::Approx(0.75));
    CHECK(gs::app::clampSplitRatio(-3.0) == doctest::Approx(0.25));
    CHECK(gs::app::clampSplitRatio(12.0) == doctest::Approx(0.75));
    CHECK(gs::app::clampSplitRatio(std::numeric_limits<double>::quiet_NaN()) == doctest::Approx(0.5));
    CHECK(gs::app::clampSplitRatio(std::numeric_limits<double>::infinity()) == doctest::Approx(0.5));
}

TEST_CASE("the split direction falls back to side by side")
{
    CHECK(gs::app::cleanSplitOrientation(QStringLiteral("horizontal")) == QStringLiteral("horizontal"));
    CHECK(gs::app::cleanSplitOrientation(QStringLiteral("vertical")) == QStringLiteral("vertical"));
    CHECK(gs::app::cleanSplitOrientation(QStringLiteral("Horizontal")) == QStringLiteral("vertical"));
    CHECK(gs::app::cleanSplitOrientation(QString()) == QStringLiteral("vertical"));
    CHECK(gs::app::cleanSplitOrientation(QStringLiteral("diagonal")) == QStringLiteral("vertical"));
}

TEST_CASE("a tab is titled by its last folder")
{
    CHECK(gs::app::tabTitle(kRoot, kRoot).isEmpty());
    CHECK(gs::app::tabTitle(QStringLiteral("/sdcard/"), kRoot).isEmpty());
    CHECK(gs::app::tabTitle(QStringLiteral("/sdcard/DCIM/Camera"), kRoot) == QStringLiteral("Camera"));
    CHECK(gs::app::tabTitle(QStringLiteral("nonsense"), kRoot).isEmpty());
    CHECK(gs::app::tabTitle(QStringLiteral("/sdcard/../etc"), kRoot).isEmpty());
}

TEST_CASE("tabs are added up to the limit")
{
    FilePaneTabs pane;
    CHECK(gs::app::addFileTab(pane, QStringLiteral("sdcard/Nope")) == -1);
    CHECK(gs::app::addFileTab(pane, QStringLiteral("/sdcard/../etc")) == -1);
    CHECK(gs::app::addFileTab(pane, QString()) == -1);
    CHECK(gs::app::addFileTab(pane, QStringLiteral("/sdcard/DCIM")) == 0);
    CHECK(pane.tabs.front().path == QStringLiteral("/sdcard/DCIM"));
    CHECK(pane.tabs.front().id == QStringLiteral("tab-1"));
    CHECK(pane.active == 0);

    // A plain new tab copies the folder the user is looking at, even when it is already open.
    CHECK(gs::app::addFileTab(pane, QStringLiteral("/sdcard/DCIM/")) == 1);
    CHECK(pane.tabs.size() == 2);
    CHECK(pane.tabs.back().id == QStringLiteral("tab-2"));

    // Reusing activates the one that is there rather than opening a second copy.
    CHECK(gs::app::addFileTab(pane, QStringLiteral("/sdcard/DCIM"), true) == 0);
    CHECK(pane.active == 0);
    CHECK(pane.tabs.size() == 2);

    while (pane.tabs.size() < gs::app::kMostTabs) {
        REQUIRE(gs::app::addFileTab(pane, QStringLiteral("/sdcard/F%1").arg(pane.tabs.size())) >= 0);
    }
    CHECK(pane.tabs.size() == gs::app::kMostTabs);
    CHECK(gs::app::addFileTab(pane, QStringLiteral("/sdcard/OneMore")) == -1);
    CHECK(gs::app::addFileTab(pane, QStringLiteral("/sdcard/DCIM"), true) >= 0);
}

TEST_CASE("closing the last tab goes back to the phone's storage")
{
    FilePaneTabs pane = paneOf({"/sdcard/DCIM"});
    CHECK(gs::app::closeFileTab(pane, 0, kRoot));
    CHECK(pane.tabs.size() == 1);
    CHECK(pane.tabs.front().path == kRoot);
    CHECK(pane.active == 0);
    // Already at the root: there is nothing left to close, so nothing is written.
    CHECK(!gs::app::closeFileTab(pane, 0, kRoot));
    CHECK(!gs::app::closeFileTab(pane, 3, kRoot));
    CHECK(!gs::app::closeFileTab(pane, -1, kRoot));
}

TEST_CASE("closing a tab keeps a sensible neighbour active")
{
    FilePaneTabs pane = paneOf({"/sdcard/A", "/sdcard/B", "/sdcard/C"});
    pane.active = 2;
    CHECK(gs::app::closeFileTab(pane, 2, kRoot));
    CHECK(pane.tabs.size() == 2);
    CHECK(pane.active == 1);
    CHECK(pane.tabs.back().path == QStringLiteral("/sdcard/B"));

    pane.active = 1;
    CHECK(gs::app::closeFileTab(pane, 0, kRoot));
    CHECK(pane.active == 0);
    CHECK(pane.tabs.front().path == QStringLiteral("/sdcard/B"));

    pane = paneOf({"/sdcard/A", "/sdcard/B"});
    pane.active = 0;
    CHECK(gs::app::closeFileTab(pane, 1, kRoot));
    CHECK(pane.active == 0);
}

TEST_CASE("the active tab follows the folder")
{
    FilePaneTabs pane = paneOf({"/sdcard/A", "/sdcard/B"});
    pane.active = 1;
    CHECK(gs::app::setActiveFolder(pane, QStringLiteral("/sdcard/B/C")));
    CHECK(pane.tabs.at(1).path == QStringLiteral("/sdcard/B/C"));
    CHECK(pane.tabs.at(0).path == QStringLiteral("/sdcard/A"));
    CHECK(!gs::app::setActiveFolder(pane, QStringLiteral("/sdcard/B/C")));
    CHECK(!gs::app::setActiveFolder(pane, QStringLiteral("nonsense")));
    CHECK(gs::app::activeTabPath(pane) == QStringLiteral("/sdcard/B/C"));

    FilePaneTabs empty;
    CHECK(!gs::app::setActiveFolder(empty, QStringLiteral("/sdcard")));
    CHECK(gs::app::activeTabPath(empty).isEmpty());
}

TEST_CASE("activation is refused when nothing would change")
{
    FilePaneTabs pane = paneOf({"/sdcard/A", "/sdcard/B"});
    CHECK(gs::app::activateFileTab(pane, 1));
    CHECK(pane.active == 1);
    CHECK(!gs::app::activateFileTab(pane, 1));
    CHECK(!gs::app::activateFileTab(pane, 5));
    CHECK(!gs::app::activateFileTab(pane, -1));
}

TEST_CASE("panes keep their own tabs, and switching direction keeps them")
{
    FilePanesState state;
    state.panes[0].tabs = {FileTab{.path = QStringLiteral("/sdcard/A")}};
    state.panes[0].active = 0;
    state.panes[1].tabs = {FileTab{.path = QStringLiteral("/sdcard/B")}, FileTab{.path = QStringLiteral("/sdcard/C")}};
    state.panes[1].active = 1;

    CHECK(gs::app::addFileTab(state.panes[0], QStringLiteral("/sdcard/A2")) == 1);
    CHECK(state.panes[1].tabs.size() == 2);
    CHECK(state.panes[1].active == 1);

    state.split = true;
    state.orientation = QStringLiteral("horizontal");
    gs::app::cleanFilePanes(state, kRoot);
    CHECK(state.panes[0].tabs.size() == 2);
    CHECK(state.panes[1].tabs.size() == 2);
    CHECK(state.panes[1].active == 1);
    CHECK(state.orientation == QStringLiteral("horizontal"));
    CHECK(state.split);
}

TEST_CASE("reading tabs drops what cannot be used")
{
    const QByteArray json = R"({"format":"gamescrcpy.files","version":1,"devices":{"A":{"panes":{
        "panes":[{"tabs":["/sdcard/DCIM","/sdcard/DCIM","/sdcard/../etc","sdcard/Nope","/sdcard/Music"],"active":7},
                 {"tabs":["/sdcard/Obb"],"active":-2}],
        "ratio":0.95,"orientation":"sideways","split":true,"focus":5}}}})";
    const gs::app::FileMemory memory = gs::app::parseFileMemory(json);
    REQUIRE(memory.devices.contains(QStringLiteral("A")));
    const FilePanesState& state = memory.devices.at(QStringLiteral("A")).panes;

    CHECK(state.panes[0].tabs.size() == 2);
    CHECK(state.panes[0].tabs.at(0).path == QStringLiteral("/sdcard/DCIM"));
    CHECK(state.panes[0].tabs.at(1).path == QStringLiteral("/sdcard/Music"));
    CHECK(state.panes[0].tabs.at(0).id == QStringLiteral("tab-1"));
    CHECK(state.panes[0].active == 1);
    CHECK(state.panes[1].tabs.size() == 1);
    CHECK(state.panes[1].tabs.front().path == QStringLiteral("/sdcard/Obb"));
    CHECK(state.panes[1].active == 0);
    CHECK(state.ratio == doctest::Approx(0.75));
    CHECK(state.orientation == QStringLiteral("vertical"));
    CHECK(state.split);
    CHECK(state.focus == 1);
}

TEST_CASE("a pane left without tabs starts at the root")
{
    const gs::app::FileMemory memory = gs::app::parseFileMemory(
        R"({"format":"gamescrcpy.files","version":1,"devices":{"A":{"panes":{"panes":[{"tabs":[]}]}}}})");
    REQUIRE(memory.devices.contains(QStringLiteral("A")));
    const FilePanesState& state = memory.devices.at(QStringLiteral("A")).panes;
    CHECK(state.panes[0].tabs.size() == 1);
    CHECK(state.panes[0].tabs.front().path == kRoot);
    // The second pane stays empty: it is only drawn once the split is on, and inventing a tab there
    // would make a phone that was never split look like it was ("each pane keeps its own tabs").
    CHECK(state.panes[1].tabs.empty());
    CHECK(!state.split);
}

TEST_CASE("tabs survive a write and a read")
{
    FilePanesState state;
    state.panes[0].tabs = {FileTab{.path = QStringLiteral("/sdcard/DCIM")}, FileTab{.path = kRoot}};
    state.panes[0].active = 1;
    state.panes[1].tabs = {FileTab{.path = QStringLiteral("/sdcard/Music")}};
    state.panes[1].active = 0;
    state.split = true;
    state.orientation = QStringLiteral("horizontal");
    state.ratio = 0.6;
    state.focus = 1;

    const FilePanesState read = gs::app::parseFilePanes(gs::app::writeFilePanes(state, kRoot), kRoot);
    // Tab ids are not stored: reading hands them out again in tab order. So the round trip has to
    // land on clean(state), not on state with its hand-written (empty) ids.
    FilePanesState expected = state;
    gs::app::cleanFilePanes(expected, kRoot);
    CHECK(read == expected);
}

TEST_CASE("the second pane is left out until it is used")
{
    FilePanesState state;
    state.panes[0].tabs = {FileTab{.path = QStringLiteral("/sdcard/DCIM")}};
    const QJsonValue written = gs::app::writeFilePanes(state, kRoot);
    CHECK(written.toObject().value(QStringLiteral("panes")).toArray().size() == 1);
    CHECK(!written.toObject().contains(QStringLiteral("split")));
    CHECK(!written.toObject().contains(QStringLiteral("ratio")));
    CHECK(!written.toObject().contains(QStringLiteral("orientation")));
    CHECK(!written.toObject().contains(QStringLiteral("focus")));
}

TEST_CASE("a phone that never opened a tab writes none")
{
    gs::app::FileMemory memory;
    gs::app::FilePlace place;
    place.lastFolder = QStringLiteral("/sdcard/Music");
    memory.devices.emplace(QStringLiteral("A"), place);

    const QByteArray written = gs::app::writeFileMemory(memory);
    CHECK(!written.contains("panes"));
    CHECK(written.contains("/sdcard/Music"));

    const gs::app::FileMemory read = gs::app::parseFileMemory(written);
    REQUIRE(read.devices.contains(QStringLiteral("A")));
    CHECK(read.devices.at(QStringLiteral("A")).panes == FilePanesState{});
}

TEST_CASE("the tab strip remembers itself per phone")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("serial-1"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("serial-1"));
        CHECK(panes.count() == 1);
        CHECK(panes.activePath() == kRoot);
        // The root has no name of its own: the page shows "Phone storage" for an empty title.
        CHECK(panes.tabs().at(0).toMap().value(QStringLiteral("title")).toString().isEmpty());

        panes.addTab(QStringLiteral("/sdcard/DCIM"));
        CHECK(panes.count() == 2);
        CHECK(panes.activeIndex() == 1);
        CHECK(panes.tabs().at(1).toMap().value(QStringLiteral("title")).toString() == QStringLiteral("DCIM"));

        panes.syncFolder(QStringLiteral("/sdcard/DCIM/Camera"));
        CHECK(panes.activePath() == QStringLiteral("/sdcard/DCIM/Camera"));
        CHECK(panes.tabPath(0) == kRoot);
        CHECK(panes.tabPath(1) == QStringLiteral("/sdcard/DCIM/Camera"));
        CHECK(panes.tabPath(9).isEmpty());
    }
    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("serial-1"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("serial-1"));
        CHECK(panes.count() == 2);
        CHECK(panes.activeIndex() == 1);
        CHECK(panes.tabPath(0) == kRoot);
        CHECK(panes.activePath() == QStringLiteral("/sdcard/DCIM/Camera"));

        // Another phone starts with a single tab at the root.
        bookmarks.openDevice(QStringLiteral("serial-2"));
        panes.openDevice(QStringLiteral("serial-2"));
        CHECK(panes.count() == 1);
        CHECK(panes.activePath() == kRoot);
    }
}

TEST_CASE("a new tab starts where the list is, and tabs wrap around")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    FileBookmarks bookmarks(file);
    bookmarks.openDevice(QStringLiteral("A"));
    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("A"));

    panes.syncFolder(QStringLiteral("/sdcard/DCIM"));
    CHECK(panes.tabPath(0) == QStringLiteral("/sdcard/DCIM"));

    panes.newTab();
    CHECK(panes.count() == 2);
    CHECK(panes.activePath() == QStringLiteral("/sdcard/DCIM"));

    panes.addTab(QStringLiteral("/sdcard/Music"));
    CHECK(panes.count() == 3);
    CHECK(panes.activeIndex() == 2);

    panes.next(1);
    CHECK(panes.activeIndex() == 0);
    panes.next(-1);
    CHECK(panes.activeIndex() == 2);
    panes.next(-1);
    CHECK(panes.activeIndex() == 1);
    panes.next(1);
    CHECK(panes.activeIndex() == 2);

    // Closing the active tab moves the strip to its neighbour.
    panes.closeTab(2);
    CHECK(panes.count() == 2);
    CHECK(panes.activeIndex() == 1);
    CHECK(panes.activePath() == QStringLiteral("/sdcard/DCIM"));
}

TEST_CASE("a phone that forgot its folder still starts at the root")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    FileBookmarks bookmarks(file);
    bookmarks.openDevice(QStringLiteral("A"));
    bookmarks.setRememberLast(false);
    bookmarks.rememberFolder(QStringLiteral("A"), QStringLiteral("/sdcard/Music"));

    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("A"));
    CHECK(panes.count() == 1);
    CHECK(panes.activePath() == kRoot);

    // Tabs are navigation, not the remembered folder, so they are still kept.
    panes.addTab(QStringLiteral("/sdcard/Music"));
    CHECK(panes.activePath() == QStringLiteral("/sdcard/Music"));
}

TEST_CASE("each pane keeps its own tabs")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    FileBookmarks bookmarks(file);
    bookmarks.openDevice(QStringLiteral("A"));
    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("A"));
    panes.syncFolder(QStringLiteral("/sdcard/DCIM"));
    CHECK(panes.countSecond() == 0);

    panes.setSplit(true);
    CHECK(panes.split());
    // The second pane opens at the top of the storage instead of copying the first one.
    CHECK(panes.countSecond() == 1);
    CHECK(panes.activePathIn(1) == kRoot);
    CHECK(panes.activePathIn(0) == QStringLiteral("/sdcard/DCIM"));

    panes.addTabIn(1, QStringLiteral("/sdcard/Music"));
    CHECK(panes.countSecond() == 2);
    CHECK(panes.count() == 1);
    CHECK(panes.activePathIn(1) == QStringLiteral("/sdcard/Music"));
    CHECK(panes.activePathIn(0) == QStringLiteral("/sdcard/DCIM"));

    panes.newTabIn(1);
    CHECK(panes.countSecond() == 3);
    CHECK(panes.activePathIn(1) == QStringLiteral("/sdcard/Music"));

    panes.closeTabIn(1, 2);
    CHECK(panes.countSecond() == 2);
    CHECK(panes.count() == 1);
    CHECK(panes.tabPathIn(0, 0) == QStringLiteral("/sdcard/DCIM"));

    // Panes that do not exist are ignored instead of throwing.
    panes.addTabIn(5, QStringLiteral("/sdcard/Music"));
    panes.activateIn(-1, 0);
    panes.newTabIn(2);
    CHECK(panes.count() == 1);
    CHECK(panes.countSecond() == 2);
    CHECK(panes.activePathIn(7).isEmpty());

    panes.setSplit(false);
    CHECK_FALSE(panes.split());
    CHECK(panes.activePathIn(0) == QStringLiteral("/sdcard/DCIM"));
}

TEST_CASE("the split and its divider survive a restart")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        panes.setSplit(true);
        panes.addTabIn(1, QStringLiteral("/sdcard/Music"));
        panes.setOrientation(QStringLiteral("horizontal"));
        CHECK(panes.orientation() == QStringLiteral("horizontal"));
        // Anything that is not a known orientation falls back to side by side.
        panes.setOrientation(QStringLiteral("sideways"));
        CHECK(panes.orientation() == QStringLiteral("vertical"));
        panes.setOrientation(QStringLiteral("horizontal"));

        panes.setRatio(0.9);
        CHECK(panes.ratio() == doctest::Approx(0.75));
        panes.setRatio(0.1);
        CHECK(panes.ratio() == doctest::Approx(0.25));
        panes.setRatio(0.6);
        CHECK(panes.ratio() == doctest::Approx(0.6));
    }
    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        CHECK(panes.split());
        CHECK(panes.orientation() == QStringLiteral("horizontal"));
        CHECK(panes.ratio() == doctest::Approx(0.6));
        CHECK(panes.countSecond() == 2);
        CHECK(panes.activePathIn(1) == QStringLiteral("/sdcard/Music"));
        CHECK(panes.activePathIn(0) == kRoot);
    }
}

TEST_CASE("dragging the divider only writes the file when it is let go")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        panes.setSplit(true);
        panes.setRatio(0.5);
        panes.previewRatio(0.7);
        CHECK(panes.ratio() == doctest::Approx(0.7));
        CHECK(panes.split());
    }
    {
        // The preview moved the panes on screen but was not saved.
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        CHECK(bookmarks.panesFor(QStringLiteral("A")).ratio == doctest::Approx(0.5));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        CHECK(panes.ratio() == doctest::Approx(0.5));

        // Letting go of the splitter saves whatever it was last showing.
        panes.previewRatio(0.7);
        panes.setRatio(panes.ratio());
    }
    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        CHECK(panes.ratio() == doctest::Approx(0.7));
    }
}

TEST_CASE("a column is first clicked into the order people read it in")
{
    using gs::app::FileSortKey;
    using gs::app::parseFileSortKey;

    CHECK(gs::app::fileSortKey(-4) == FileSortKey::Name);
    CHECK(gs::app::fileSortKey(0) == FileSortKey::Name);
    CHECK(gs::app::fileSortKey(1) == FileSortKey::Modified);
    CHECK(gs::app::fileSortKey(2) == FileSortKey::Size);
    CHECK(gs::app::fileSortKey(7) == FileSortKey::Size);

    CHECK(parseFileSortKey(QStringLiteral("name")) == FileSortKey::Name);
    CHECK(parseFileSortKey(QStringLiteral("modified")) == FileSortKey::Modified);
    CHECK(parseFileSortKey(QStringLiteral("size")) == FileSortKey::Size);
    // A hand-edited or older file says something nobody meant, so it reads by name.
    CHECK(parseFileSortKey(QStringLiteral("Size")) == FileSortKey::Name);
    CHECK(parseFileSortKey(QString()) == FileSortKey::Name);

    CHECK(gs::app::fileSortKeyName(FileSortKey::Name) == QStringLiteral("name"));
    CHECK(gs::app::fileSortKeyName(FileSortKey::Modified) == QStringLiteral("modified"));
    CHECK(gs::app::fileSortKeyName(FileSortKey::Size) == QStringLiteral("size"));

    // Names read A to Z; a date or a size is only ever asked for newest or largest first.
    CHECK_FALSE(gs::app::fileSortStartsDescending(FileSortKey::Name));
    CHECK(gs::app::fileSortStartsDescending(FileSortKey::Modified));
    CHECK(gs::app::fileSortStartsDescending(FileSortKey::Size));
}

TEST_CASE("a stored order round-trips, and a column without a direction reads the way it starts")
{
    using gs::app::FileSort;
    using gs::app::FileSortKey;

    FilePanesState state;
    state.panes[0].tabs.push_back(FileTab{.path = kRoot});
    // Nothing chosen yet writes nothing: a file that never saw a sort keeps the default, not a
    // record of it.
    CHECK_FALSE(gs::app::writeFilePanes(state, kRoot).toObject().contains(QStringLiteral("sort")));

    state.sort = FileSort{.key = FileSortKey::Modified, .descending = true};
    const QJsonValue written = gs::app::writeFilePanes(state, kRoot);
    CHECK(written.toObject().value(QStringLiteral("sort")).toString() == QStringLiteral("modified"));
    CHECK(written.toObject().value(QStringLiteral("sortDescending")).toBool());
    CHECK(gs::app::parseFilePanes(written, kRoot).sort == state.sort);

    // A column and no direction means that column's own first direction, not "oldest first".
    FilePanesState sizeOnly;
    sizeOnly.panes[0].tabs.push_back(FileTab{.path = kRoot});
    sizeOnly.sort = FileSort{.key = FileSortKey::Size, .descending = true};
    QJsonObject handEdited = gs::app::writeFilePanes(sizeOnly, kRoot).toObject();
    handEdited.remove(QStringLiteral("sortDescending"));
    CHECK(gs::app::parseFilePanes(handEdited, kRoot).sort.key == FileSortKey::Size);
    CHECK(gs::app::parseFilePanes(handEdited, kRoot).sort.descending);

    // Name descending is not the default either, so it has to be written out or it is lost.
    state.sort = FileSort{.key = FileSortKey::Name, .descending = true};
    const QJsonValue reversed = gs::app::writeFilePanes(state, kRoot);
    CHECK(reversed.toObject().value(QStringLiteral("sort")).toString() == QStringLiteral("name"));
    CHECK(reversed.toObject().value(QStringLiteral("sortDescending")).toBool());
    CHECK(gs::app::parseFilePanes(reversed, kRoot).sort.descending);
}

TEST_CASE("the column order is clicked around and remembered per phone")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        CHECK(panes.sortKey() == 0);
        CHECK_FALSE(panes.sortDescending());

        // Newest first is what a date column means; the same column again means oldest first.
        panes.sortBy(1);
        CHECK(panes.sortKey() == 1);
        CHECK(panes.sortDescending());
        panes.sortBy(1);
        CHECK(panes.sortKey() == 1);
        CHECK_FALSE(panes.sortDescending());
        panes.sortBy(1);
        CHECK(panes.sortDescending());

        // Another column starts in its own direction rather than keeping the last one's.
        panes.sortBy(2);
        CHECK(panes.sortKey() == 2);
        CHECK(panes.sortDescending());

        // A number that is not a column is the last column, so a bad click cannot clear the order.
        panes.sortBy(99);
        CHECK(panes.sortKey() == 2);
        CHECK_FALSE(panes.sortDescending());

        // Another phone reads its own way, and coming back finds the first one's order again.
        bookmarks.openDevice(QStringLiteral("B"));
        panes.openDevice(QStringLiteral("B"));
        CHECK(panes.sortKey() == 0);
        bookmarks.openDevice(QStringLiteral("A"));
        panes.openDevice(QStringLiteral("A"));
        CHECK(panes.sortKey() == 2);
        CHECK_FALSE(panes.sortDescending());
    }
    {
        FileBookmarks bookmarks(file);
        bookmarks.openDevice(QStringLiteral("A"));
        FilePanes panes(bookmarks);
        panes.openDevice(QStringLiteral("A"));
        CHECK(panes.sortKey() == 2);
        CHECK_FALSE(panes.sortDescending());
    }
}

TEST_CASE("tabs remember which phone they browse")
{
    FilePanesState state;
    state.panes[0].tabs.push_back(FileTab{.id = QStringLiteral("tab-1"),
                                          .path = QStringLiteral("/sdcard/DCIM"),
                                          .serial = QStringLiteral("A")});
    state.panes[0].tabs.push_back(FileTab{.id = QStringLiteral("tab-2"),
                                          .path = QStringLiteral("/sdcard/DCIM"),
                                          .serial = QStringLiteral("B")});
    state.panes[0].tabs.push_back(FileTab{.id = QStringLiteral("tab-3"),
                                          .path = QStringLiteral("/sdcard/DCIM")});
    state.panes[0].active = 1;

    const QJsonValue written = gs::app::writeFilePanes(state, kRoot);
    const FilePanesState read = gs::app::parseFilePanes(written, kRoot);
    // The same folder on two phones is two tabs, not a repeat.
    REQUIRE(read.panes[0].tabs.size() == 3);
    CHECK(read.panes[0].tabs[0].serial == QStringLiteral("A"));
    CHECK(read.panes[0].tabs[1].serial == QStringLiteral("B"));
    CHECK(read.panes[0].tabs[2].serial.isEmpty());
    CHECK(read.panes[0].active == 1);
}

TEST_CASE("a pane opens tabs for several phones at once")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path file = folder.filePath(QStringLiteral("files.json")).toStdWString();

    FileBookmarks bookmarks(file);
    bookmarks.openDevice(QStringLiteral("A"));
    FilePanes panes(bookmarks);
    panes.openDevice(QStringLiteral("A"));
    panes.setDeviceName([](const QString& serial) { return QStringLiteral("Phone ") + serial; });
    panes.syncFolder(QStringLiteral("/sdcard/DCIM"));
    CHECK(panes.count() == 1);
    CHECK(panes.activeDeviceIn(0) == QStringLiteral("A"));

    // Opening the second phone adds a tab beside the first one and makes it active.
    CHECK(panes.activatePaneDevice(0, QStringLiteral("B")) == kRoot);
    CHECK(panes.count() == 2);
    CHECK(panes.activeDeviceIn(0) == QStringLiteral("B"));
    CHECK(panes.tabPath(0) == QStringLiteral("/sdcard/DCIM"));
    CHECK(panes.tabSerialIn(0, 0) == QStringLiteral("A"));
    CHECK(panes.tabSerialIn(0, 1) == QStringLiteral("B"));
    const QVariantMap second = panes.tabs().at(1).toMap();
    CHECK(second.value(QStringLiteral("serial")).toString() == QStringLiteral("B"));
    CHECK(second.value(QStringLiteral("device")).toString() == QStringLiteral("Phone B"));
    CHECK(panes.tabs().at(0).toMap().value(QStringLiteral("device")).toString().isEmpty());

    // A folder change is written to the tab of the phone it came from, not the other one.
    panes.syncFolderIn(0, QStringLiteral("/sdcard/Music"));
    CHECK(panes.tabPath(1) == QStringLiteral("/sdcard/Music"));
    CHECK(panes.tabPath(0) == QStringLiteral("/sdcard/DCIM"));

    // Going back to the first phone restores its folder, and each phone keeps one tab.
    panes.activateIn(0, 0);
    CHECK(panes.activeDeviceIn(0) == QStringLiteral("A"));
    CHECK(panes.activePath() == QStringLiteral("/sdcard/DCIM"));
    panes.activateIn(0, 1);
    CHECK(panes.activeDeviceIn(0) == QStringLiteral("B"));
    CHECK(panes.activePath() == QStringLiteral("/sdcard/Music"));
    CHECK(panes.rememberedFolderFor(QStringLiteral("B")) == QStringLiteral("/sdcard/Music"));
    CHECK(panes.activatePaneDevice(0, QStringLiteral("B")) == QStringLiteral("/sdcard/Music"));
    CHECK(panes.count() == 2);
    CHECK(panes.openDeviceTab(0, QStringLiteral("B")) == 1);

    // Closing the active tab moves the pane to the phone of the tab that takes its place.
    panes.closeTabIn(0, 1);
    CHECK(panes.count() == 1);
    CHECK(panes.activeDeviceIn(0) == QStringLiteral("A"));
    CHECK(panes.activePath() == QStringLiteral("/sdcard/DCIM"));
}
