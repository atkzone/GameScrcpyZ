#include "StallWatch.h"

#include "gs/base/Log.h"

#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

using namespace std::chrono_literals;
using gs::app::Activity;
using gs::app::currentActivity;
using gs::app::StallWatch;

namespace {

struct Entry {
    gs::log::Level level = gs::log::Level::Info;
    std::string category;
    std::string message;
};

class RecordingSink final : public gs::log::Sink
{
public:
    void write(const gs::log::Record& record) noexcept override
    {
        const std::scoped_lock lock{m_mutex};
        m_entries.push_back(Entry{record.level, std::string(record.category), std::string(record.message)});
    }

    [[nodiscard]] std::vector<Entry> entries() const
    {
        const std::scoped_lock lock{m_mutex};
        return m_entries;
    }

private:
    mutable std::mutex m_mutex;
    std::vector<Entry> m_entries;
};

class ScopedSink
{
public:
    explicit ScopedSink(gs::log::Sink& sink)
    {
        gs::log::setSink(&sink);
        gs::log::setMinimumLevel(gs::log::Level::Debug);
    }

    ~ScopedSink()
    {
        gs::log::setSink(nullptr);
        gs::log::setMinimumLevel(gs::log::Level::Info);
    }

    ScopedSink(const ScopedSink&) = delete;
    ScopedSink& operator=(const ScopedSink&) = delete;
};

std::filesystem::path scratchFolder()
{
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / ("gs-stall-" + std::to_string(ticks));
}

// Only poll() is exercised: the thread that would call it waits on the clock, and a dump would take
// a second. The rules stay the same either way, and so does the code that applies them.
StallWatch::Timing byHand()
{
    return {.report = 1500ms, .dumpAfter = 60min, .poll = 0ms};
}

}

TEST_CASE("stall watch: an activity names what a slow call is doing, and nesting restores the outer one")
{
    CHECK(currentActivity().empty());
    {
        const Activity outer("drop: make folders");
        CHECK(currentActivity() == "drop: make folders");
        {
            const Activity inner("push: apk");
            CHECK(currentActivity() == "push: apk");
        }
        CHECK(currentActivity() == "drop: make folders");
    }
    CHECK(currentActivity().empty());
}

TEST_CASE("stall watch: a window that stops beating is reported, then again only after the interval")
{
    RecordingSink sink;
    const ScopedSink scoped(sink);
    const std::filesystem::path folder = scratchFolder();
    StallWatch watch(folder, folder / "gamescrcpy.log", byHand());
    const auto start = std::chrono::steady_clock::now();
    watch.beat(start);

    const auto logged = [&sink] { return sink.entries().size(); };

    watch.poll(start + 1400ms);
    CHECK(logged() == 0);

    watch.poll(start + 1600ms);
    REQUIRE(logged() == 1);
    CHECK(sink.entries().back().level == gs::log::Level::Warning);
    CHECK(sink.entries().back().category == "ui");
    CHECK(sink.entries().back().message.find("1600 ms") != std::string::npos);
    CHECK(sink.entries().back().message.find("nothing was marked") == std::string::npos);

    // Still inside the same gap and inside the interval: one line is enough.
    watch.poll(start + 2000ms);
    CHECK(logged() == 1);

    watch.poll(start + 3200ms);
    CHECK(logged() == 2);

    // Drawing again clears the report, so the next stall starts a new one at once.
    watch.beat(start + 3300ms);
    watch.poll(start + 3400ms);
    CHECK(logged() == 2);
    watch.poll(start + 5000ms);
    CHECK(logged() == 3);
}

TEST_CASE("stall watch: the line names the marked activity of the window, not of a worker")
{
    RecordingSink sink;
    const ScopedSink scoped(sink);
    const std::filesystem::path folder = scratchFolder();
    StallWatch watch(folder, folder / "gamescrcpy.log", byHand());
    const auto start = std::chrono::steady_clock::now();
    watch.beat(start);

    {
        const Activity doing("drop on the mirror: making the folder");
        watch.poll(start + 2000ms);
    }
    REQUIRE(sink.entries().size() == 1);
    CHECK(sink.entries().back().message.find("while drop on the mirror: making the folder") != std::string::npos);

    // A mark that has been left with the scope is not repeated on the next line.
    watch.poll(start + 4000ms);
    REQUIRE(sink.entries().size() == 2);
    CHECK(sink.entries().back().message.find("while ") == std::string::npos);
}
