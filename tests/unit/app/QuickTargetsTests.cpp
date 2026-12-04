#include "QuickTargets.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <doctest/doctest.h>

namespace {

using namespace gs::app;

QByteArray sample()
{
    return QByteArrayLiteral(R"({"format":"gs-quick-targets","version":1,"items":[)"
                             R"({"id":"q1","path":"/sdcard/DCIM/Camera","move":true,"keys":"Ctrl+Alt+1"},)"
                             R"({"id":"q2","path":"/sdcard/Movies","move":false,"keys":""}]})");
}

}

TEST_CASE("a quick path is cleaned the way the phone spells it")
{
    CHECK(cleanQuickPath(QStringLiteral("/sdcard/DCIM")) == QStringLiteral("/sdcard/DCIM"));
    // A trailing slash would make two entries out of one folder.
    CHECK(cleanQuickPath(QStringLiteral("/sdcard/DCIM/")) == QStringLiteral("/sdcard/DCIM"));
    // Pasted from Windows, where the separators lean the other way.
    CHECK(cleanQuickPath(QStringLiteral("\\sdcard\\Movies")) == QStringLiteral("/sdcard/Movies"));
    CHECK(cleanQuickPath(QStringLiteral("  /sdcard/Music  ")) == QStringLiteral("/sdcard/Music"));

    // Climbing out and the storage root itself are not destinations.
    CHECK(cleanQuickPath(QStringLiteral("/sdcard/../sdcard")) == QString());
    CHECK(cleanQuickPath(QStringLiteral("/sdcard/./DCIM")) == QString());
    CHECK(cleanQuickPath(QStringLiteral("/")) == QString());
    CHECK(cleanQuickPath(QString()) == QString());

    CHECK(quickTargetTitle(QStringLiteral("/sdcard/DCIM/Camera")) == QStringLiteral("Camera"));
    CHECK(quickTargetTitle(QStringLiteral("/sdcard")) == QStringLiteral("sdcard"));
}

TEST_CASE("quick paths are written and read back whole")
{
    QString problem;
    const std::vector<QuickTarget> targets = parseQuickTargets(sample(), &problem);
    CHECK(problem.isEmpty());
    REQUIRE(targets.size() == 2);
    CHECK(targets[0].id == QStringLiteral("q1"));
    CHECK(targets[0].path == QStringLiteral("/sdcard/DCIM/Camera"));
    CHECK(targets[0].move);
    CHECK(targets[0].keys == QStringLiteral("Ctrl+Alt+1"));
    CHECK_FALSE(targets[1].move);
    CHECK(targets[1].keys.isEmpty());

    const std::vector<QuickTarget> again = parseQuickTargets(writeQuickTargets(targets), &problem);
    CHECK(problem.isEmpty());
    CHECK(again == targets);

    // An entry with no path is dropped rather than shown as a row that cannot be used.
    const std::vector<QuickTarget> broken =
        parseQuickTargets(QByteArrayLiteral(R"({"format":"gs-quick-targets","version":1,"items":[)"
                                            R"({"id":"q1","path":"/sdcard/DCIM"},{"id":"q2","path":""}]})"),
                          &problem);
    CHECK(broken.size() == 1);
    CHECK(problem.isEmpty());
}

TEST_CASE("a quick path file from a newer build is refused, not half read")
{
    QString problem;
    const std::vector<QuickTarget> newer =
        parseQuickTargets(QByteArrayLiteral(R"({"format":"gs-quick-targets","version":9,"items":[]})"), &problem);
    CHECK(newer.empty());
    CHECK(problem.contains(QStringLiteral("version")));

    problem.clear();
    CHECK(parseQuickTargets(QByteArrayLiteral("{}"), &problem).empty());
    CHECK(problem.contains(QStringLiteral("not a quick path list")));
}

TEST_CASE("the same folder is not added twice for the same action")
{
    std::vector<QuickTarget> targets;
    CHECK(addQuickTarget(targets, QStringLiteral("/sdcard/DCIM"), true).isEmpty());
    CHECK(targets.size() == 1);
    CHECK(targets[0].id == QStringLiteral("q1"));

    // Same folder, other action: that is a second entry, and a second chord.
    CHECK(addQuickTarget(targets, QStringLiteral("/sdcard/DCIM/"), false).isEmpty());
    CHECK(targets.size() == 2);
    CHECK(targets[1].id == QStringLiteral("q2"));
    CHECK_FALSE(targets[1].move);

    // Same folder and same action: refused with a reason, and nothing is added.
    const QString repeated = addQuickTarget(targets, QStringLiteral("/sdcard/DCIM"), true);
    CHECK(!repeated.isEmpty());
    CHECK(targets.size() == 2);

    CHECK(removeQuickTarget(targets, QStringLiteral("q1")));
    CHECK(targets.size() == 1);
    // Gone is gone: a second removal says so instead of quietly succeeding.
    CHECK_FALSE(removeQuickTarget(targets, QStringLiteral("q1")));
}

TEST_CASE("the list stops at its limit")
{
    std::vector<QuickTarget> targets;
    for (std::size_t i = 0; i < kMostQuickTargets; ++i) {
        CHECK(addQuickTarget(targets, QStringLiteral("/sdcard/Folder%1").arg(i), false).isEmpty());
    }
    CHECK(targets.size() == kMostQuickTargets);
    CHECK(!addQuickTarget(targets, QStringLiteral("/sdcard/OneMore"), false).isEmpty());
}
