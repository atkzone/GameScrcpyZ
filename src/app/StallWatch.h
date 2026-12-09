#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace gs::app {

// Names what the program is doing, so a stall can say where it happened instead of only that it
// did. One lives per blocking call and the innermost one wins; a thread's mark is only read by the
// watchdog, which is what keeps this free of locks.
class Activity
{
public:
    explicit Activity(std::string_view what) noexcept;
    ~Activity();
    Activity(const Activity&) = delete;
    Activity& operator=(const Activity&) = delete;

private:
    std::string_view m_what;
};

[[nodiscard]] std::string currentActivity();

// Watches the interface thread. That thread beats from a timer; a thread of its own writes a line
// naming the activity when the beats stop, and past `dumpAfter` writes a dump of every thread, so a
// window that never comes back can be looked at rather than guessed about.
class StallWatch
{
public:
    struct Timing {
        std::chrono::milliseconds report{1500};
        std::chrono::milliseconds dumpAfter{10000};
        std::chrono::milliseconds poll{200};
    };

    // `hangFolder` receives a dump when the window stops answering; `logPath` is written beside it
    // so the pair can be sent in one go. The interface thread is the one that builds this.
    explicit StallWatch(std::filesystem::path hangFolder, std::filesystem::path logPath, Timing timing = {});
    ~StallWatch();
    StallWatch(const StallWatch&) = delete;
    StallWatch& operator=(const StallWatch&) = delete;

    // Called by the interface thread's timer.
    void beat(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

    // Called by the watchdog thread, and by a test that would rather not wait: reports the gap when
    // it is long enough, once at its start and again every `report` while it lasts.
    void poll(std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

private:
    void run(const std::stop_token& stop);

    Timing m_timing;
    std::filesystem::path m_hangFolder;
    std::filesystem::path m_logPath;
    const std::thread::id m_interface = std::this_thread::get_id();
    std::atomic<std::int64_t> m_lastBeat{0};
    std::atomic<bool> m_dumped{false};
    std::int64_t m_reportedAt = 0;
    std::jthread m_thread;
};

}
