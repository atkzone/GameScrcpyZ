#include "FolderSyncBatch.h"

#include <QStringList>

#include <doctest/doctest.h>

namespace {

using namespace gs::app;

SyncPair pairOf(const QString& id, const QString& serial, bool enabled = true)
{
    SyncPair pair;
    pair.id = id;
    pair.name = id;
    pair.left = SyncEndpoint{SyncEndpointKind::Local, QString(), QStringLiteral("C:/pictures")};
    pair.right = SyncEndpoint{SyncEndpointKind::Phone, serial, QStringLiteral("/sdcard/DCIM")};
    pair.enabled = enabled;
    return pair;
}

FolderSyncConfig configOf(std::vector<SyncPair> pairs)
{
    FolderSyncConfig config;
    config.pairs = std::move(pairs);
    return config;
}

}

TEST_CASE("syncing everything takes the pairs in the order the user arranged them")
{
    const FolderSyncConfig config = configOf({pairOf(QStringLiteral("c"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("a"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("b"), QStringLiteral("s2"), false)});

    const SyncBatchPlan plan = planSyncBatch(config);
    CHECK(plan.ids == QStringList({QStringLiteral("c"), QStringLiteral("a")}));
    // A switched-off pair is simply not part of "everything", and that is not an error.
    CHECK(plan.rejected.isEmpty());
    CHECK(plan.problem.isEmpty());
}

TEST_CASE("asking for particular pairs keeps configuration order, not the click order")
{
    const FolderSyncConfig config = configOf({pairOf(QStringLiteral("a"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("b"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("c"), QStringLiteral("s1"))});

    const SyncBatchPlan plan = planSyncBatch(config, {QStringLiteral("c"), QStringLiteral("a")});
    CHECK(plan.ids == QStringList({QStringLiteral("a"), QStringLiteral("c")}));
    CHECK(plan.rejected.isEmpty());
    CHECK(plan.problem.isEmpty());
}

TEST_CASE("a requested pair that cannot run is named instead of quietly left out")
{
    const FolderSyncConfig config = configOf({pairOf(QStringLiteral("a"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("off"), QStringLiteral("s1"), false)});

    const SyncBatchPlan off = planSyncBatch(config, {QStringLiteral("a"), QStringLiteral("off")});
    CHECK(off.ids == QStringList({QStringLiteral("a")}));
    CHECK(off.rejected == QStringList({QStringLiteral("off")}));
    CHECK(off.problem.contains(QStringLiteral("1")));

    // An id the configuration no longer knows about is the same story.
    const SyncBatchPlan gone = planSyncBatch(config, {QStringLiteral("deleted")});
    CHECK(gone.ids.isEmpty());
    CHECK(gone.rejected == QStringList({QStringLiteral("deleted")}));
    CHECK_FALSE(gone.problem.isEmpty());
}

TEST_CASE("an empty configuration says there is nothing to do")
{
    const SyncBatchPlan plan = planSyncBatch(FolderSyncConfig{});
    CHECK(plan.ids.isEmpty());
    CHECK(plan.problem == QStringLiteral("nothing to sync"));

    const SyncBatchPlan none = planSyncBatch(configOf({pairOf(QStringLiteral("a"), QStringLiteral("s1"), false)}));
    CHECK(none.ids.isEmpty());
    CHECK(none.rejected.isEmpty());
    CHECK(none.problem == QStringLiteral("nothing to sync"));
}

TEST_CASE("the capsule button takes every enabled pair of its own phone")
{
    const FolderSyncConfig config = configOf({pairOf(QStringLiteral("a"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("b"), QStringLiteral("s2")),
                                              pairOf(QStringLiteral("c"), QStringLiteral("s1")),
                                              pairOf(QStringLiteral("d"), QStringLiteral("s1"), false)});

    const SyncBatchPlan plan = planDeviceSyncBatch(config, QStringLiteral("s1"));
    CHECK(plan.ids == QStringList({QStringLiteral("a"), QStringLiteral("c")}));
    CHECK(plan.rejected.isEmpty());
    CHECK(plan.problem.isEmpty());

    // A phone with pairs but none switched on gets a message that says which of the two it is.
    const SyncBatchPlan quiet = planDeviceSyncBatch(configOf({pairOf(QStringLiteral("d"), QStringLiteral("s1"), false)}),
                                                    QStringLiteral("s1"));
    CHECK(quiet.problem == QStringLiteral("every pair of this phone is switched off"));

    const SyncBatchPlan stranger = planDeviceSyncBatch(config, QStringLiteral("s9"));
    CHECK(stranger.problem == QStringLiteral("this phone has no sync pairs"));

    const SyncBatchPlan nothing = planDeviceSyncBatch(config, QString());
    CHECK(nothing.problem == QStringLiteral("no phone"));
}
