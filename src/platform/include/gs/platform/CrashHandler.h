#pragma once

#include <cstddef>
#include <filesystem>
#include <string_view>

namespace gs::platform {

inline constexpr std::string_view kCrashFolderPrefix = "crash-";
inline constexpr std::size_t kCrashFolderLength = 25;

[[nodiscard]] bool installCrashHandler(const std::filesystem::path& directory, const std::filesystem::path& log);

// Writes a dump of every thread of this process while it still runs, for a window that stopped
// answering, beside a short note naming the activity that was marked when it stopped. The dump
// alone tells nothing to a person; the note is what makes it sendable.
[[nodiscard]] bool writeHangDump(const std::filesystem::path& directory, const std::filesystem::path& log,
                                 std::string_view activity);

[[noreturn]] void crashOnPurpose() noexcept;

}
