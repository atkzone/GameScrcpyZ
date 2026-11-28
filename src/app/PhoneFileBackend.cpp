#include "PhoneFileBackend.h"

namespace gs::app {

namespace {

QString tidy(const QString& path)
{
    QString clean = path.trimmed();
    while (clean.size() > 1 && clean.endsWith(u'/')) {
        clean.chop(1);
    }
    return clean;
}

}

FileBackendKind chooseFileBackend(const FileBackendAvailability& available) noexcept
{
    if (available.adb) {
        return FileBackendKind::Adb;
    }
    if (available.shizuku) {
        return FileBackendKind::Shizuku;
    }
    return FileBackendKind::None;
}

QString fileBackendName(FileBackendKind kind)
{
    switch (kind) {
    case FileBackendKind::Adb:
        return QStringLiteral("adb");
    case FileBackendKind::Shizuku:
        return QStringLiteral("shizuku");
    case FileBackendKind::None:
        break;
    }
    return QStringLiteral("none");
}

bool isProtectedFolder(const QString& folder)
{
    const QString clean = tidy(folder);
    for (const QString& root : {QStringLiteral("/sdcard/Android/data"), QStringLiteral("/sdcard/Android/obb")}) {
        if (clean == root || clean.startsWith(root + u'/')) {
            return true;
        }
    }
    return false;
}

FolderAccess classifyListing(const QString& folder, bool listed, const QString& message)
{
    if (listed) {
        return tidy(folder).isEmpty() ? FolderAccess::Failed : FolderAccess::Allowed;
    }
    // The phone sends its own reason string; match the wording every ROM we know uses rather than
    // trusting an error code that adbd does not send for a sync listing.
    const QString reason = message.toLower();
    if (reason.contains(QStringLiteral("permission denied")) || reason.contains(QStringLiteral("eacces")) ||
        reason.contains(QStringLiteral("operation not permitted"))) {
        return FolderAccess::Blocked;
    }
    if (reason.contains(QStringLiteral("no such file")) || reason.contains(QStringLiteral("not a directory")) ||
        reason.contains(QStringLiteral("enoent"))) {
        return FolderAccess::Missing;
    }
    return FolderAccess::Failed;
}

bool closedAfterWrite(const QString& folder, const QString& message)
{
    return isProtectedFolder(folder) && classifyListing(folder, false, message) == FolderAccess::Blocked;
}

FolderAccess FileAccessMemo::get(const QString& serial, const QString& folder) const
{
    const QString clean = tidy(folder);
    if (serial.isEmpty() || !isProtectedFolder(clean)) {
        return FolderAccess::Unknown;
    }
    const auto found = m_seen.find({serial, clean});
    return found == m_seen.end() ? FolderAccess::Unknown : found->second;
}

void FileAccessMemo::put(const QString& serial, const QString& folder, FolderAccess access)
{
    const QString clean = tidy(folder);
    if (serial.isEmpty() || !isProtectedFolder(clean) || access == FolderAccess::Unknown) {
        return;
    }
    m_seen.insert_or_assign({serial, clean}, access);
}

adb::AdbResult<std::vector<adb::RemoteEntry>> AdbFileBackend::list(std::string_view serial,
                                                                  std::string_view dir) const
{
    return m_adb.list(serial, dir);
}

adb::AdbResult<void> AdbFileBackend::remove(std::string_view serial, std::span<const std::string> paths) const
{
    return m_adb.removePaths(serial, paths);
}

adb::AdbResult<void> AdbFileBackend::rename(std::string_view serial, std::string_view from,
                                            std::string_view to) const
{
    return m_adb.renamePath(serial, from, to);
}

adb::AdbResult<void> AdbFileBackend::copy(std::string_view serial, std::span<const std::string> sources,
                                           std::span<const std::string> targets) const
{
    return m_adb.copyPaths(serial, sources, targets);
}

adb::AdbResult<void> AdbFileBackend::move(std::string_view serial, std::span<const std::string> sources,
                                          std::span<const std::string> targets) const
{
    return m_adb.movePaths(serial, sources, targets);
}

adb::AdbResult<void> AdbFileBackend::mkdirs(std::string_view serial, std::span<const std::string> dirs) const
{
    return m_adb.makeFolders(serial, dirs);
}

}
