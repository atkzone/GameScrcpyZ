#pragma once

#include <gs/adb/AdbClient.h>

#include <QString>

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gs::app {

// Which transport serves a phone's files. Only adb exists today; Shizuku is the fallback named in the
// manual (P9). The choice is a pure function so it can be tested before the second transport exists.
enum class FileBackendKind : std::uint8_t { None, Adb, Shizuku };

struct FileBackendAvailability {
    bool adb = false;
    bool shizuku = false;

    friend bool operator==(const FileBackendAvailability&, const FileBackendAvailability&) = default;
};

// adb first: it needs nothing installed on the phone. Shizuku only when adb cannot see the device.
[[nodiscard]] FileBackendKind chooseFileBackend(const FileBackendAvailability& available) noexcept;
// For logs and the diagnostics page. Never translated, never shown to the user.
[[nodiscard]] QString fileBackendName(FileBackendKind kind);

// What one listing of a folder told us. Blocked is kept apart from Failed on purpose: only the first
// one is worth a specific explanation, and only it should be remembered.
enum class FolderAccess : std::uint8_t {
    Unknown, // never asked
    Allowed,
    Blocked, // the ROM refuses shell access to this folder
    Missing, // the folder is not there at all
    Failed,  // something else went wrong; the message says what
};

// Android/data and Android/obb are the folders scoped storage hides from apps but not from the shell.
// Subfolders count: a refusal two levels down tells the same story.
[[nodiscard]] bool isProtectedFolder(const QString& folder);
// Reads the phone's own message, so a ROM that words it differently still lands on Blocked.
[[nodiscard]] FolderAccess classifyListing(const QString& folder, bool listed, const QString& message);
// A write refused inside Android/data or Android/obb says the same thing a refused listing does:
// this ROM will not let the shell touch that folder. Only protected folders qualify -- a permission
// error somewhere else is not evidence that scoped storage is in the way, and the sentence shown for
// it would be wrong. Never translated: the caller writes its own words.
[[nodiscard]] bool closedAfterWrite(const QString& folder, const QString& message);

// Remembers what each phone said about each protected folder, for as long as this program runs. A
// blocked folder is worth a warning before the list comes back, not after the second round trip.
class FileAccessMemo
{
public:
    [[nodiscard]] FolderAccess get(const QString& serial, const QString& folder) const;
    void put(const QString& serial, const QString& folder, FolderAccess access);
    [[nodiscard]] int size() const noexcept { return static_cast<int>(m_seen.size()); }
    void clear() noexcept { m_seen.clear(); }

private:
    std::map<std::pair<QString, QString>, FolderAccess> m_seen;
};

// Every remote file operation the files page performs, in one place. Behaviour is unchanged: each
// call forwards to AdbClient, which is why this can be dropped in without touching the page.
class AdbFileBackend
{
public:
    explicit AdbFileBackend(adb::AdbClient adb) noexcept : m_adb(adb) {}

    [[nodiscard]] static QString name() { return fileBackendName(FileBackendKind::Adb); }

    // Signatures mirror AdbClient so this stays a pure forward and nothing changes behaviour.
    [[nodiscard]] adb::AdbResult<std::vector<adb::RemoteEntry>> list(std::string_view serial,
                                                                   std::string_view dir) const;
    [[nodiscard]] adb::AdbResult<void> remove(std::string_view serial, std::span<const std::string> paths) const;
    [[nodiscard]] adb::AdbResult<void> rename(std::string_view serial, std::string_view from,
                                              std::string_view to) const;
    [[nodiscard]] adb::AdbResult<void> mkdirs(std::string_view serial, std::span<const std::string> dirs) const;
    [[nodiscard]] adb::AdbResult<void> copy(std::string_view serial, std::span<const std::string> sources,
                                            std::span<const std::string> targets) const;
    [[nodiscard]] adb::AdbResult<void> move(std::string_view serial, std::span<const std::string> sources,
                                            std::span<const std::string> targets) const;

private:
    const adb::AdbClient m_adb;
};

}
