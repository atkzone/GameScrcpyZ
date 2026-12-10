#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace gs::app {

// What the log and the crash note cannot say on their own: whether the last run closed by itself.
// The file is written when the program starts and marked when it quits; a run that crashed or was
// killed leaves it saying "running", and the next run says so in the log and points at the reports.
class RunRecord
{
public:
    explicit RunRecord(std::filesystem::path file);

    // The "started" line of a run that never marked itself as finished, when there was one.
    [[nodiscard]] const std::optional<std::string>& previousUnclean() const noexcept { return m_unclean; }

    // Called when the program is about to quit on its own. Does nothing twice.
    void close();

private:
    void write(std::string_view text) const;

    const std::filesystem::path m_file;
    std::optional<std::string> m_unclean;
    bool m_closed = false;
};

}
