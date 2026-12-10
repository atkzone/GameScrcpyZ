#include "ClipboardHistory.h"

#include <QDir>
#include <QTemporaryDir>

#include <doctest/doctest.h>

using namespace gs::app;

namespace {

struct Case {
    QTemporaryDir folder;
    std::filesystem::path file() const
    {
        return std::filesystem::path(folder.path().toStdWString()) / L"clipboard.json";
    }
};

}

TEST_CASE("the clipboard keeps what was copied, newest first and once each")
{
    Case a;
    ClipboardHistory history(a.file());
    CHECK(history.entries().empty());

    CHECK(history.remember(QStringLiteral("first")));
    CHECK(history.remember(QStringLiteral("second")));
    REQUIRE(history.entries().size() == 2);
    CHECK(history.entries().front().text == QStringLiteral("second"));
    CHECK(history.newest() == QStringLiteral("second"));

    // Copying the first one again moves it to the front instead of keeping it twice.
    CHECK(history.remember(QStringLiteral("first")));
    REQUIRE(history.entries().size() == 2);
    CHECK(history.entries().front().text == QStringLiteral("first"));

    // The same words again with nothing copied in between change nothing.
    CHECK_FALSE(history.remember(QStringLiteral("first")));
    CHECK_FALSE(history.remember(QString()));
}

TEST_CASE("the clipboard keeps only as many entries as the user asked for")
{
    Case a;
    ClipboardHistory history(a.file());
    CHECK(history.retention() == kDefaultClipboardKept);
    REQUIRE(history.setRetention(5));
    CHECK(history.retention() == 5);
    for (int i = 0; i < 9; ++i) {
        CHECK(history.remember(QStringLiteral("copy %1").arg(i)));
    }
    REQUIRE(history.entries().size() == 5);
    CHECK(history.entries().front().text == QStringLiteral("copy 8"));
    CHECK(history.entries().back().text == QStringLiteral("copy 4"));

    // A count outside what the protocol allows is brought back into range rather than refused.
    CHECK_FALSE(history.setRetention(5));
    CHECK(history.setRetention(20));
    CHECK(history.setRetention(1));
    CHECK(history.retention() == kLeastClipboardKept);
    CHECK(history.setRetention(500));
    CHECK(history.retention() == kMostClipboardKept);
}

TEST_CASE("an entry can be rewritten and dropped, and a fourth copy cannot be edited to nothing")
{
    Case a;
    ClipboardHistory history(a.file());
    REQUIRE(history.remember(QStringLiteral("words")));
    const std::uint32_t id = history.entries().front().id;
    CHECK(history.edit(id, QStringLiteral("better words")));
    CHECK(history.textOf(id) == QStringLiteral("better words"));
    CHECK_FALSE(history.edit(id, QStringLiteral("better words")));
    CHECK_FALSE(history.edit(9999, QStringLiteral("nothing there")));
    CHECK_FALSE(history.edit(id, QString()));
    CHECK(history.forget(id));
    CHECK_FALSE(history.textOf(id).has_value());
    CHECK_FALSE(history.forget(id));
}

TEST_CASE("the clipboard survives a restart, and clearing it empties the file")
{
    Case a;
    {
        ClipboardHistory history(a.file());
        REQUIRE(history.setRetention(9));
        REQUIRE(history.remember(QStringLiteral("kept")));
    }
    {
        ClipboardHistory reopened(a.file());
        CHECK(reopened.retention() == 9);
        REQUIRE(reopened.entries().size() == 1);
        CHECK(reopened.entries().front().text == QStringLiteral("kept"));
        CHECK(reopened.entries().front().id != 0);
        CHECK(reopened.clear());
        CHECK(reopened.entries().empty());
    }
    {
        ClipboardHistory again(a.file());
        CHECK(again.entries().empty());
        CHECK(again.retention() == 9);
    }
}

TEST_CASE("a clipboard file written by something else is read only when it says what it is")
{
    Case a;
    CHECK(writeClipboardHistory({{1, QStringLiteral("one")}}, 7, 2).contains("gamescrcpy.clipboard"));
    {
        QFile strange(QString::fromStdWString(a.file().wstring()));
        REQUIRE(strange.open(QIODevice::WriteOnly));
        strange.write("{\"format\":\"other\",\"entries\":[{\"id\":1,\"text\":\"one\"}]}");
    }
    ClipboardHistory history(a.file());
    CHECK(history.entries().empty());
    CHECK(history.retention() == kDefaultClipboardKept);
}
