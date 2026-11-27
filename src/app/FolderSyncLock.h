#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <filesystem>
#include <optional>

namespace gs::app {

// A marker left by a run that died is only taken over after a day: long enough that a slow first sync
// is not stepped on, short enough that a crash does not block the folder forever.
inline constexpr std::int64_t kStaleSyncLockSeconds = 24 * 60 * 60;

struct SyncLockRecord {
    QString pairId;
    std::int64_t pid = 0;
    std::int64_t startedAt = 0;

    friend bool operator==(const SyncLockRecord&, const SyncLockRecord&) = default;
};

[[nodiscard]] QString syncLockFileName();
// Inside the pair's local folder, so the marker travels with the folder it protects.
[[nodiscard]] std::filesystem::path syncLockFile(const std::filesystem::path& localRoot);
[[nodiscard]] QByteArray writeSyncLockRecord(const SyncLockRecord& record);
[[nodiscard]] std::optional<SyncLockRecord> parseSyncLockRecord(const QByteArray& text);

enum class SyncLockState : std::uint8_t { Free, Held, Stale };

// Reads the marker of a pair's folder. A marker that cannot be read counts as Stale on purpose: one
// corrupt byte must not block the folder for good, and the user is asked before taking over anyway.
[[nodiscard]] SyncLockState inspectSyncLock(const std::filesystem::path& localRoot, std::int64_t now,
                                            SyncLockRecord* record = nullptr);
[[nodiscard]] bool takeSyncLock(const std::filesystem::path& localRoot, const SyncLockRecord& record);
void dropSyncLock(const std::filesystem::path& localRoot);

// One run per pair inside this process. The marker covers another session; this covers a double click,
// which the marker alone would happily let through.
class SyncRunGuard
{
public:
    explicit SyncRunGuard(QString pairId);
    ~SyncRunGuard();
    SyncRunGuard(const SyncRunGuard&) = delete;
    SyncRunGuard& operator=(const SyncRunGuard&) = delete;

    [[nodiscard]] bool acquired() const noexcept { return m_acquired; }

private:
    QString m_pairId;
    bool m_acquired = false;
};

}
