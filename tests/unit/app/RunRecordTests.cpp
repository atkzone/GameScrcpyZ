#include "RunRecord.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <fstream>
#include <string>

#include <doctest/doctest.h>

using namespace gs::app;

namespace {

struct Case {
    QTemporaryDir folder;
    std::filesystem::path file() const
    {
        return std::filesystem::path(folder.path().toStdWString()) / L"run.log";
    }
};

std::string read(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write(const std::filesystem::path& file, std::string_view text)
{
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
}

}

TEST_CASE("a first run has nothing to report and leaves a note that says it started")
{
    Case a;
    RunRecord record(a.file());
    CHECK_FALSE(record.previousUnclean().has_value());
    const std::string note = read(a.file());
    CHECK(note.find("started ") == 0);
    CHECK(note.find("version ") != std::string::npos);
    CHECK(note.find("ended cleanly") == std::string::npos);
}

TEST_CASE("a run that closed says so, and the next run has nothing to report")
{
    Case a;
    {
        RunRecord record(a.file());
        record.close();
    }
    CHECK(read(a.file()).find("ended cleanly") != std::string::npos);
    {
        RunRecord next(a.file());
        CHECK_FALSE(next.previousUnclean().has_value());
    }
}

TEST_CASE("a run that never closed is reported by the next one")
{
    Case a;
    write(a.file(), "started 2026-12-10 20:09:46\nversion 2.2.0.Modify26121003\n");
    RunRecord record(a.file());
    REQUIRE(record.previousUnclean().has_value());
    CHECK(*record.previousUnclean() == "started 2026-12-10 20:09:46");
    // The note for this run replaces it, so the same crash is not reported twice.
    CHECK(read(a.file()).find("2026-12-10 20:09:46") == std::string::npos);
}

TEST_CASE("closing twice writes the mark once and a foreign note is not called a crash")
{
    Case a;
    {
        RunRecord record(a.file());
        record.close();
        record.close();
        const std::string note = read(a.file());
        CHECK(note.find("ended cleanly") == note.rfind("ended cleanly"));
    }
    write(a.file(), "something else entirely\n");
    RunRecord record(a.file());
    CHECK_FALSE(record.previousUnclean().has_value());
}
