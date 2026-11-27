#include "FolderSyncLock.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <doctest/doctest.h>

#include <filesystem>

namespace {

using namespace gs::app;

void writeRaw(const QString& path, const QByteArray& text)
{
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(text);
}

}

TEST_CASE("one pair runs once at a time inside this process")
{
    {
        const SyncRunGuard first(QStringLiteral("p-1"));
        CHECK(first.acquired());

        const SyncRunGuard second(QStringLiteral("p-1"));
        CHECK_FALSE(second.acquired());

        // Another pair is a different question.
        const SyncRunGuard other(QStringLiteral("p-2"));
        CHECK(other.acquired());
    }
    // Letting go of the first run makes the pair available again.
    const SyncRunGuard again(QStringLiteral("p-1"));
    CHECK(again.acquired());
}

TEST_CASE("the marker in the folder says who is running and when")
{
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path root(folder.path().toStdWString());

    CHECK(syncLockFileName() == QStringLiteral(".gamescrcpy-sync.lock"));
    CHECK(syncLockFile(root) == root / L".gamescrcpy-sync.lock");
    CHECK(inspectSyncLock(root, 1000) == SyncLockState::Free);

    const SyncLockRecord record{.pairId = QStringLiteral("p-1"), .pid = 4242, .startedAt = 1000};
    REQUIRE(takeSyncLock(root, record));
    CHECK(QFile::exists(folder.filePath(QStringLiteral(".gamescrcpy-sync.lock"))));

    SyncLockRecord read;
    CHECK(inspectSyncLock(root, 1000, &read) == SyncLockState::Held);
    CHECK(read == record);
    CHECK(inspectSyncLock(root, 1000 + 60) == SyncLockState::Held);

    // A day later the run that wrote it is presumed dead.
    CHECK(inspectSyncLock(root, 1000 + kStaleSyncLockSeconds) == SyncLockState::Stale);
    CHECK(inspectSyncLock(root, 1000 + kStaleSyncLockSeconds - 1) == SyncLockState::Held);

    dropSyncLock(root);
    CHECK(inspectSyncLock(root, 1000) == SyncLockState::Free);
}

TEST_CASE("the marker survives a write and read, and a damaged one does not block forever")
{
    const SyncLockRecord record{.pairId = QStringLiteral("p-9"), .pid = 7, .startedAt = 1764260000};
    const QByteArray text = writeSyncLockRecord(record);
    const std::optional<SyncLockRecord> back = parseSyncLockRecord(text);
    REQUIRE(back.has_value());
    CHECK(*back == record);

    CHECK_FALSE(parseSyncLockRecord(QByteArrayLiteral("not json")).has_value());
    CHECK_FALSE(parseSyncLockRecord(QByteArrayLiteral("[]")).has_value());
    CHECK_FALSE(parseSyncLockRecord(R"({"format":"something.else","pairId":"p"})").has_value());

    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path root(folder.path().toStdWString());
    writeRaw(folder.filePath(QStringLiteral(".gamescrcpy-sync.lock")), QByteArrayLiteral("half a line"));
    CHECK(inspectSyncLock(root, 1000) == SyncLockState::Stale);
}

TEST_CASE("a marker dated in the future is left alone")
{
    // A clock that went backwards must not turn a live run into a stale marker.
    QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const std::filesystem::path root(folder.path().toStdWString());
    const SyncLockRecord record{.pairId = QStringLiteral("p"), .pid = 1, .startedAt = 5000};
    REQUIRE(takeSyncLock(root, record));
    CHECK(inspectSyncLock(root, 1000) == SyncLockState::Held);
    CHECK(inspectSyncLock(root, 5000) == SyncLockState::Held);
}
