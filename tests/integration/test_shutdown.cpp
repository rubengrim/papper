// Integration tests for process exit. These run a helper program as a
// subprocess, since the backend can only shut down once per process

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <sys/wait.h>

#include "helpers/test_helpers.h"

using namespace papper_test;

namespace
{

// Runs the helper with the given arguments and returns its exit code
int run_helper(const std::string& args)
{
    const std::string command
        = std::string{ "'" } + PAPPER_SHUTDOWN_HELPER_PATH + "' " + args;
    const int status = std::system(command.c_str());
    REQUIRE(status != -1);
    REQUIRE(WIFEXITED(status));
    return WEXITSTATUS(status);
}

std::string quote(const std::filesystem::path& path)
{
    return "'" + path.string() + "'";
}

} // namespace

TEST_SUITE("Shutdown")
{

TEST_CASE("all events are written when the process exits")
{
    TempDir dir;
    const auto log = dir.file("drain.log");

    const int n_threads = 4;
    const int n_messages = 5000;
    REQUIRE(run_helper("drain " + quote(log) + " "
                       + std::to_string(n_threads) + " "
                       + std::to_string(n_messages))
            == 0);

    auto lines = read_lines(log);
    REQUIRE(lines.size() == n_threads * n_messages + 1);
    // Order is only guaranteed per thread, so the main thread's last event
    // can be anywhere
    const auto main_done = std::find(lines.begin(), lines.end(), "main done");
    REQUIRE(main_done != lines.end());
    lines.erase(main_done);

    std::map<int, int> next_seq;
    for (const std::string& line : lines)
    {
        int t = -1, i = -1;
        REQUIRE(std::sscanf(line.c_str(), "%d %d", &t, &i) == 2);
        REQUIRE(i == next_seq[t]);
        next_seq[t]++;
    }
    CHECK(next_seq.size() == n_threads);
}

TEST_CASE("a single event logged right before exit is written")
{
    TempDir dir;
    const auto log = dir.file("single.log");

    REQUIRE(run_helper("drain " + quote(log) + " 0 0") == 0);
    CHECK(read_lines(log) == std::vector<std::string>{ "main done" });
}

// Most reliable with --sanitize address, since using a destroyed buffer doesn't
// necessarily crash or produce the wrong output
TEST_CASE("tags and named fields are written when the process exits")
{
    TempDir dir;
    const auto log = dir.file("fields.log");

    const int n_messages = 20000;
    REQUIRE(run_helper("drain_fields " + quote(log) + " "
                       + std::to_string(n_messages))
            == 0);

    const auto lines = read_lines(log);
    REQUIRE(lines.size() == n_messages);

    const std::string suffix = " #a_tag_with_a_really_long_name \"text\": \""
                               + std::string(200, 'x') + "\"";
    for (int i = 0; i < n_messages; i++)
    {
        REQUIRE(lines[i] == std::to_string(i) + suffix);
    }
}

TEST_CASE("using papper after the backend has shut down neither blocks nor "
          "crashes")
{
    TempDir dir;
    const auto log = dir.file("after.log");
    const auto result = dir.file("result.txt");

    REQUIRE(run_helper("after_shutdown " + quote(log) + " " + quote(result))
            == 0);

    CHECK(read_lines(log) == std::vector<std::string>{ "before exit" });
    CHECK(read_lines(result)
          == std::vector<std::string>{ "main_log_returned",
                                       "thread_blocking_log_returned",
                                       "thread_set_name_returned",
                                       "thread_callback_result=NotProcessed",
                                       "done" });
}

} // TEST_SUITE("Shutdown")
