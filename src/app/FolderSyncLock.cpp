#include "FolderSyncLock.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <mutex>
#include <set>
#include <utility>

namespace gs::app {

namespace {

constexpr auto kLockFormat = "gamescrcpy.folder-sync.lock";
constexpr qint64 kMostLockBytes = 4096;

std::mutex& runningMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::set<QString>& runningPairs()
{
    static std::set<QString> pairs;
    return pairs;
}

QString asQString(const std::filesystem::path& path)
{
    return QString::fromStdWString(path.wstring());
}

}

QString syncLockFileName()
{
    return QStringLiteral(".gamescrcpy-sync.lock");
}

std::filesystem::path syncLockFile(const std::filesystem::path& localRoot)
{
    return localRoot / syncLockFileName().toStdWString();
}

QByteArray writeSyncLockRecord(const SyncLockRecord& record)
{
    QJsonObject out;
    out.insert(QStringLiteral("format"), QLatin1String(kLockFormat));
    out.insert(QStringLiteral("pairId"), record.pairId);
    out.insert(QStringLiteral("pid"), static_cast<double>(record.pid));
    out.insert(QStringLiteral("startedAt"), static_cast<double>(record.startedAt));
    return QJsonDocument(out).toJson(QJsonDocument::Compact);
}

std::optional<SyncLockRecord> parseSyncLockRecord(const QByteArray& text)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return std::nullopt;
    }
    const QJsonObject stored = document.object();
    if (stored.value(QStringLiteral("format")).toString() != QLatin1String(kLockFormat)) {
        return std::nullopt;
    }
    SyncLockRecord record;
    record.pairId = stored.value(QStringLiteral("pairId")).toString();
    record.pid = static_cast<std::int64_t>(stored.value(QStringLiteral("pid")).toDouble(0));
    record.startedAt = static_cast<std::int64_t>(stored.value(QStringLiteral("startedAt")).toDouble(0));
    return record;
}

SyncLockState inspectSyncLock(const std::filesystem::path& localRoot, std::int64_t now,
                              SyncLockRecord* record)
{
    QFile handle(asQString(syncLockFile(localRoot)));
    if (!handle.exists()) {
        return SyncLockState::Free;
    }
    if (!handle.open(QIODevice::ReadOnly)) {
        return SyncLockState::Stale;
    }
    const QByteArray text = handle.read(kMostLockBytes);
    handle.close();
    const std::optional<SyncLockRecord> parsed = parseSyncLockRecord(text);
    if (!parsed) {
        return SyncLockState::Stale;
    }
    if (record != nullptr) {
        *record = *parsed;
    }
    // A clock that went backwards makes a live lock look like it comes from the future; holding the
    // folder then is the safe reading.
    if (parsed->startedAt > now) {
        return SyncLockState::Held;
    }
    return now - parsed->startedAt >= kStaleSyncLockSeconds ? SyncLockState::Stale : SyncLockState::Held;
}

bool takeSyncLock(const std::filesystem::path& localRoot, const SyncLockRecord& record)
{
    QSaveFile out(asQString(syncLockFile(localRoot)));
    if (!out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray text = writeSyncLockRecord(record);
    if (out.write(text) != text.size() || !out.commit()) {
        return false;
    }
    return true;
}

void dropSyncLock(const std::filesystem::path& localRoot)
{
    QFile::remove(asQString(syncLockFile(localRoot)));
}

SyncRunGuard::SyncRunGuard(QString pairId) : m_pairId(std::move(pairId))
{
    const std::lock_guard<std::mutex> lock(runningMutex());
    m_acquired = runningPairs().insert(m_pairId).second;
}

SyncRunGuard::~SyncRunGuard()
{
    if (!m_acquired) {
        return;
    }
    const std::lock_guard<std::mutex> lock(runningMutex());
    runningPairs().erase(m_pairId);
}

}
