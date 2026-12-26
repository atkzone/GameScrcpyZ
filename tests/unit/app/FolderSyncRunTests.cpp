#include "FolderSyncRun.h"

#include <QDir>
#include <QFile>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <doctest/doctest.h>

#include <filesystem>
#include <stop_token>
#include <system_error>

namespace {

using namespace gs::app;

// Stands in for adb and for the local file calls a run would make. Every remote action is recorded in
// order, so a test can say "the folder was made before the file went in" instead of only "it happened".
struct FakeTransport {
    SyncTransport transport;
    QStringList calls;
    QString pushProblem;
    QString pullProblem;
    QString shellProblem;
    QString makeFolderProblem;
    QString removeProblem;
    QString renameProblem;

    FakeTransport()
    {
        transport.push = [this](const QString& local, const QString& remote, std::stop_token) {
            calls << QStringLiteral("push %1 %2").arg(local, remote);
            return pushProblem;
        };
        transport.pull = [this](const QString& remote, const QString& local, std::stop_token) {
            calls << QStringLiteral("pull %1 %2").arg(remote, local);
            return pullProblem;
        };
        transport.shell = [this](const QString& command) {
            calls << QStringLiteral("shell %1").arg(command);
            return shellProblem;
        };
        transport.makeRemoteFolder = [this](const QString& folder) {
            calls << QStringLiteral("mkdir %1").arg(folder);
            return makeFolderProblem;
        };
        transport.removeRemote = [this](const QString& path) {
            calls << QStringLiteral("rm %1").arg(path);
            return removeProblem;
        };
        transport.renameRemote = [this](const QString& from, const QString& to) {
            calls << QStringLiteral("mv %1 %2").arg(from, to);
            return renameProblem;
        };
    }

    [[nodiscard]] bool saw(const QString& prefix) const
    {
        for (const QString& call : calls) {
            if (call.startsWith(prefix)) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] int indexOf(const QString& prefix) const
    {
        for (int index = 0; index < calls.size(); ++index) {
            if (calls[index].startsWith(prefix)) {
                return index;
            }
        }
        return -1;
    }
};

struct Fixture {
    QTemporaryDir folder;
    std::filesystem::path root;
    SyncRunContext context;

    Fixture()
    {
        root = std::filesystem::path(folder.path().toStdWString());
        context.pair.id = QStringLiteral("p-1");
        context.pair.name = QStringLiteral("Pictures");
        context.pair.left = SyncEndpoint{SyncEndpointKind::Local, QString(), QString()};
        context.pair.right = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("SERIAL"),
                                          QStringLiteral("/sdcard/DCIM")};
        context.localRoot = root;
        context.now = 1795817700;
    }

    void writeFile(const QString& name, const QByteArray& text)
    {
        QFile file(folder.filePath(name));
        REQUIRE(file.open(QIODevice::WriteOnly));
        REQUIRE(file.write(text) == text.size());
    }

    [[nodiscard]] SyncRunResult run(const std::vector<SyncStep>& steps, const SyncTransport& transport,
                                    std::stop_token stop = {})
    {
        return executeSyncPlan(context, steps, transport, stop);
    }
};

}

TEST_CASE("pushing a file sends it and then fixes the mode and the time")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "hi");
    fixture.context.local[QStringLiteral("a.txt")] =
        SyncEntry{.size = 2, .mtime = 1795817600, .mode = 0644, .directory = false};

    FakeTransport fake;
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
                    fake.transport);

    CHECK(result.ok());
    CHECK_FALSE(result.cancelled);
    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    CHECK_FALSE(result.items[0].attributeSkipped);

    // adb push carries neither the mode nor the mtime, so both follow it (manual 9.7).
    REQUIRE(fake.calls.size() == 3);
    CHECK(fake.calls[0].endsWith(QStringLiteral("/sdcard/DCIM/a.txt")));
    CHECK(fake.calls[0].startsWith(QStringLiteral("push ")));
    CHECK(fake.calls[1].startsWith(QStringLiteral("shell chmod 0644 ")));
    CHECK(fake.calls[2].startsWith(QStringLiteral("shell TZ=UTC touch -t ")));

    CHECK(countSyncItems(result.items).addedUp == 1);
}

TEST_CASE("a folder goes in before the files inside it, and its time is set last")
{
    Fixture fixture;
    // The folder carries its own time, otherwise there is nothing to set last and the assertion
    // below has no subject.
    fixture.context.local[QStringLiteral("pics")] =
        SyncEntry{.mtime = 1795817600, .mode = 0755, .directory = true};
    fixture.context.local[QStringLiteral("pics/a.jpg")] = SyncEntry{.size = 10, .mtime = 1795817600, .mode = 0644};

    FakeTransport fake;
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("pics/a.jpg"), .action = SyncAction::Push, .reason = SyncReason::NewLocal},
                     SyncStep{.rel = QStringLiteral("pics"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
                    fake.transport);

    CHECK(result.items.size() == 2);
    // The file step was listed first and still went second: a file cannot land in a folder that is
    // not there yet.
    CHECK(fake.indexOf(QStringLiteral("mkdir /sdcard/DCIM/pics")) == 0);
    CHECK(fake.indexOf(QStringLiteral("push ")) == 1);
    // The folder's own time is the very last thing, after every child write.
    CHECK(fake.calls.last().startsWith(QStringLiteral("shell TZ=UTC touch -t ")));
    CHECK(fake.calls[fake.calls.size() - 2].startsWith(QStringLiteral("shell chmod 0755 ")));
}

TEST_CASE("pulling a file brings the mode and the time along")
{
    Fixture fixture;
    fixture.context.remote[QStringLiteral("readme.txt")] =
        SyncEntry{.size = 7, .mtime = 1795817600, .mode = 0444, .directory = false};

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("readme.txt"), .action = SyncAction::Pull, .reason = SyncReason::NewRemote}},
        fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    // The fake does not create the file, so setting its attributes fails; that is reported without
    // turning the step into a failure (manual 9.7).
    CHECK(result.items[0].attributeSkipped);
    CHECK(fake.saw(QStringLiteral("pull /sdcard/DCIM/readme.txt")));
    CHECK(countSyncItems(result.items).addedDown == 1);
}

TEST_CASE("versioning parks the local copy a pull is about to overwrite")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "old-local");
    fixture.context.local[QStringLiteral("a.txt")] =
        SyncEntry{.size = 9, .mtime = 1795817600, .mode = 0644, .directory = false};
    fixture.context.remote[QStringLiteral("a.txt")] =
        SyncEntry{.size = 5, .mtime = 1795817700, .mode = 0644, .directory = false};
    fixture.context.versioning = true;
    fixture.context.keepVersions = 5;

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Pull, .reason = SyncReason::ChangedRemote}},
        fake.transport);

    CHECK(result.ok());
    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    // The old local copy was parked under the versions tree before the pull replaced it.
    const std::filesystem::path parked =
        fixture.root / L".gamescrcpy-sync" / L"versions" / L"20261127-221500-a.txt";
    std::error_code error;
    CHECK(std::filesystem::exists(parked, error));
    CHECK(fake.saw(QStringLiteral("pull /sdcard/DCIM/a.txt")));
}

TEST_CASE("versioning pulls the phone's copy before a push overwrites it")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "new-local");
    fixture.context.local[QStringLiteral("a.txt")] =
        SyncEntry{.size = 9, .mtime = 1795817700, .mode = 0644, .directory = false};
    fixture.context.remote[QStringLiteral("a.txt")] =
        SyncEntry{.size = 5, .mtime = 1795817600, .mode = 0644, .directory = false};
    fixture.context.versioning = true;
    fixture.context.keepVersions = 5;

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::ChangedLocal}},
        fake.transport);

    CHECK(result.ok());
    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    // The phone's old copy is pulled into the versions tree before the push replaces it.
    CHECK(fake.saw(QStringLiteral("pull /sdcard/DCIM/a.txt")));
    CHECK(fake.saw(QStringLiteral("push ")));
    const int pullAt = fake.indexOf(QStringLiteral("pull /sdcard/DCIM/a.txt"));
    const int pushAt = fake.indexOf(QStringLiteral("push "));
    CHECK(pullAt >= 0);
    CHECK(pushAt >= 0);
    CHECK(pullAt < pushAt);
}

TEST_CASE("a fresh copy parks nothing, even with versioning on")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "brand-new");
    // Only the local side knows the file: this is a fresh copy, not an overwrite.
    fixture.context.local[QStringLiteral("a.txt")] =
        SyncEntry{.size = 9, .mtime = 1795817700, .mode = 0644, .directory = false};
    fixture.context.versioning = true;
    fixture.context.keepVersions = 5;

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
        fake.transport);

    CHECK(result.ok());
    // No pull parks a phone copy that does not exist, and no local version is parked either.
    CHECK_FALSE(fake.saw(QStringLiteral("pull ")));
    CHECK(fake.saw(QStringLiteral("push ")));
}

TEST_CASE("a conflict keeps both copies and ends in one pass")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("note.md"), "here");
    fixture.context.local[QStringLiteral("note.md")] = SyncEntry{.size = 4, .mtime = 1795817600, .mode = 0644};
    fixture.context.remote[QStringLiteral("note.md")] = SyncEntry{.size = 5, .mtime = 1795817650, .mode = 0644};

    FakeTransport fake;
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("note.md"), .action = SyncAction::Conflict, .reason = SyncReason::BothChanged}},
                    fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    // The phone's copy is kept under a conflict name next to the file; this computer's copy then
    // takes the original name on both sides, so the pair does not fight over it on the next run.
    REQUIRE(fake.calls.size() >= 2);
    CHECK(fake.calls[0].startsWith(QStringLiteral("pull /sdcard/DCIM/note.md ")));
    CHECK(fake.calls[0].contains(QStringLiteral("note.sync-conflict-remote-20261127-")));
    CHECK(fake.calls[0].endsWith(QStringLiteral(".md")));
    CHECK(fake.calls[1].endsWith(QStringLiteral("/sdcard/DCIM/note.md")));
    CHECK(countSyncItems(result.items).conflicts == 1);
}

TEST_CASE("a quarantine moves the local copy into the sync folder's trash")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("gone.txt"), "bye");
    fixture.context.local[QStringLiteral("gone.txt")] = SyncEntry{.size = 3, .mtime = 1, .mode = 0644};

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("gone.txt"), .action = SyncAction::QuarantineLocal, .reason = SyncReason::DeletedRemote}},
        fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    CHECK_FALSE(QFile::exists(fixture.folder.filePath(QStringLiteral("gone.txt"))));
    // The day of the run is part of the path, which is what makes "keep thirty days" a matter of
    // removing old folders.
    const QString kept = QStringLiteral(".gamescrcpy-sync/trash/20261127/gone.txt");
    CHECK(QFile::exists(fixture.folder.filePath(kept)));
    CHECK(fake.calls.isEmpty());
    CHECK(countSyncItems(result.items).deletedLocal == 1);
}

TEST_CASE("a folder does not get moved into the trash copy of itself")
{
    Fixture fixture;
    // The children go first, so by the time the folder's own step runs its trash target exists as an
    // empty folder. On Windows `rename` refuses an existing target, and the whole step would be
    // reported as failed even though every file was already safe.
    const std::filesystem::path shell = fixture.root / L".gamescrcpy-sync" / L"trash" / L"20261127" / L"old";
    std::filesystem::create_directories(shell);
    std::filesystem::create_directories(fixture.root / L"old");
    fixture.context.local[QStringLiteral("old")] = SyncEntry{.directory = true};

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("old"), .action = SyncAction::QuarantineLocal, .reason = SyncReason::DeletedRemote}},
        fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    CHECK_FALSE(std::filesystem::exists(fixture.root / L"old"));
    CHECK(std::filesystem::is_directory(shell));
    CHECK(countSyncItems(result.items).deletedLocal == 1);
}

TEST_CASE("a remote trash makes the folder it needs and then moves the file")
{
    Fixture fixture;
    fixture.context.remote[QStringLiteral("old/a.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644, .directory = false};

    FakeTransport fake;
    const SyncRunResult result = fixture.run(
        {SyncStep{.rel = QStringLiteral("old/a.txt"), .action = SyncAction::TrashRemote, .reason = SyncReason::DeletedLocal}},
        fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    REQUIRE(fake.calls.size() == 2);
    CHECK(fake.calls[0] == QStringLiteral("mkdir /sdcard/DCIM/.gamescrcpy-sync/trash/20261127/old"));
    CHECK(fake.calls[1] == QStringLiteral("mv /sdcard/DCIM/old/a.txt /sdcard/DCIM/.gamescrcpy-sync/trash/20261127/old/a.txt"));
    CHECK(countSyncItems(result.items).deletedRemote == 1);
}

TEST_CASE("a delete-empty removes the folder after the files in it")
{
    Fixture fixture;
    fixture.context.remote[QStringLiteral("old")] = SyncEntry{.directory = true};
    fixture.context.remote[QStringLiteral("old/a.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644};

    FakeTransport fake;
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("old"), .action = SyncAction::DeleteRemote, .reason = SyncReason::DeletedLocal},
                     SyncStep{.rel = QStringLiteral("old/a.txt"), .action = SyncAction::DeleteRemote, .reason = SyncReason::DeletedLocal}},
                    fake.transport);

    CHECK(result.items.size() == 2);
    REQUIRE(fake.calls.size() == 2);
    // Deepest first: deleting the folder first would drag the file along and leave a second step
    // reporting on a path that no longer exists.
    CHECK(fake.calls[0] == QStringLiteral("rm /sdcard/DCIM/old/a.txt"));
    CHECK(fake.calls[1] == QStringLiteral("rm /sdcard/DCIM/old"));
}

TEST_CASE("a skipped step is reported without touching anything")
{
    Fixture fixture;
    fixture.context.local[QStringLiteral("a.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644};

    FakeTransport fake;
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Skipped, .reason = SyncReason::OneWayUp}},
                    fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Skipped);
    CHECK(result.items[0].detail.contains(QStringLiteral("one-way up")));
    CHECK(fake.calls.isEmpty());
    CHECK(countSyncItems(result.items).skipped == 1);
}

TEST_CASE("one failing file does not stop the run")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "a");
    fixture.writeFile(QStringLiteral("b.txt"), "b");
    fixture.context.local[QStringLiteral("a.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644};
    fixture.context.local[QStringLiteral("b.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644};

    FakeTransport fake;
    fake.pushProblem = QStringLiteral("Permission denied");
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal},
                     SyncStep{.rel = QStringLiteral("b.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
                    fake.transport);

    REQUIRE(result.items.size() == 2);
    CHECK(result.items[0].outcome == SyncOutcome::Failed);
    CHECK(result.items[0].detail == QStringLiteral("Permission denied"));
    CHECK(result.items[1].outcome == SyncOutcome::Failed);
    // Both were attempted: the second file was not dropped because the first one refused.
    CHECK(fake.calls.size() == 2);
    const SyncCounts counts = countSyncItems(result.items);
    CHECK(counts.failed == 2);
    CHECK(counts.addedUp == 0);
}

TEST_CASE("an attribute that cannot be set is noted, not turned into a failure")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "a");
    fixture.context.local[QStringLiteral("a.txt")] = SyncEntry{.size = 1, .mtime = 1795817600, .mode = 0644};

    FakeTransport fake;
    fake.shellProblem = QStringLiteral("chmod: not permitted");
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
                    fake.transport);

    REQUIRE(result.items.size() == 1);
    CHECK(result.items[0].outcome == SyncOutcome::Done);
    CHECK(result.items[0].attributeSkipped);
    CHECK(result.items[0].detail.contains(QStringLiteral("not permitted")));
}

TEST_CASE("cancelling stops before the rest of the files and says so")
{
    Fixture fixture;
    fixture.writeFile(QStringLiteral("a.txt"), "a");
    fixture.context.local[QStringLiteral("a.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644};
    fixture.context.local[QStringLiteral("b.txt")] = SyncEntry{.size = 1, .mtime = 1, .mode = 0644};

    FakeTransport fake;
    std::stop_source source;
    source.request_stop();
    const SyncRunResult result =
        fixture.run({SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal},
                     SyncStep{.rel = QStringLiteral("b.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
                    fake.transport, source.get_token());

    CHECK(result.cancelled);
    REQUIRE(result.items.size() == 2);
    CHECK(result.items[0].outcome == SyncOutcome::Cancelled);
    CHECK(result.items[1].outcome == SyncOutcome::Cancelled);
    CHECK(fake.calls.isEmpty());
    CHECK(countSyncItems(result.items).skipped == 2);
}

TEST_CASE("a run cannot start without a phone side or a local folder")
{
    Fixture fixture;
    const SyncTransport empty;
    const SyncRunResult missing = fixture.run(
        {SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}}, empty);
    CHECK_FALSE(missing.ok());
    CHECK(missing.items.empty());

    FakeTransport fake;
    fixture.context.localRoot = fixture.root / L"nowhere";
    const SyncRunResult gone = fixture.run(
        {SyncStep{.rel = QStringLiteral("a.txt"), .action = SyncAction::Push, .reason = SyncReason::NewLocal}},
        fake.transport);
    CHECK_FALSE(gone.ok());
    CHECK(gone.problem.contains(QStringLiteral("local folder")));
}

TEST_CASE("a report keeps the counts, the reasons and the truncation")
{
    SyncPair pair;
    pair.id = QStringLiteral("p-1");
    pair.name = QStringLiteral("Pictures");

    SyncRunItem item;
    item.rel = QStringLiteral("a.txt");
    item.action = SyncAction::Push;
    item.reason = SyncReason::NewLocal;
    item.outcome = SyncOutcome::Done;

    SyncRunItem skipped;
    skipped.rel = QStringLiteral("b.txt");
    skipped.action = SyncAction::Skipped;
    skipped.reason = SyncReason::OneWayUp;
    skipped.outcome = SyncOutcome::Skipped;
    skipped.detail = QStringLiteral("one-way up: not downloading");

    SyncRunResult result;
    result.items = {item, skipped, item, item};

    const SyncReport report = makeSyncReport(pair, 1000, result, 1060);
    CHECK(report.startedAt == 1000);
    CHECK(report.finishedAt == 1060);
    CHECK(report.counts.addedUp == 3);
    CHECK(report.counts.skipped == 1);
    CHECK_FALSE(report.truncated);

    const QByteArray text = writeSyncReport(report);
    QString problem;
    const std::optional<SyncReport> back = parseSyncReport(text, &problem);
    REQUIRE(back.has_value());
    CHECK(problem.isEmpty());
    CHECK(*back == report);

    // The phone-side sweep rides along with the report, so the history shows what it did as well.
    SyncReport swept = report;
    swept.trashedDays = {QStringLiteral("20251124"), QStringLiteral("20251125")};
    swept.trashProblem = QStringLiteral("20251126: rm refused");
    const std::optional<SyncReport> sweptBack = parseSyncReport(writeSyncReport(swept), &problem);
    REQUIRE(sweptBack.has_value());
    CHECK(*sweptBack == swept);

    // A long run keeps the first lines and says that it did; the counts stay whole.
    const SyncReport cut = makeSyncReport(pair, 1000, result, 1060, 2);
    CHECK(cut.truncated);
    CHECK(cut.items.size() == 2);
    CHECK(cut.counts.addedUp == 3);
}

TEST_CASE("a report that is not one is refused rather than half read")
{
    QString problem;
    CHECK_FALSE(parseSyncReport(QByteArrayLiteral("{}"), &problem).has_value());
    CHECK(problem.contains(QStringLiteral("not a folder sync report")));
    CHECK_FALSE(parseSyncReport(QByteArrayLiteral("nonsense"), &problem).has_value());
    CHECK_FALSE(parseSyncReport(QByteArrayLiteral("{\"format\":\"gamescrcpy.folder-sync.report\",\"version\":99}"),
                               &problem)
                     .has_value());
    CHECK(problem.contains(QStringLiteral("newer")));
}

TEST_CASE("reports are saved one per run and listed newest first")
{
    QTemporaryDir logs;
    REQUIRE(logs.isValid());
    const std::filesystem::path folder(logs.path().toStdWString());

    SyncPair pair;
    pair.id = QStringLiteral("p-1");
    SyncRunResult empty;
    const SyncReport first = makeSyncReport(pair, 1795817600, empty, 1795817610);
    QString problem;
    REQUIRE(saveSyncReport(folder / L"logs", first, &problem));
    CHECK(problem.isEmpty());
    REQUIRE(saveSyncReport(folder / L"logs", makeSyncReport(pair, 1795817700, empty, 1795817710), &problem));

    const QStringList listed = listSyncReports(folder / L"logs", QStringLiteral("p-1"));
    REQUIRE(listed.size() == 2);
    CHECK(listed[0] == QStringLiteral("p-1-20261127-221500.json"));
    CHECK(listed[1] == QStringLiteral("p-1-20261127-221320.json"));
    // Another pair's runs are not offered.
    CHECK(listSyncReports(folder / L"logs", QStringLiteral("p-2")).isEmpty());
    // A missing folder is simply no history, not an error.
    CHECK(listSyncReports(folder / L"nothing", QStringLiteral("p-1")).isEmpty());

    // A pair id that tries to climb out is flattened instead of choosing where the log lands.
    CHECK(syncReportFileName(QStringLiteral("../evil"), 1795817600) ==
          QStringLiteral("___evil-20261127-221320.json"));
}

TEST_CASE("pruning reports keeps the newest and never the one just written")
{
    QTemporaryDir logs;
    REQUIRE(logs.isValid());
    const std::filesystem::path folder(logs.path().toStdWString());
    const std::filesystem::path logFolder = folder / L"logs";

    SyncPair pair;
    pair.id = QStringLiteral("p-1");
    const SyncRunResult empty;
    QString problem;
    // Four runs, one minute apart, so the names sort the way the runs happened.
    for (int run = 0; run < 4; ++run) {
        const std::int64_t startedAt = 1795817600 + 60 * run;
        REQUIRE(saveSyncReport(logFolder, makeSyncReport(pair, startedAt, empty, startedAt + 10), &problem));
    }
    REQUIRE(listSyncReports(logFolder, QStringLiteral("p-1")).size() == 4);

    CHECK(pruneSyncReports(logFolder, QStringLiteral("p-1"), 2) == 2);
    const QStringList kept = listSyncReports(logFolder, QStringLiteral("p-1"));
    REQUIRE(kept.size() == 2);
    CHECK(kept[0] == QStringLiteral("p-1-20261127-221620.json"));
    CHECK(kept[1] == QStringLiteral("p-1-20261127-221520.json"));

    // Keeping more than there is removes nothing, and a second pass is not allowed to creep.
    CHECK(pruneSyncReports(logFolder, QStringLiteral("p-1"), 10) == 0);
    CHECK(pruneSyncReports(logFolder, QStringLiteral("p-1"), 2) == 0);
    // Another pair's reports are not touched by this pair's housekeeping.
    REQUIRE(saveSyncReport(logFolder, makeSyncReport(SyncPair{.id = QStringLiteral("p-2")}, 1795817600,
                                                     empty, 1795817610),
                           &problem));
    CHECK(pruneSyncReports(logFolder, QStringLiteral("p-1"), 1) == 1);
    CHECK(listSyncReports(logFolder, QStringLiteral("p-2")).size() == 1);
    // A missing log folder is nothing to do, not a failure.
    CHECK(pruneSyncReports(folder / L"nothing", QStringLiteral("p-1"), 1) == 0);
}

TEST_CASE("the phone's trash loses only the day folders outside the window")
{
    const QString trashRoot = QStringLiteral("/sdcard/DCIM/.gamescrcpy-sync/trash");
    QStringList listed;
    QStringList removed;
    QString removeProblem;
    QString seenFolder;
    int listings = 0;

    const SyncLister lister = [&](const QString& folder) {
        ++listings;
        seenFolder = folder;
        SyncListing listing;
        for (const QString& name : listed) {
            SyncEntry entry;
            entry.directory = true;
            listing.entries.push_back({name, entry});
        }
        // A file that happens to be named like a day is not a day folder.
        SyncEntry file;
        listing.entries.push_back({QStringLiteral("20251101"), file});
        return listing;
    };
    FakeTransport fake;
    fake.transport.removeRemote = [&](const QString& path) {
        removed << path;
        return removeProblem;
    };

    // 1764260000 is 2025-11-27 16:13:20 UTC, so three days cover 25, 26 and 27.
    listed = {QStringLiteral("20251124"), QStringLiteral("20251125"), QStringLiteral("20251127"),
              QStringLiteral("notes")};
    const SyncTrashSweep sweep = sweepRemoteSyncTrash(trashRoot, 3, 1764260000, lister, fake.transport);
    CHECK(sweep.ok());
    CHECK(sweep.removed == QStringList{QStringLiteral("20251124")});
    CHECK(removed == QStringList{trashRoot + QStringLiteral("/20251124")});
    CHECK(listings == 1);
    CHECK(seenFolder == trashRoot);

    // Nothing older is left, so the next run reads the trash but removes nothing.
    listed.removeAll(QStringLiteral("20251124"));
    removed.clear();
    const SyncTrashSweep again = sweepRemoteSyncTrash(trashRoot, 3, 1764260000, lister, fake.transport);
    CHECK(again.ok());
    CHECK(again.removed.isEmpty());
    CHECK(removed.isEmpty());
    CHECK(listings == 2);
}

TEST_CASE("a trash sweep says what it could not do and keeps going")
{
    const QString trashRoot = QStringLiteral("/sdcard/DCIM/.gamescrcpy-sync/trash");
    QStringList removed;
    QString listProblem;
    QString removeProblem;
    int listings = 0;

    const SyncLister lister = [&](const QString&) {
        ++listings;
        SyncListing listing;
        if (!listProblem.isEmpty()) {
            listing.problem = listProblem;
            return listing;
        }
        for (const QString& name : {QStringLiteral("20251120"), QStringLiteral("20251121"),
                                    QStringLiteral("20251122")}) {
            SyncEntry entry;
            entry.directory = true;
            listing.entries.push_back({name, entry});
        }
        return listing;
    };
    FakeTransport fake;
    fake.transport.removeRemote = [&](const QString& path) {
        removed << path;
        // The middle day refuses; the sweep must not stop there.
        return path.endsWith(QStringLiteral("20251121")) ? removeProblem : QString();
    };

    removeProblem = QStringLiteral("rm refused");
    const SyncTrashSweep sweep = sweepRemoteSyncTrash(trashRoot, 1, 1764260000, lister, fake.transport);
    CHECK_FALSE(sweep.ok());
    CHECK(sweep.problem.startsWith(QStringLiteral("20251121: ")));
    CHECK(sweep.removed == QStringList{QStringLiteral("20251120"), QStringLiteral("20251122")});
    CHECK(removed.size() == 3);

    // A window of zero means the user asked for the trash to stay: not even a listing is paid for.
    listings = 0;
    removed.clear();
    CHECK(sweepRemoteSyncTrash(trashRoot, 0, 1764260000, lister, fake.transport).ok());
    CHECK(listings == 0);
    CHECK(removed.isEmpty());

    // A listing that fails is reported rather than read as "nothing to do".
    listProblem = QStringLiteral("cannot list the trash");
    const SyncTrashSweep blind = sweepRemoteSyncTrash(trashRoot, 3, 1764260000, lister, fake.transport);
    CHECK_FALSE(blind.ok());
    CHECK(blind.problem == listProblem);
    CHECK(blind.removed.isEmpty());

    // An empty root cannot name anything, so nothing is asked of the phone.
    listProblem.clear();
    listings = 0;
    CHECK(sweepRemoteSyncTrash(QString(), 3, 1764260000, lister, fake.transport).ok());
    CHECK(listings == 0);
}

TEST_CASE("two phones copy through the staging folder and use each phone's own commands")
{
    QTemporaryDir anchor;
    QTemporaryDir staging;
    REQUIRE(anchor.isValid());
    REQUIRE(staging.isValid());

    SyncRunContext context;
    context.pair.id = QStringLiteral("p-phones");
    context.pair.name = QStringLiteral("Phones");
    context.pair.left = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("PHONE-A"),
                                     QStringLiteral("/sdcard/left")};
    context.pair.right = SyncEndpoint{SyncEndpointKind::Phone, QStringLiteral("PHONE-B"),
                                      QStringLiteral("/sdcard/right")};
    context.localRoot = std::filesystem::path(anchor.path().toStdWString());
    context.now = 1795817700;

    struct Calls {
        QStringList list;
        QStringList order;
        SyncTransport transport;

        explicit Calls(const QString& stagePath)
        {
            transport.push = [this](const QString& local, const QString& remote, std::stop_token) {
                list << QStringLiteral("push %1 %2").arg(local, remote);
                return QString();
            };
            transport.pull = [this](const QString& remote, const QString& local, std::stop_token) {
                list << QStringLiteral("pull %1 %2").arg(remote, local);
                return QString();
            };
            transport.shell = [this](const QString& command) {
                list << QStringLiteral("shell %1").arg(command);
                return QString();
            };
            transport.makeRemoteFolder = [this](const QString& folder) {
                list << QStringLiteral("mkdir %1").arg(folder);
                return QString();
            };
            transport.removeRemote = [this](const QString& path) {
                list << QStringLiteral("rm %1").arg(path);
                return QString();
            };
            transport.renameRemote = [this](const QString& from, const QString& to) {
                list << QStringLiteral("mv %1 %2").arg(from, to);
                return QString();
            };
            transport.pullLeft = [this](const QString& remote, const QString& local, std::stop_token) {
                list << QStringLiteral("lpull %1 %2").arg(remote, local);
                return QString();
            };
            transport.pushLeft = [this](const QString& local, const QString& remote, std::stop_token) {
                list << QStringLiteral("lpush %1 %2").arg(local, remote);
                return QString();
            };
            transport.shellLeft = [this](const QString& command) {
                list << QStringLiteral("lshell %1").arg(command);
                return QString();
            };
            transport.makeLeftFolder = [this](const QString& folder) {
                list << QStringLiteral("lmkdir %1").arg(folder);
                return QString();
            };
            transport.removeLeft = [this](const QString& path) {
                list << QStringLiteral("lrm %1").arg(path);
                return QString();
            };
            transport.renameLeft = [this](const QString& from, const QString& to) {
                list << QStringLiteral("lmv %1 %2").arg(from, to);
                return QString();
            };
            transport.stagingRoot = std::filesystem::path(stagePath.toStdWString());
        }
    };

    {
        Calls calls(staging.path());
        context.local[QStringLiteral("a.txt")] =
            SyncEntry{.size = 2, .mtime = 1795817600, .mode = 0644, .directory = false};
        const SyncRunResult result =
            executeSyncPlan(context,
                            {SyncStep{.rel = QStringLiteral("a.txt"),
                                      .action = SyncAction::Push,
                                      .reason = SyncReason::NewLocal}},
                            calls.transport);
        CHECK(result.ok());
        REQUIRE(result.items.size() == 1);
        CHECK(result.items[0].outcome == SyncOutcome::Done);
        CHECK(calls.list.size() == 4);
        CHECK(calls.list[0].startsWith(QStringLiteral("lpull /sdcard/left/a.txt ")));
        CHECK(calls.list[1].contains(QStringLiteral("stage-1")));
        CHECK(calls.list[1].endsWith(QStringLiteral(" /sdcard/right/a.txt")));
        CHECK(calls.list[2].startsWith(QStringLiteral("shell chmod 0644 ")));
        CHECK(calls.list[3].startsWith(QStringLiteral("shell TZ=UTC touch -t ")));
        // The staging file does not stay behind.
        CHECK(QDir(staging.path()).entryList(QDir::Files).isEmpty());
    }

    {
        Calls calls(staging.path());
        context.remote[QStringLiteral("b.txt")] =
            SyncEntry{.size = 2, .mtime = 1795817600, .mode = 0644, .directory = false};
        const SyncRunResult result =
            executeSyncPlan(context,
                            {SyncStep{.rel = QStringLiteral("b.txt"),
                                      .action = SyncAction::Pull,
                                      .reason = SyncReason::NewRemote}},
                            calls.transport);
        CHECK(result.ok());
        REQUIRE(result.items.size() == 1);
        CHECK(result.items[0].outcome == SyncOutcome::Done);
        CHECK(calls.list.size() == 4);
        CHECK(calls.list[0].startsWith(QStringLiteral("pull /sdcard/right/b.txt ")));
        CHECK(calls.list[1].contains(QStringLiteral("stage-1")));
        CHECK(calls.list[1].endsWith(QStringLiteral(" /sdcard/left/b.txt")));
        CHECK(calls.list[2].startsWith(QStringLiteral("lshell chmod 0644 ")));
        CHECK(calls.list[3].startsWith(QStringLiteral("lshell TZ=UTC touch -t ")));
    }

    {
        Calls calls(staging.path());
        context.local[QStringLiteral("gone.txt")] =
            SyncEntry{.size = 1, .mtime = 1, .mode = 0644, .directory = false};
        const SyncRunResult result =
            executeSyncPlan(context,
                            {SyncStep{.rel = QStringLiteral("gone.txt"),
                                      .action = SyncAction::QuarantineLocal,
                                      .reason = SyncReason::DeletedRemote}},
                            calls.transport);
        CHECK(result.ok());
        const QString trashPath =
            QStringLiteral("/sdcard/left/") + syncTrashPath(QStringLiteral("gone.txt"), context.now);
        bool moved = false;
        for (const QString& call : calls.list) {
            if (call == QStringLiteral("lmv /sdcard/left/gone.txt ") + trashPath) {
                moved = true;
            }
        }
        CHECK(moved);
    }

    {
        Calls calls(staging.path());
        context.local[QStringLiteral("dropped.txt")] =
            SyncEntry{.size = 1, .mtime = 1, .mode = 0644, .directory = false};
        const SyncRunResult result =
            executeSyncPlan(context,
                            {SyncStep{.rel = QStringLiteral("dropped.txt"),
                                      .action = SyncAction::DeleteLocal,
                                      .reason = SyncReason::DeletedRemote}},
                            calls.transport);
        CHECK(result.ok());
        CHECK(calls.list.contains(QStringLiteral("lrm /sdcard/left/dropped.txt")));
    }

    // A left phone whose functions are missing is refused before anything runs.
    {
        Calls calls(staging.path());
        calls.transport.pullLeft = {};
        const SyncRunResult result = executeSyncPlan(context, {}, calls.transport);
        CHECK_FALSE(result.ok());
        CHECK(result.problem == QStringLiteral("the left phone is not connected"));
    }
}
