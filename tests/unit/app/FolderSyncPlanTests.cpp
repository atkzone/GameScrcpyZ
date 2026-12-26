#include "FolderSyncPlan.h"

#include <QString>
#include <QStringList>

#include <doctest/doctest.h>

#include <vector>

namespace {

using namespace gs::app;

SyncEntry file(std::int64_t size, std::int64_t mtime)
{
    return SyncEntry{.size = size, .mtime = mtime};
}

SyncEntry folder()
{
    return SyncEntry{.mtime = 1, .directory = true};
}

SyncPair pairOf(SyncDirection direction = SyncDirection::TwoWay,
                SyncDeletePolicy policy = SyncDeletePolicy::Quarantine)
{
    SyncPair pair;
    pair.id = QStringLiteral("p");
    pair.name = QStringLiteral("Screenshots");
    pair.left = SyncEndpoint{SyncEndpointKind::Local, QString(),
                             QStringLiteral("D:/PhoneSync/Screenshots")};
    pair.right = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("SERIAL"),
                              QStringLiteral("/sdcard/DCIM/Screenshots")};
    pair.direction = direction;
    pair.deletePolicy = policy;
    return pair;
}

const SyncStep* stepFor(const std::vector<SyncStep>& steps, const QString& rel)
{
    for (const SyncStep& step : steps) {
        if (step.rel == rel) {
            return &step;
        }
    }
    return nullptr;
}

int countAction(const std::vector<SyncStep>& steps, SyncAction action)
{
    int total = 0;
    for (const SyncStep& step : steps) {
        if (step.action == action) {
            ++total;
        }
    }
    return total;
}

}

TEST_CASE("row 1 and 2: a file only one side has is copied over")
{
    const SyncPair pair = pairOf();
    const SyncTree empty;

    const SyncTree localOnly{{QStringLiteral("a.png"), file(10, 100)}};
    const std::vector<SyncStep> up = planFolderSync(pair, empty, empty, localOnly, empty);
    REQUIRE(up.size() == 1);
    CHECK(up.front().rel == QStringLiteral("a.png"));
    CHECK(up.front().action == SyncAction::Push);
    CHECK(up.front().reason == SyncReason::NewLocal);

    const SyncTree remoteOnly{{QStringLiteral("b.png"), file(20, 200)}};
    const std::vector<SyncStep> down = planFolderSync(pair, empty, empty, empty, remoteOnly);
    REQUIRE(down.size() == 1);
    CHECK(down.front().action == SyncAction::Pull);
    CHECK(down.front().reason == SyncReason::NewRemote);
}

TEST_CASE("row 3 and 4: two files that appear on both sides at once")
{
    const SyncPair pair = pairOf();
    const SyncTree empty;

    // Same size, one second apart: adb rounds mtime, so this is the same file.
    const SyncTree localSame{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree remoteSame{{QStringLiteral("a.png"), file(10, 101)}};
    const std::vector<SyncStep> same = planFolderSync(pair, empty, empty, localSame, remoteSame);
    REQUIRE(same.size() == 1);
    CHECK(same.front().action == SyncAction::Adopt);
    CHECK(same.front().reason == SyncReason::SameContent);

    // Three seconds apart is outside the slack and a different size certainly is.
    const SyncTree remoteLate{{QStringLiteral("a.png"), file(10, 103)}};
    CHECK(planFolderSync(pair, empty, empty, localSame, remoteLate).front().action == SyncAction::Conflict);

    const SyncTree remoteBigger{{QStringLiteral("a.png"), file(11, 100)}};
    const std::vector<SyncStep> clash = planFolderSync(pair, empty, empty, localSame, remoteBigger);
    REQUIRE(clash.size() == 1);
    CHECK(clash.front().action == SyncAction::Conflict);
    CHECK(clash.front().reason == SyncReason::BothNew);
}

TEST_CASE("row 5 to 8: both sides have a baseline")
{
    const SyncPair pair = pairOf();
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};

    SUBCASE("nothing moved")
    {
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, baseLocal, baseRemote);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::None);
        CHECK(steps.front().reason == SyncReason::Unchanged);
    }

    SUBCASE("only this computer changed")
    {
        const SyncTree local{{QStringLiteral("a.png"), file(12, 300)}};
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, baseRemote);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::Push);
        CHECK(steps.front().reason == SyncReason::ChangedLocal);
    }

    SUBCASE("only the phone changed")
    {
        const SyncTree remote{{QStringLiteral("a.png"), file(13, 400)}};
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, baseLocal, remote);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::Pull);
        CHECK(steps.front().reason == SyncReason::ChangedRemote);
    }

    SUBCASE("both changed")
    {
        const SyncTree local{{QStringLiteral("a.png"), file(12, 300)}};
        const SyncTree remote{{QStringLiteral("a.png"), file(13, 400)}};
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::Conflict);
        CHECK(steps.front().reason == SyncReason::BothChanged);
    }

    SUBCASE("both sides now agree even though the record is stale")
    {
        // The baseline was taken at a different instant, but the two sides hold the same file now:
        // there is nothing to move, so a drifted record must not re-copy it forever.
        const SyncTree local{{QStringLiteral("a.png"), file(10, 105)}};
        const SyncTree remote{{QStringLiteral("a.png"), file(10, 105)}};
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::None);
        CHECK(steps.front().reason == SyncReason::Unchanged);
    }
}

TEST_CASE("row 9 to 12: one side lost the file")
{
    const SyncPair pair = pairOf();
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree empty;

    SUBCASE("the local copy is gone and nobody touched the phone's")
    {
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, empty, baseRemote);
        REQUIRE(steps.size() == 1);
        // The user deleted the file here, so the phone's copy is the one to move aside. Naming the
        // other side would make the run try to quarantine a file that is already gone.
        CHECK(steps.front().action == SyncAction::TrashRemote);
        CHECK(steps.front().reason == SyncReason::DeletedLocal);
    }

    SUBCASE("the local copy is gone but the phone's changed: keep the data")
    {
        const SyncTree remote{{QStringLiteral("a.png"), file(11, 500)}};
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, empty, remote);
        REQUIRE(steps.size() == 1);
        // Only one version exists, so this is not a conflict copy: the phone's version comes back.
        CHECK(steps.front().action == SyncAction::Pull);
        CHECK(steps.front().reason == SyncReason::RemoteChangedLocalDeleted);
    }

    SUBCASE("the phone's copy is gone and nobody touched the local one")
    {
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, baseLocal, empty);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::QuarantineLocal);
        CHECK(steps.front().reason == SyncReason::DeletedRemote);
    }

    SUBCASE("the phone's copy is gone but the local one changed: keep the data")
    {
        const SyncTree local{{QStringLiteral("a.png"), file(12, 600)}};
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, empty);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::Push);
        CHECK(steps.front().reason == SyncReason::LocalChangedRemoteDeleted);
    }
}

TEST_CASE("row 13: both sides deleted the file")
{
    const SyncPair pair = pairOf();
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree empty;

    const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, empty, empty);
    REQUIRE(steps.size() == 1);
    CHECK(steps.front().action == SyncAction::Forget);
    CHECK(steps.front().reason == SyncReason::DeletedBoth);
}

TEST_CASE("a folder is the same folder whatever its mtime says")
{
    // Writing a child moves the folder's mtime, so comparing it would make every run see changes.
    CHECK(syncEntriesAgree(folder(), SyncEntry{.mtime = 99999, .directory = true}));
    CHECK_FALSE(syncEntriesAgree(folder(), file(0, 1)));
    CHECK_FALSE(syncEntriesAgree(file(0, 1), folder()));
    // A file's mtime is compared with the slack; the size must match exactly.
    CHECK(syncEntriesAgree(file(3, 100), file(3, 102)));
    CHECK_FALSE(syncEntriesAgree(file(3, 100), file(3, 103)));
    CHECK_FALSE(syncEntriesAgree(file(3, 100), file(4, 100)));
    CHECK(syncEntriesAgree(file(3, 100), file(3, 98))); // older is the same slack
}

TEST_CASE("one-way up skips what only goes down")
{
    const SyncPair pair = pairOf(SyncDirection::Up);
    const SyncTree baseLocal{{QStringLiteral("gone.png"), file(10, 100)},
                             {QStringLiteral("dropped.png"), file(10, 100)},
                             {QStringLiteral("moved.png"), file(10, 100)}};
    const SyncTree baseRemote = baseLocal;
    const SyncTree local{{QStringLiteral("dropped.png"), file(10, 100)},
                         {QStringLiteral("moved.png"), file(11, 300)}};
    const SyncTree remote{{QStringLiteral("gone.png"), file(10, 100)},
                          {QStringLiteral("moved.png"), file(10, 100)},
                          {QStringLiteral("theirs.png"), file(20, 200)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);

    // This computer lost it: removing the phone's copy is the upload side's job, so a one-way up pair
    // carries the deletion to the phone.
    const SyncStep* const gone = stepFor(steps, QStringLiteral("gone.png"));
    REQUIRE(gone != nullptr);
    CHECK(gone->action == SyncAction::TrashRemote);
    CHECK(gone->reason == SyncReason::DeletedLocal);

    // The phone lost it: moving this computer's copy aside is a download-side action, so a one-way up
    // pair leaves both alone and says why.
    const SyncStep* const dropped = stepFor(steps, QStringLiteral("dropped.png"));
    REQUIRE(dropped != nullptr);
    CHECK(dropped->action == SyncAction::Skipped);
    CHECK(dropped->reason == SyncReason::OneWayUp);

    const SyncStep* const moved = stepFor(steps, QStringLiteral("moved.png"));
    REQUIRE(moved != nullptr);
    CHECK(moved->action == SyncAction::Push);

    const SyncStep* const theirs = stepFor(steps, QStringLiteral("theirs.png"));
    REQUIRE(theirs != nullptr);
    CHECK(theirs->action == SyncAction::Skipped);
    CHECK(theirs->reason == SyncReason::OneWayUp);

    CHECK(countAction(steps, SyncAction::Pull) == 0);
    CHECK(countAction(steps, SyncAction::QuarantineLocal) == 0);
    CHECK(countAction(steps, SyncAction::DeleteLocal) == 0);
}

TEST_CASE("one-way down skips what only goes up")
{
    const SyncPair pair = pairOf(SyncDirection::Down);
    const SyncTree baseLocal{{QStringLiteral("gone.png"), file(10, 100)},
                             {QStringLiteral("dropped.png"), file(10, 100)},
                             {QStringLiteral("moved.png"), file(10, 100)}};
    const SyncTree baseRemote = baseLocal;
    const SyncTree local{{QStringLiteral("dropped.png"), file(10, 100)},
                         {QStringLiteral("moved.png"), file(10, 100)},
                         {QStringLiteral("mine.png"), file(30, 300)}};
    const SyncTree remote{{QStringLiteral("gone.png"), file(10, 100)},
                          {QStringLiteral("moved.png"), file(12, 400)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);

    const SyncStep* const mine = stepFor(steps, QStringLiteral("mine.png"));
    REQUIRE(mine != nullptr);
    CHECK(mine->action == SyncAction::Skipped);
    CHECK(mine->reason == SyncReason::OneWayDown);

    // This computer lost it: deleting the phone's copy is the upload side's job, so a one-way down
    // pair leaves both alone.
    const SyncStep* const gone = stepFor(steps, QStringLiteral("gone.png"));
    REQUIRE(gone != nullptr);
    CHECK(gone->action == SyncAction::Skipped);
    CHECK(gone->reason == SyncReason::OneWayDown);

    // The phone lost it: moving this computer's copy aside is the download side doing the deleting,
    // which a one-way down pair allows.
    const SyncStep* const dropped = stepFor(steps, QStringLiteral("dropped.png"));
    REQUIRE(dropped != nullptr);
    CHECK(dropped->action == SyncAction::QuarantineLocal);
    CHECK(dropped->reason == SyncReason::DeletedRemote);

    const SyncStep* const moved = stepFor(steps, QStringLiteral("moved.png"));
    REQUIRE(moved != nullptr);
    CHECK(moved->action == SyncAction::Pull);

    CHECK(countAction(steps, SyncAction::Push) == 0);
    CHECK(countAction(steps, SyncAction::TrashRemote) == 0);
    CHECK(countAction(steps, SyncAction::DeleteRemote) == 0);

    const SyncTree empty;
    const SyncTree remoteOnly{{QStringLiteral("theirs.png"), file(20, 200)}};
    const std::vector<SyncStep> download = planFolderSync(pair, empty, empty, empty, remoteOnly);
    REQUIRE(download.size() == 1);
    CHECK(download.front().action == SyncAction::Pull);
}

TEST_CASE("a one-way pair still reports a real conflict instead of overwriting")
{
    const SyncPair up = pairOf(SyncDirection::Up);
    const SyncPair down = pairOf(SyncDirection::Down);
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree local{{QStringLiteral("a.png"), file(12, 300)}};
    const SyncTree remote{{QStringLiteral("a.png"), file(13, 400)}};

    for (const SyncPair& pair : {up, down}) {
        const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
        REQUIRE(steps.size() == 1);
        CHECK(steps.front().action == SyncAction::Conflict);
        CHECK(steps.front().reason == SyncReason::BothChanged);
    }
}

TEST_CASE("the delete policy decides how a deletion travels")
{
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}, {QStringLiteral("b.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}, {QStringLiteral("b.png"), file(10, 100)}};
    const SyncTree localDeletedOne{{QStringLiteral("b.png"), file(10, 100)}};
    const SyncTree remoteDeletedOther{{QStringLiteral("a.png"), file(10, 100)}};

    SUBCASE("quarantine keeps the copy inside the sync folder")
    {
        const SyncPair pair = pairOf(SyncDirection::TwoWay, SyncDeletePolicy::Quarantine);
        const std::vector<SyncStep> steps =
            planFolderSync(pair, baseLocal, baseRemote, localDeletedOne, remoteDeletedOther);
        // a.png was deleted here, so the phone's copy goes to the phone's trash.
        const SyncStep* const hereGone = stepFor(steps, QStringLiteral("a.png"));
        REQUIRE(hereGone != nullptr);
        CHECK(hereGone->action == SyncAction::TrashRemote);
        // b.png was deleted on the phone, so this computer's copy goes to the sync folder's trash.
        const SyncStep* const thereGone = stepFor(steps, QStringLiteral("b.png"));
        REQUIRE(thereGone != nullptr);
        CHECK(thereGone->action == SyncAction::QuarantineLocal);
    }

    SUBCASE("propagate deletes outright")
    {
        const SyncPair pair = pairOf(SyncDirection::TwoWay, SyncDeletePolicy::Propagate);
        const std::vector<SyncStep> steps =
            planFolderSync(pair, baseLocal, baseRemote, localDeletedOne, remoteDeletedOther);
        const SyncStep* const hereGone = stepFor(steps, QStringLiteral("a.png"));
        REQUIRE(hereGone != nullptr);
        CHECK(hereGone->action == SyncAction::DeleteRemote);
        const SyncStep* const thereGone = stepFor(steps, QStringLiteral("b.png"));
        REQUIRE(thereGone != nullptr);
        CHECK(thereGone->action == SyncAction::DeleteLocal);
    }

    SUBCASE("keep only reports")
    {
        const SyncPair pair = pairOf(SyncDirection::TwoWay, SyncDeletePolicy::Keep);
        const std::vector<SyncStep> steps =
            planFolderSync(pair, baseLocal, baseRemote, localDeletedOne, remoteDeletedOther);
        const SyncStep* const hereGone = stepFor(steps, QStringLiteral("a.png"));
        REQUIRE(hereGone != nullptr);
        CHECK(hereGone->action == SyncAction::Skipped);
        CHECK(hereGone->reason == SyncReason::DeletesKept);
        const SyncStep* const thereGone = stepFor(steps, QStringLiteral("b.png"));
        REQUIRE(thereGone != nullptr);
        CHECK(thereGone->action == SyncAction::Skipped);
        CHECK(thereGone->reason == SyncReason::DeletesKept);
        // Nothing in the plan deletes anything at all.
        CHECK(countAction(steps, SyncAction::DeleteLocal) == 0);
        CHECK(countAction(steps, SyncAction::DeleteRemote) == 0);
        CHECK(countAction(steps, SyncAction::QuarantineLocal) == 0);
        CHECK(countAction(steps, SyncAction::TrashRemote) == 0);
    }
}

TEST_CASE("filters decide what takes part in a run")
{
    SyncPair pair = pairOf();
    pair.ignore = {QStringLiteral("*.tmp")};
    const SyncTree empty;
    const SyncTree local{{QStringLiteral("a.png"), file(10, 100)},
                         {QStringLiteral("a.png.tmp"), file(10, 100)},
                         {QStringLiteral("nested/b.tmp"), file(10, 100)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, empty, empty, local, empty);
    REQUIRE(steps.size() == 1);
    CHECK(steps.front().rel == QStringLiteral("a.png"));

    // Only DCIM travels: everything left behind, then DCIM put back with its contents.
    pair.ignore = {QStringLiteral("/*"), QStringLiteral("!/DCIM"), QStringLiteral("!/DCIM/**")};
    const SyncTree tree{{QStringLiteral("DCIM/a.png"), file(10, 100)},
                        {QStringLiteral("Music/b.mp3"), file(10, 100)}};
    const std::vector<SyncStep> only = planFolderSync(pair, empty, empty, tree, empty);
    REQUIRE(only.size() == 1);
    CHECK(only.front().rel == QStringLiteral("DCIM/a.png"));
    CHECK(only.front().action == SyncAction::Push);
}

TEST_CASE("the sync folder's own bookkeeping never enters a plan")
{
    const SyncPair pair = pairOf();
    const SyncTree empty;
    const SyncTree local{{QStringLiteral(".gamescrcpy-sync/trash/20261127/a.png"), file(10, 100)},
                         {QStringLiteral(".gamescrcpy-sync.lock"), file(10, 100)},
                         {QStringLiteral("a.png"), file(10, 100)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, empty, empty, local, empty);
    REQUIRE(steps.size() == 1);
    CHECK(steps.front().rel == QStringLiteral("a.png"));
}

TEST_CASE("the plan is ordered by path, so two runs over the same folders agree")
{
    const SyncPair pair = pairOf();
    const SyncTree empty;
    const SyncTree local{{QStringLiteral("c.png"), file(1, 1)},
                         {QStringLiteral("a.png"), file(1, 1)},
                         {QStringLiteral("b.png"), file(1, 1)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, empty, empty, local, empty);
    REQUIRE(steps.size() == 3);
    CHECK(steps[0].rel == QStringLiteral("a.png"));
    CHECK(steps[1].rel == QStringLiteral("b.png"));
    CHECK(steps[2].rel == QStringLiteral("c.png"));
}

TEST_CASE("a conflict copy keeps the name readable")
{
    // 1764260000 is 2025-11-27 16:13:20 UTC.
    CHECK(syncConflictName(QStringLiteral("a.png"), QStringLiteral("remote"), 1764260000) ==
          QStringLiteral("a.sync-conflict-remote-20251127-161320.png"));
    CHECK(syncConflictName(QStringLiteral("2026/11/a.png"), QStringLiteral("remote"), 1764260000) ==
          QStringLiteral("2026/11/a.sync-conflict-remote-20251127-161320.png"));
    CHECK(syncConflictName(QStringLiteral("a.tar.gz"), QStringLiteral("local"), 1764260000) ==
          QStringLiteral("a.tar.sync-conflict-local-20251127-161320.gz"));
    // No extension to keep, and a leading dot is part of the name rather than an extension.
    CHECK(syncConflictName(QStringLiteral("README"), QStringLiteral("remote"), 1764260000) ==
          QStringLiteral("README.sync-conflict-remote-20251127-161320"));
    CHECK(syncConflictName(QStringLiteral(".gitignore"), QStringLiteral("local"), 1764260000) ==
          QStringLiteral(".gitignore.sync-conflict-local-20251127-161320"));
    // An unknown side is treated as the remote one, so a typo cannot produce a meaningless name.
    CHECK(syncConflictName(QStringLiteral("a.png"), QStringLiteral("elsewhere"), 1764260000) ==
          QStringLiteral("a.sync-conflict-remote-20251127-161320.png"));
}

TEST_CASE("the counts say what the report will show")
{
    const SyncPair pair = pairOf();
    const SyncTree baseLocal{{QStringLiteral("same.png"), file(10, 100)},
                             {QStringLiteral("up.png"), file(10, 100)},
                             {QStringLiteral("down.png"), file(10, 100)},
                             {QStringLiteral("gone.png"), file(10, 100)}};
    const SyncTree baseRemote = baseLocal;
    const SyncTree local{{QStringLiteral("same.png"), file(10, 100)},
                         {QStringLiteral("up.png"), file(11, 200)},
                         {QStringLiteral("down.png"), file(10, 100)},
                         {QStringLiteral("new.png"), file(5, 50)},
                         {QStringLiteral("clash1.png"), file(1, 10)}};
    const SyncTree remote{{QStringLiteral("same.png"), file(10, 100)},
                          {QStringLiteral("up.png"), file(10, 100)},
                          {QStringLiteral("down.png"), file(12, 300)},
                          {QStringLiteral("gone.png"), file(10, 100)},
                          {QStringLiteral("reborn.png"), file(5, 60)},
                          {QStringLiteral("clash1.png"), file(2, 20)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
    const SyncCounts counts = countSyncSteps(steps);
    CHECK(counts.addedUp == 1);      // new.png
    CHECK(counts.addedDown == 1);    // reborn.png
    CHECK(counts.updatedUp == 1);    // up.png
    CHECK(counts.updatedDown == 1);  // down.png
    CHECK(counts.deletedLocal == 0);
    CHECK(counts.deletedRemote == 1); // gone.png: deleted here, so the phone's copy goes to its trash
    CHECK(counts.conflicts == 1); // clash1.png
    CHECK(counts.skipped == 0);
    CHECK(counts.locked == 0);
    CHECK(counts.failed == 0);
    CHECK(counts.addedUp + counts.addedDown + counts.updatedUp + counts.updatedDown + counts.deletedLocal +
              counts.deletedRemote + counts.conflicts + counts.skipped ==
          6);

    // The names the report prints are the ones the table used.
    CHECK(syncActionName(SyncAction::QuarantineLocal) == QStringLiteral("quarantine-local"));
    CHECK(syncActionName(SyncAction::Conflict) == QStringLiteral("conflict"));
    CHECK(syncActionName(static_cast<SyncAction>(200)) == QStringLiteral("skipped"));
    CHECK(syncReasonName(SyncReason::RemoteChangedLocalDeleted) ==
          QStringLiteral("remote-changed-local-deleted"));
    CHECK(syncReasonName(static_cast<SyncReason>(200)) == QStringLiteral("deletes-kept"));
}

TEST_CASE("a decision on the preview leaks into no other row")
{
    const SyncPair pair = pairOf();
    const SyncTree local{{QStringLiteral("only-here.png"), file(10, 100)},
                         {QStringLiteral("clash.png"), file(20, 200)}};
    const SyncTree remote{{QStringLiteral("only-there.png"), file(10, 100)},
                          {QStringLiteral("clash.png"), file(30, 300)}};
    const std::vector<SyncStep> planned = planFolderSync(pair, {}, {}, local, remote);
    REQUIRE(planned.size() == 3);

    SyncChoices choices;
    choices[QStringLiteral("only-here.png")] = SyncChoice::Skip;
    choices[QStringLiteral("clash.png")] = SyncChoice::Push;
    const std::vector<SyncStep> decided = applySyncChoices(planned, choices, pair, local, remote);
    REQUIRE(decided.size() == planned.size());

    const SyncStep* skipped = stepFor(decided, QStringLiteral("only-here.png"));
    REQUIRE(skipped != nullptr);
    CHECK(skipped->action == SyncAction::Skipped);
    CHECK(skipped->reason == SyncReason::Chosen);

    const SyncStep* pushed = stepFor(decided, QStringLiteral("clash.png"));
    REQUIRE(pushed != nullptr);
    CHECK(pushed->action == SyncAction::Push);
    CHECK(pushed->reason == SyncReason::Chosen);

    // The row nobody decided about keeps the plan's own answer and reason.
    const SyncStep* untouched = stepFor(decided, QStringLiteral("only-there.png"));
    REQUIRE(untouched != nullptr);
    CHECK(untouched->action == SyncAction::Pull);
    CHECK(untouched->reason == SyncReason::NewRemote);
}

TEST_CASE("deleting both copies writes one step per side that has the file")
{
    const SyncPair pair = pairOf();
    const SyncTree local{{QStringLiteral("both.png"), file(10, 100)},
                         {QStringLiteral("here.png"), file(10, 100)}};
    const SyncTree remote{{QStringLiteral("both.png"), file(10, 100)},
                          {QStringLiteral("there.png"), file(10, 100)}};
    const std::vector<SyncStep> planned = planFolderSync(pair, {}, {}, local, remote);

    SyncChoices choices;
    choices[QStringLiteral("both.png")] = SyncChoice::DeleteBoth;
    choices[QStringLiteral("here.png")] = SyncChoice::DeleteBoth;
    choices[QStringLiteral("there.png")] = SyncChoice::DeleteBoth;
    const std::vector<SyncStep> decided = applySyncChoices(planned, choices, pair, local, remote);

    // both.png: one step for each copy. here.png and there.png: only the side that holds them.
    CHECK(countAction(decided, SyncAction::QuarantineLocal) == 2);
    CHECK(countAction(decided, SyncAction::TrashRemote) == 2);
    CHECK(decided.size() == 4);
    for (const SyncStep& step : decided) {
        CHECK(step.reason == SyncReason::Chosen);
    }

    // The policy still decides how a deletion travels: true propagation removes instead of moving.
    const SyncPair strict = pairOf(SyncDirection::TwoWay, SyncDeletePolicy::Propagate);
    const std::vector<SyncStep> removed = applySyncChoices(planned, choices, strict, local, remote);
    CHECK(countAction(removed, SyncAction::DeleteLocal) == 2);
    CHECK(countAction(removed, SyncAction::DeleteRemote) == 2);
}

TEST_CASE("a decision the folders cannot carry out leaves the plan alone")
{
    const SyncPair down = pairOf(SyncDirection::Down);
    const SyncTree local{{QStringLiteral("here.png"), file(10, 100)}};
    const SyncTree remote{{QStringLiteral("there.png"), file(10, 100)}};
    const std::vector<SyncStep> planned = planFolderSync(down, {}, {}, local, remote);

    // Nothing on the phone to pull, nothing this pair is allowed to push, nothing to remove on the
    // side that decided against copying.
    SyncChoices choices;
    choices[QStringLiteral("here.png")] = SyncChoice::Push;
    choices[QStringLiteral("there.png")] = SyncChoice::Pull;
    choices[QStringLiteral("missing.png")] = SyncChoice::DeleteBoth;
    const std::vector<SyncStep> decided = applySyncChoices(planned, choices, down, local, remote);

    const SyncStep* here = stepFor(decided, QStringLiteral("here.png"));
    REQUIRE(here != nullptr);
    CHECK(here->action == SyncAction::Skipped); // the plan's own reading: one-way down skips it

    const SyncStep* there = stepFor(decided, QStringLiteral("there.png"));
    REQUIRE(there != nullptr);
    CHECK(there->action == SyncAction::Pull); // already what the plan said, and allowed

    // A path that is not in the plan never appears out of nowhere.
    CHECK(stepFor(decided, QStringLiteral("missing.png")) == nullptr);
}

TEST_CASE("choice names survive a round trip through the settings file")
{
    for (const SyncChoice choice : {SyncChoice::Follow, SyncChoice::Push, SyncChoice::Pull,
                                    SyncChoice::DeleteBoth, SyncChoice::Skip}) {
        const std::optional<SyncChoice> back = parseSyncChoice(syncChoiceName(choice));
        REQUIRE(back.has_value());
        CHECK(*back == choice);
    }
    CHECK_FALSE(parseSyncChoice(QStringLiteral("delete-everything")).has_value());
}

TEST_CASE("the type column is the file's own extension, and a folder or a dotfile has none")
{
    CHECK(syncExtensionOf(QStringLiteral("holiday.png")) == QStringLiteral("png"));
    CHECK(syncExtensionOf(QStringLiteral("Holiday.JPG")) == QStringLiteral("jpg"));
    CHECK(syncExtensionOf(QStringLiteral("backup.tar.gz")) == QStringLiteral("gz"));
    CHECK(syncExtensionOf(QStringLiteral("photos/2026/a.pdf")) == QStringLiteral("pdf"));
    // A name that only looks like it has one: a folder, a dotfile, a trailing dot.
    CHECK(syncExtensionOf(QStringLiteral("photos")).isEmpty());
    CHECK(syncExtensionOf(QStringLiteral("photos.2026/holiday")).isEmpty());
    CHECK(syncExtensionOf(QStringLiteral(".gitignore")).isEmpty());
    CHECK(syncExtensionOf(QStringLiteral("notes.")).isEmpty());
    CHECK(syncExtensionOf(QString()).isEmpty());
}

TEST_CASE("a pair that keeps both copies leaves a conflict a conflict")
{
    const SyncPair pair = pairOf();
    REQUIRE(pair.conflictPolicy == SyncConflictPolicy::KeepBoth);
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree local{{QStringLiteral("a.png"), file(20, 200)}};
    const SyncTree remote{{QStringLiteral("a.png"), file(30, 300)}};

    const std::vector<SyncStep> steps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
    const SyncStep* const step = stepFor(steps, QStringLiteral("a.png"));
    REQUIRE(step != nullptr);
    CHECK(step->action == SyncAction::Conflict);
    CHECK(step->reason == SyncReason::BothChanged);
}

TEST_CASE("a winning policy turns a conflict into one copy, in the direction it names")
{
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree local{{QStringLiteral("a.png"), file(20, 200)}};
    const SyncTree remote{{QStringLiteral("a.png"), file(30, 300)}};

    SyncPair pair = pairOf();
    pair.conflictPolicy = SyncConflictPolicy::LocalWins;
    const std::vector<SyncStep> mineSteps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
    const SyncStep* const mine = stepFor(mineSteps, QStringLiteral("a.png"));
    REQUIRE(mine != nullptr);
    CHECK(mine->action == SyncAction::Push);
    CHECK(mine->reason == SyncReason::ConflictLocalWon);

    pair.conflictPolicy = SyncConflictPolicy::RemoteWins;
    const std::vector<SyncStep> theirsSteps = planFolderSync(pair, baseLocal, baseRemote, local, remote);
    const SyncStep* const theirs = stepFor(theirsSteps, QStringLiteral("a.png"));
    REQUIRE(theirs != nullptr);
    CHECK(theirs->action == SyncAction::Pull);
    CHECK(theirs->reason == SyncReason::ConflictRemoteWon);
}

TEST_CASE("a winning policy also settles two files that are new on both sides")
{
    const SyncTree local{{QStringLiteral("a.png"), file(20, 200)}};
    const SyncTree remote{{QStringLiteral("a.png"), file(30, 300)}};

    SyncPair pair = pairOf();
    pair.conflictPolicy = SyncConflictPolicy::RemoteWins;
    const std::vector<SyncStep> steps = planFolderSync(pair, {}, {}, local, remote);
    const SyncStep* const step = stepFor(steps, QStringLiteral("a.png"));
    REQUIRE(step != nullptr);
    CHECK(step->action == SyncAction::Pull);
    CHECK(step->reason == SyncReason::ConflictRemoteWon);
}

TEST_CASE("newer wins picks the later copy and leaves a tie alone")
{
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};

    SyncPair pair = pairOf();
    pair.conflictPolicy = SyncConflictPolicy::NewerWins;

    const SyncTree olderHere{{QStringLiteral("a.png"), file(20, 200)}};
    const SyncTree newerThere{{QStringLiteral("a.png"), file(30, 300)}};
    const std::vector<SyncStep> pulledSteps = planFolderSync(pair, baseLocal, baseRemote, olderHere, newerThere);
    const SyncStep* const pulled = stepFor(pulledSteps, QStringLiteral("a.png"));
    REQUIRE(pulled != nullptr);
    CHECK(pulled->action == SyncAction::Pull);
    CHECK(pulled->reason == SyncReason::ConflictRemoteWon);

    const SyncTree newerHere{{QStringLiteral("a.png"), file(30, 300)}};
    const SyncTree olderThere{{QStringLiteral("a.png"), file(20, 200)}};
    const std::vector<SyncStep> pushedSteps = planFolderSync(pair, baseLocal, baseRemote, newerHere, olderThere);
    const SyncStep* const pushed = stepFor(pushedSteps, QStringLiteral("a.png"));
    REQUIRE(pushed != nullptr);
    CHECK(pushed->action == SyncAction::Push);
    CHECK(pushed->reason == SyncReason::ConflictLocalWon);

    // adb only reports whole seconds, so a tie cannot be broken honestly: both copies are kept.
    const SyncTree same{{QStringLiteral("a.png"), file(25, 250)}};
    const std::vector<SyncStep> tiedSteps = planFolderSync(pair, baseLocal, baseRemote, same, same);
    const SyncStep* const tied = stepFor(tiedSteps, QStringLiteral("a.png"));
    REQUIRE(tied != nullptr);
    CHECK(tied->action == SyncAction::Conflict);

    // One second apart is a tie too: that is the slack the whole comparison already allows.
    const SyncTree almost{{QStringLiteral("a.png"), file(25, 251)}};
    const std::vector<SyncStep> closeSteps = planFolderSync(pair, baseLocal, baseRemote, same, almost);
    const SyncStep* const close = stepFor(closeSteps, QStringLiteral("a.png"));
    REQUIRE(close != nullptr);
    CHECK(close->action == SyncAction::Conflict);
}

TEST_CASE("a one-way pair is not bent by its conflict policy")
{
    SyncPair down = pairOf(SyncDirection::Down);
    down.conflictPolicy = SyncConflictPolicy::LocalWins;
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree local{{QStringLiteral("a.png"), file(20, 200)}};
    const SyncTree remote{{QStringLiteral("a.png"), file(30, 300)}};

    const std::vector<SyncStep> downSteps = planFolderSync(down, baseLocal, baseRemote, local, remote);
    const SyncStep* const step = stepFor(downSteps, QStringLiteral("a.png"));
    REQUIRE(step != nullptr);
    CHECK(step->action == SyncAction::Skipped);
    CHECK(step->reason == SyncReason::OneWayDown);

    SyncPair up = pairOf(SyncDirection::Up);
    up.conflictPolicy = SyncConflictPolicy::RemoteWins;
    const std::vector<SyncStep> upSteps = planFolderSync(up, baseLocal, baseRemote, local, remote);
    const SyncStep* const other = stepFor(upSteps, QStringLiteral("a.png"));
    REQUIRE(other != nullptr);
    CHECK(other->action == SyncAction::Skipped);
    CHECK(other->reason == SyncReason::OneWayUp);
}

TEST_CASE("a folder against a file stays a conflict whatever the policy says")
{
    // Overwriting either way would destroy a whole tree, so no policy may pick a side here.
    const SyncTree local{{QStringLiteral("holiday"), folder()}};
    const SyncTree remote{{QStringLiteral("holiday"), file(30, 300)}};

    for (const SyncConflictPolicy policy :
         {SyncConflictPolicy::LocalWins, SyncConflictPolicy::RemoteWins, SyncConflictPolicy::NewerWins}) {
        SyncPair pair = pairOf();
        pair.conflictPolicy = policy;
        const std::vector<SyncStep> steps = planFolderSync(pair, {}, {}, local, remote);
        const SyncStep* const step = stepFor(steps, QStringLiteral("holiday"));
        REQUIRE(step != nullptr);
        CHECK(step->action == SyncAction::Conflict);
        CHECK(step->reason == SyncReason::BothNew);
    }
}

TEST_CASE("conflict policy names survive a round trip and an unknown name keeps both")
{
    for (const SyncConflictPolicy policy : {SyncConflictPolicy::KeepBoth, SyncConflictPolicy::LocalWins,
                                            SyncConflictPolicy::RemoteWins,
                                            SyncConflictPolicy::NewerWins}) {
        CHECK(parseSyncConflictPolicy(syncConflictPolicyName(policy)) == policy);
    }
    CHECK(parseSyncConflictPolicy(QStringLiteral("newest-wins")) == SyncConflictPolicy::KeepBoth);
    CHECK(parseSyncConflictPolicy(QString()) == SyncConflictPolicy::KeepBoth);
}


TEST_CASE("a row offers exactly the decisions its two copies allow")
{
    using gs::app::syncChoicesFor;

    // This computer's copy only: it can go up, it can be removed on both sides, it can be left
    // alone. There is nothing on the phone to copy here.
    CHECK(syncChoicesFor(true, false, SyncDirection::TwoWay)
          == std::vector<SyncChoice>{SyncChoice::Push, SyncChoice::DeleteBoth, SyncChoice::Skip});
    CHECK(syncChoicesFor(false, true, SyncDirection::TwoWay)
          == std::vector<SyncChoice>{SyncChoice::Pull, SyncChoice::DeleteBoth, SyncChoice::Skip});
    CHECK(syncChoicesFor(true, true, SyncDirection::TwoWay)
          == std::vector<SyncChoice>{SyncChoice::Push, SyncChoice::Pull, SyncChoice::DeleteBoth,
                                     SyncChoice::Skip});

    // A one-way pair does not offer the copy that goes against it, even when the file is on both
    // sides: an entry that the run would silently drop is worse than no entry.
    CHECK(syncChoicesFor(true, true, SyncDirection::Up)
          == std::vector<SyncChoice>{SyncChoice::Push, SyncChoice::DeleteBoth, SyncChoice::Skip});
    CHECK(syncChoicesFor(true, true, SyncDirection::Down)
          == std::vector<SyncChoice>{SyncChoice::Pull, SyncChoice::DeleteBoth, SyncChoice::Skip});

    // A path neither side holds has nothing to do but be left alone.
    CHECK(syncChoicesFor(false, false, SyncDirection::TwoWay) == std::vector<SyncChoice>{SyncChoice::Skip});

    // Following the plan is the absence of a decision, so it is never offered as one.
    for (const SyncChoice choice : syncChoicesFor(true, true, SyncDirection::TwoWay)) {
        CHECK(choice != SyncChoice::Follow);
    }
}

TEST_CASE("the run refuses exactly what the menu does not offer")
{
    // One pair, read both ways: whatever syncChoicesFor leaves out is what applySyncChoices drops,
    // because the two ask the same function. This is the test that keeps them from drifting apart.
    const SyncPair up = pairOf(SyncDirection::Up);
    const SyncTree local{{QStringLiteral("here.png"), file(10, 100)}};
    const SyncTree remote{{QStringLiteral("there.png"), file(10, 100)}};
    const std::vector<SyncStep> planned = planFolderSync(up, {}, {}, local, remote);

    SyncChoices choices;
    choices[QStringLiteral("here.png")] = SyncChoice::Pull; // nothing on the phone to pull
    choices[QStringLiteral("there.png")] = SyncChoice::Push; // nothing here to push
    const std::vector<SyncStep> decided = applySyncChoices(planned, choices, up, local, remote);

    const SyncStep* here = stepFor(decided, QStringLiteral("here.png"));
    REQUIRE(here != nullptr);
    // The plan already wants this one on the phone, and "copy here" cannot apply to a row
    // that has nothing on the phone, so the decision is dropped and the plan's answer stands.
    CHECK(here->action == SyncAction::Push);

    const SyncStep* there = stepFor(decided, QStringLiteral("there.png"));
    REQUIRE(there != nullptr);
    CHECK(there->action == SyncAction::Skipped);

    // And what the menu does offer is carried out, so the rule is not simply "refuse everything".
    SyncChoices allowed;
    allowed[QStringLiteral("here.png")] = SyncChoice::Push;
    const std::vector<SyncStep> pushed = applySyncChoices(planned, allowed, up, local, remote);
    const SyncStep* pushedHere = stepFor(pushed, QStringLiteral("here.png"));
    REQUIRE(pushedHere != nullptr);
    CHECK(pushedHere->action == SyncAction::Push);
    CHECK(pushedHere->reason == SyncReason::Chosen);
}

TEST_CASE("how far two times may drift before a file counts as changed is the pair's setting")
{
    // One side was copied four seconds later than the other. With the default tolerance of two
    // seconds that is a change; with five it is the same file. The setting is only worth storing if
    // it reaches this decision, which is what this test pins down.
    const SyncPair pair = pairOf();
    const SyncTree baseLocal{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree baseRemote{{QStringLiteral("a.png"), file(10, 100)}};
    const SyncTree local{{QStringLiteral("a.png"), file(10, 104)}};
    const SyncTree remote{{QStringLiteral("a.png"), file(10, 100)}};

    const std::vector<SyncStep> tight =
        planFolderSync(pair, baseLocal, baseRemote, local, remote, SyncPlanOptions{.mtimeSlack = 2});
    REQUIRE(tight.size() == 1);
    CHECK(tight.front().action == SyncAction::Push);
    CHECK(tight.front().reason == SyncReason::ChangedLocal);

    const std::vector<SyncStep> loose =
        planFolderSync(pair, baseLocal, baseRemote, local, remote, SyncPlanOptions{.mtimeSlack = 5});
    REQUIRE(loose.size() == 1);
    CHECK(loose.front().action == SyncAction::None);
    CHECK(loose.front().reason == SyncReason::Unchanged);

    // Zero is a legitimate setting: only the very same second counts as the same file, so a one
    // second difference is already a change.
    const SyncTree close{{QStringLiteral("a.png"), file(10, 101)}};
    const std::vector<SyncStep> exact =
        planFolderSync(pair, baseLocal, baseRemote, close, remote, SyncPlanOptions{.mtimeSlack = 0});
    REQUIRE(exact.size() == 1);
    CHECK(exact.front().action == SyncAction::Push);
}
