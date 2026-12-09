#include "StallWatch.h"

#include "gs/base/Log.h"
#include "gs/platform/CrashHandler.h"

#include <format>
#include <mutex>
#include <utility>

namespace gs::app {

namespace {

constexpr std::string_view kLog = "ui";

// One slot per process: the innermost mark of the thread that most recently made one. The watchdog
// reads it only when that thread is the interface thread, so a busy worker cannot be mistaken for a
// frozen window.
std::mutex g_markMutex;
std::string g_mark;
std::thread::id g_markThread;

thread_local std::vector<std::string_view> t_marks;

void publish()
{
    const std::lock_guard lock(g_markMutex);
    g_markThread = std::this_thread::get_id();
    g_mark.assign(t_marks.empty() ? std::string_view() : t_marks.back());
}

[[nodiscard]] std::string markOf(std::thread::id thread)
{
    const std::lock_guard lock(g_markMutex);
    return g_markThread == thread ? g_mark : std::string();
}

}  // namespace

Activity::Activity(std::string_view what) noexcept : m_what(what)
{
    t_marks.push_back(m_what);
    publish();
}

Activity::~Activity()
{
    if (!t_marks.empty()) {
        if (t_marks.back() == m_what) {
            t_marks.pop_back();
        }
    }
    publish();
}

std::string currentActivity()
{
    return t_marks.empty() ? std::string() : std::string(t_marks.back());
}

StallWatch::StallWatch(std::filesystem::path hangFolder, std::filesystem::path logPath, Timing timing)
    : m_timing(timing), m_hangFolder(std::move(hangFolder)), m_logPath(std::move(logPath))
{
    // A poll interval of zero means nobody beats in real time here: a test drives `poll` itself.
    if (m_timing.poll > std::chrono::milliseconds::zero()) {
        m_thread = std::jthread([this](const std::stop_token& stop) { run(stop); });
    }
}

StallWatch::~StallWatch()
{
    m_thread.request_stop();
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

void StallWatch::beat(std::chrono::steady_clock::time_point now)
{
    m_lastBeat.store(now.time_since_epoch().count(), std::memory_order_relaxed);
}

void StallWatch::poll(std::chrono::steady_clock::time_point now)
{
    const std::int64_t last = m_lastBeat.load(std::memory_order_relaxed);
    if (last == 0) {
        return;
    }
    const auto gap = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::duration(now.time_since_epoch().count() - last));
    if (gap < m_timing.report) {
        m_reportedAt = 0;
        return;
    }
    if (m_reportedAt != 0 && gap.count() - m_reportedAt < m_timing.report.count()) {
        return;
    }
    m_reportedAt = gap.count();
    const std::string activity = markOf(m_interface);
    log::warning(kLog, "the window has not drawn for {} ms{}", gap.count(),
                 activity.empty() ? std::string() : std::format(" while {}", activity));
    if (gap >= m_timing.dumpAfter && !m_dumped.exchange(true)) {
        log::warning(kLog, "writing a dump of every thread to {}", m_hangFolder.string());
        if (!platform::writeHangDump(m_hangFolder, m_logPath, activity)) {
            log::warning(kLog, "the dump could not be written; the log above names what was running");
        }
    }
}

void StallWatch::run(const std::stop_token& stop)
{
    while (!stop.stop_requested()) {
        std::this_thread::sleep_for(m_timing.poll);  // source-rule-allow R9: 看门狗按固定间隔采样心跳，不是在等某个事件
        if (stop.stop_requested()) {
            break;
        }
        poll();
    }
}

}
