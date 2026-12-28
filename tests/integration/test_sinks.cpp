// Integration tests for sink creation, activation and the built in sinks

#include <doctest/doctest.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

#include "helpers/test_helpers.h"
#include "papper/console_sink.h"
#include "papper/file_sink.h"
#include "papper/json_formatter.h"
#include "papper/papper.h"

using namespace papper_test;
using papper::LogLevel;

namespace
{

// Sink that always reports an invalid state
class InvalidSink final : public papper::Sink
{
  public:
    void write(const papper::LogEventData&) override {}
    void flush() override {}

    bool is_valid(std::string& reason) const override
    {
        reason = "invalid on purpose";
        return false;
    }
};

// Sink with constructor arguments
class PrefixSink final : public papper::Sink
{
  public:
    PrefixSink(std::string prefix, int repeat)
        : prefix{ std::move(prefix) }, repeat{ repeat }
    {
    }

    void write(const papper::LogEventData& event) override
    {
        std::lock_guard lock{ mutex };
        for (int i = 0; i < repeat; i++)
        {
            lines.push_back(prefix + std::string{ event.message });
        }
    }

    void flush() override {}

    std::vector<std::string> get_lines()
    {
        std::lock_guard lock{ mutex };
        return lines;
    }

    const std::string prefix;
    const int repeat;

  private:
    std::mutex mutex;
    std::vector<std::string> lines;
};

// Sink that records the content of a file every time it receives an event.
// Used to observe what another sink has written to that file at that point
class FileProbeSink final : public papper::Sink
{
  public:
    explicit FileProbeSink(std::filesystem::path path)
        : path{ std::move(path) }
    {
    }

    void write(const papper::LogEventData&) override
    {
        std::lock_guard lock{ mutex };
        seen.push_back(read_file(path));
    }

    void flush() override {}

    std::vector<std::string> get_seen()
    {
        std::lock_guard lock{ mutex };
        return seen;
    }

  private:
    const std::filesystem::path path;
    std::mutex mutex;
    std::vector<std::string> seen;
};

// Sink that records which thread destroys it
class DestructionProbeSink final : public papper::Sink
{
  public:
    explicit DestructionProbeSink(std::thread::id* destroyed_by)
        : destroyed_by{ destroyed_by }
    {
    }

    ~DestructionProbeSink()
    {
        *destroyed_by = std::this_thread::get_id();
    }

    void write(const papper::LogEventData&) override {}
    void flush() override {}

  private:
    std::thread::id* const destroyed_by;
};

} // namespace

TEST_SUITE("Sinks")
{

    TEST_CASE("the default sink is a console sink that is active at startup")
    {
        // Must be the first test in this executable, before any other test has
        // changed the active sinks. Starts the backend
        sync_backend();

        auto default_sink = papper::get_default_sink();
        REQUIRE(default_sink != nullptr);
        CHECK(default_sink->get_id() == 0);
        CHECK(papper::get_default_sink() == default_sink);
        CHECK(papper::get_or_create_sink<papper::ConsoleSink>(
                  "papper_default_sink")
              == default_sink);
    }

    TEST_CASE("get_or_create_sink")
    {
        const std::string name = unique_name("get_or_create");

        auto a = papper::get_or_create_sink<TestSink>(name);
        REQUIRE(a != nullptr);

        SUBCASE("same name and type returns the existing sink")
        {
            auto again = papper::get_or_create_sink<TestSink>(name);
            CHECK(again == a);
            CHECK(again->get_id() == a->get_id());
        }

        SUBCASE("a different name creates a new sink with the next id")
        {
            auto b = papper::get_or_create_sink<TestSink>(unique_name());
            REQUIRE(b != nullptr);
            CHECK(b != a);
            CHECK(b->get_id() == a->get_id() + 1);
        }

        SUBCASE("same name with a different type fails")
        {
            DiagnosticCapture diagnostics;
            auto other = papper::get_or_create_sink<InvalidSink>(name);
            CHECK(other == nullptr);
            CHECK(diagnostics.count(
                      papper::diagnostics::DiagnosticLevel::Warning)
                  == 1);
            CHECK(diagnostics.contains(name));
        }
    }

    TEST_CASE("construction arguments are forwarded to the sink")
    {
        auto sink
            = papper::get_or_create_sink<PrefixSink>(unique_name(), "> ", 2);
        REQUIRE(sink != nullptr);
        CHECK(sink->prefix == "> ");
        CHECK(sink->repeat == 2);

        papper::set_sinks(sink);
        PAPPER_INFO("msg");
        sync_backend();

        const auto lines = sink->get_lines();
        REQUIRE(lines.size() == 2);
        CHECK(lines[0] == "> msg");
        CHECK(lines[1] == "> msg");
    }

    TEST_CASE("a sink that reports an invalid state is rejected")
    {
        DiagnosticCapture diagnostics;

        auto before = make_sink();
        auto invalid = papper::get_or_create_sink<InvalidSink>(unique_name());
        CHECK(invalid == nullptr);
        CHECK(diagnostics.count(papper::diagnostics::DiagnosticLevel::Error)
              == 1);
        CHECK(diagnostics.contains("invalid on purpose"));

        // The rejected sink does not use up an id
        auto after = make_sink();
        CHECK(after->get_id() == before->get_id() + 1);
    }

    TEST_CASE("set_sinks replaces the active sinks")
    {
        auto a = make_sink();
        auto b = make_sink();
        auto c = make_sink();

        papper::set_sinks(a, b);
        PAPPER_INFO("to a and b");
        papper::set_sinks(c);
        PAPPER_INFO("to c");
        sync_backend();

        CHECK(a->messages() == std::vector<std::string>{ "to a and b" });
        CHECK(b->messages() == std::vector<std::string>{ "to a and b" });
        CHECK(c->messages() == std::vector<std::string>{ "to c" });
    }

    TEST_CASE("set_sinks deactivates the default sink")
    {
        auto sink = make_sink();
        papper::set_sinks(sink);
        papper::register_sink(papper::get_default_sink());
        papper::set_sinks(sink);

        // Nothing to check in the console output itself, but the sink must
        // still receive messages after the default sink is gone
        PAPPER_INFO("only to the test sink");
        sync_backend();
        CHECK(sink->size() == 1);
    }

    TEST_CASE("set_sinks with no sinks disables all output")
    {
        auto sink = make_only_sink();
        papper::set_sinks();
        PAPPER_INFO("goes nowhere");
        sync_backend();
        CHECK(sink->size() == 0);

        papper::set_sinks(sink);
        PAPPER_INFO("back");
        sync_backend();
        CHECK(sink->messages() == std::vector<std::string>{ "back" });
    }

    TEST_CASE("passing the same sink twice only writes once")
    {
        auto sink = make_sink();
        papper::set_sinks(sink, sink);
        papper::register_sink(sink);
        PAPPER_INFO("once");
        sync_backend();
        CHECK(sink->size() == 1);
    }

    TEST_CASE("register_sink and unregister_sink")
    {
        auto a = make_only_sink();
        auto b = make_sink();

        PAPPER_INFO("1");
        papper::register_sink(b);
        PAPPER_INFO("2");
        papper::unregister_sink(a);
        PAPPER_INFO("3");
        papper::unregister_sink(b);
        PAPPER_INFO("4");
        papper::register_sink(a);
        PAPPER_INFO("5");
        sync_backend();

        CHECK(a->messages() == std::vector<std::string>{ "1", "2", "5" });
        CHECK(b->messages() == std::vector<std::string>{ "2", "3" });
    }

    TEST_CASE("unregistering an inactive sink changes nothing")
    {
        auto active = make_only_sink();
        auto inactive = make_sink();

        papper::unregister_sink(inactive);
        PAPPER_INFO("still here");
        sync_backend();

        CHECK(active->size() == 1);
        CHECK(inactive->size() == 0);
    }

    TEST_CASE("remove_sink")
    {
        const std::string name = unique_name("removed");
        auto other = make_sink();
        auto sink = papper::get_or_create_sink<TestSink>(name);
        REQUIRE(sink != nullptr);

        SUBCASE("deactivates only the removed sink")
        {
            papper::set_sinks(sink, other);
            PAPPER_INFO("before");
            papper::remove_sink(sink);
            PAPPER_INFO("after");
            sync_backend();

            CHECK(sink->messages() == std::vector<std::string>{ "before" });
            CHECK(other->messages()
                  == std::vector<std::string>{ "before", "after" });
        }

        SUBCASE("makes the name available for a new sink of any type")
        {
            papper::remove_sink(sink);

            auto replacement
                = papper::get_or_create_sink<PrefixSink>(name, "", 1);
            REQUIRE(replacement != nullptr);
            // The id belongs to the name
            CHECK(replacement->get_id() == sink->get_id());
            CHECK(make_sink()->get_id() > replacement->get_id());

            // Removing the old sink again must not affect the new one, even
            // though they have the same id
            papper::set_sinks(replacement);
            papper::remove_sink(sink);
            CHECK(papper::get_or_create_sink<PrefixSink>(name, "", 1)
                  == replacement);
            PAPPER_INFO("still active");
            sync_backend();
            CHECK(replacement->get_lines()
                  == std::vector<std::string>{ "still active" });
        }

        SUBCASE("the old sink is flushed when replaced by one with its id")
        {
            papper::set_backend_flush_interval(std::chrono::hours{ 1 });
            papper::remove_sink(sink);
            auto replacement = papper::get_or_create_sink<TestSink>(name);
            REQUIRE(replacement->get_id() == sink->get_id());

            // Activate the old sink again to be able to replace it directly
            papper::set_sinks(sink);
            const size_t before = sink->flush_count();
            papper::set_sinks(replacement);
            CHECK(sink->flush_count() == before + 1);

            PAPPER_INFO("new");
            sync_backend();
            CHECK(sink->messages().empty());
            CHECK(replacement->messages()
                  == std::vector<std::string>{ "new" });
            papper::set_backend_flush_interval(std::chrono::seconds{ 2 });
        }

        SUBCASE("global configuration no longer applies to the sink")
        {
            papper::remove_sink(sink);
            papper::set_min_level(LogLevel::Error);
            papper::set_sinks(sink, other);
            PAPPER_INFO("info");
            papper::set_min_level(LogLevel::Trace);
            sync_backend();

            // The sink can still be used through existing pointers
            CHECK(sink->messages() == std::vector<std::string>{ "info" });
            CHECK(other->messages().empty());
            papper::unregister_sink(sink);
        }

        SUBCASE("destroys the sink on the calling thread")
        {
            std::thread::id destroyed_by;
            auto probe = papper::get_or_create_sink<DestructionProbeSink>(
                unique_name(), &destroyed_by);
            REQUIRE(probe != nullptr);
            papper::set_sinks(probe);
            PAPPER_INFO("message");
            REQUIRE(destroyed_by == std::thread::id{});

            papper::remove_sink(std::move(probe));
            CHECK(destroyed_by == std::this_thread::get_id());
        }

        SUBCASE("a FileSink can be replaced by one that appends to its file")
        {
            TempDir dir;
            const auto path = dir.file("replaced.log");
            const std::string file_sink_name = unique_name();

            for (const char* message : { "first", "second" })
            {
                auto file_sink = papper::get_or_create_sink<papper::FileSink>(
                    file_sink_name, path, false);
                REQUIRE(file_sink != nullptr);
                file_sink->set_formatter<"{message}">();
                papper::set_sinks(file_sink);
                PAPPER_INFO("{}", message);
                papper::remove_sink(std::move(file_sink));
            }

            CHECK(read_lines(path)
                  == std::vector<std::string>{ "first", "second" });
        }

        SUBCASE("ignores nullptr with a warning")
        {
            DiagnosticCapture diagnostics;
            papper::remove_sink(nullptr);
            CHECK(diagnostics.count(
                      papper::diagnostics::DiagnosticLevel::Warning)
                  == 1);
            CHECK(diagnostics.contains("remove_sink()"));
        }
    }

    TEST_CASE("nullptr sinks are rejected with a warning")
    {
        auto sink = make_only_sink();
        DiagnosticCapture diagnostics;

        std::shared_ptr<TestSink> null_sink;
        papper::set_sinks(sink, null_sink);
        papper::register_sink(nullptr);
        papper::unregister_sink(nullptr);
        CHECK(diagnostics.count(papper::diagnostics::DiagnosticLevel::Warning)
              == 3);

        // The active sinks are unchanged
        PAPPER_INFO("unchanged");
        sync_backend();
        CHECK(sink->size() == 1);
    }

    TEST_CASE("each active sink receives the same event")
    {
        auto a = make_sink();
        auto b = make_sink();
        papper::set_sinks(a, b);
        a->set_formatter<"A {message}">();
        b->set_formatter<"B {level} {message}">();

        PAPPER_WARN("shared {}", 1);
        sync_backend();

        REQUIRE(a->size() == 1);
        REQUIRE(b->size() == 1);
        CHECK(a->formatted()[0] == "A shared 1");
        CHECK(b->formatted()[0] == "B WARN shared 1");
    }

    TEST_CASE("the backend flushes active sinks when it is idle")
    {
        auto sink = make_only_sink();
        const size_t before = sink->flush_count();
        CHECK(wait_until([&] { return sink->flush_count() > before; }));
    }

    TEST_CASE("sinks are flushed when they are deactivated")
    {
        // Keep the periodic flush from interfering
        papper::set_backend_flush_interval(std::chrono::hours{ 1 });

        auto sink = make_sink();
        auto other = make_sink();
        papper::set_sinks(sink, other);
        const size_t before = sink->flush_count();
        const size_t other_before = other->flush_count();

        SUBCASE("by unregister_sink")
        {
            papper::unregister_sink(sink);
            CHECK(sink->flush_count() == before + 1);

            // Already inactive
            papper::unregister_sink(sink);
            CHECK(sink->flush_count() == before + 1);
        }

        SUBCASE("by set_sinks")
        {
            papper::set_sinks(other);
            CHECK(sink->flush_count() == before + 1);
        }

        // Sinks that stay active don't need to be flushed
        CHECK(other->flush_count() == other_before);

        SUBCASE("so a FileSink doesn't lose buffered lines")
        {
            TempDir dir;
            const auto path = dir.file("deactivated.log");
            auto file_sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(file_sink != nullptr);
            file_sink->set_formatter<"{message}">();
            papper::set_sinks(file_sink);

            PAPPER_INFO("buffered");
            papper::set_sinks(other);

            CHECK(read_lines(path) == std::vector<std::string>{ "buffered" });
        }

        papper::set_backend_flush_interval(std::chrono::seconds{ 2 });
    }

    TEST_CASE("FileSink")
    {
        TempDir dir;

        SUBCASE("writes formatted lines to the file")
        {
            const auto path = dir.file("basic.log");
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{level} {message}">();
            papper::set_sinks(sink);

            PAPPER_INFO("first");
            PAPPER_ERROR("second {}", 2);
            sync_backend();

            // Written to the file when the buffer is flushed, which the
            // backend does when it's idle
            CHECK(wait_until([&] { return read_lines(path).size() == 2; }));
            CHECK(
                read_lines(path)
                == std::vector<std::string>{ "INFO first", "ERROR second 2" });
        }

        SUBCASE("writes JSON with a JsonFormatter")
        {
            const auto path = dir.file("events.jsonl");
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(sink != nullptr);
            sink->set_formatter(papper::JsonFormatter{ { .timestamp = "",
                                                         .file = "",
                                                         .line = "",
                                                         .function = "",
                                                         .thread = "" } });
            papper::set_sinks(sink);

            PAPPER_INFO("first", papper::field("id", 1));
            PAPPER_ERROR("second \"{}\"", 2);
            sync_backend();

            CHECK(wait_until([&] { return read_lines(path).size() == 2; }));
            CHECK(
                read_lines(path)
                == std::vector<std::string>{
                    R"({"level":"INFO","message":"first","fields":{"id":1}})",
                    R"({"level":"ERROR","message":"second \"2\""})" });
        }

        SUBCASE("truncates existing files by default")
        {
            const auto path = dir.file("truncate.log");
            std::ofstream{ path } << "old content\n";

            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{message}">();
            papper::set_sinks(sink);

            PAPPER_INFO("new content");
            sync_backend();

            CHECK(wait_until([&] { return !read_lines(path).empty(); }));
            CHECK(read_lines(path)
                  == std::vector<std::string>{ "new content" });
        }

        SUBCASE("appends to existing files when truncate is false")
        {
            const auto path = dir.file("append.log");
            std::ofstream{ path } << "old content\n";

            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path, false);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{message}">();
            papper::set_sinks(sink);

            PAPPER_INFO("new content");
            sync_backend();

            CHECK(wait_until([&] { return read_lines(path).size() == 2; }));
            CHECK(read_lines(path)
                  == std::vector<std::string>{ "old content", "new content" });
        }

        SUBCASE("lines are buffered until the flush buffer size is reached")
        {
            const auto path = dir.file("buffered.log");
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{message}">();
            // Each line is 7 bytes including the newline, so the third line
            // reaches the flush size
            sink->set_flush_buffer_size(20);

            // The probe is passed after the file sink to set_sinks(), so it
            // receives each event right after the file sink
            auto probe = papper::get_or_create_sink<FileProbeSink>(
                unique_name(), path);
            REQUIRE(probe != nullptr);
            papper::set_sinks(sink, probe);

            PAPPER_INFO("line 1");
            PAPPER_INFO("line 2");
            PAPPER_INFO("line 3");
            sync_backend();

            CHECK(probe->get_seen()
                  == std::vector<std::string>{
                      "", "", "line 1\nline 2\nline 3\n" });
        }

        SUBCASE("a flush buffer size of 1 writes every line immediately")
        {
            const auto path = dir.file("unbuffered.log");
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{message}">();
            sink->set_flush_buffer_size(1);
            auto probe = papper::get_or_create_sink<FileProbeSink>(
                unique_name(), path);
            REQUIRE(probe != nullptr);
            papper::set_sinks(sink, probe);

            PAPPER_INFO("line 1");
            PAPPER_INFO("line 2");
            sync_backend();

            CHECK(
                probe->get_seen()
                == std::vector<std::string>{ "line 1\n", "line 1\nline 2\n" });
        }

        SUBCASE("never writes color codes")
        {
            const auto path = dir.file("colors.log");
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), path);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{color:level}{message}{color:reset}">();
            sink->enable_colors();
            sink->set_flush_buffer_size(1);
            papper::set_sinks(sink);

            PAPPER_ERROR("plain");
            sync_backend();
            CHECK(read_lines(path) == std::vector<std::string>{ "plain" });
        }

        SUBCASE("can write to an existing FILE*")
        {
            FILE* file = std::tmpfile();
            REQUIRE(file != nullptr);

            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), file);
            REQUIRE(sink != nullptr);
            sink->set_formatter<"{message}">();
            sink->set_flush_buffer_size(1);
            papper::set_sinks(sink);

            PAPPER_INFO("into the FILE*");
            sync_backend();

            // Synchronize with the backend so it isn't writing while we read
            std::string content;
            on_backend([&] { content = read_all(file); });
            CHECK(content == "into the FILE*\n");
            // Not closed here: the FileSink owns the FILE*
        }

        SUBCASE("a file that can't be opened makes creation fail")
        {
            DiagnosticCapture diagnostics;
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), dir.file("no_such_dir/file.log"));
            CHECK(sink == nullptr);
            CHECK(
                diagnostics.count(papper::diagnostics::DiagnosticLevel::Error)
                >= 1);
            CHECK(diagnostics.contains("No output file"));
        }

        SUBCASE("a nullptr FILE* makes creation fail")
        {
            DiagnosticCapture diagnostics;
            auto sink = papper::get_or_create_sink<papper::FileSink>(
                unique_name(), static_cast<FILE*>(nullptr));
            CHECK(sink == nullptr);
            CHECK(
                diagnostics.count(papper::diagnostics::DiagnosticLevel::Error)
                >= 1);
        }
    }

    TEST_CASE("ConsoleSink")
    {
        // A regular file stands in for the terminal
        FILE* file = std::tmpfile();
        REQUIRE(file != nullptr);

        auto sink = papper::get_or_create_sink<papper::ConsoleSink>(
            unique_name(), file);
        REQUIRE(sink != nullptr);
        sink->set_formatter<
            "{color:level}{level:short} {message}{color:reset}">();
        sink->enable_colors();
        papper::set_sinks(sink);

        PAPPER_INFO("one");
        PAPPER_WARN("two {}", 2);
        sync_backend();

        // Output is written and flushed immediately, and since the output is
        // not a terminal no color codes are written even though colors are
        // enabled
        std::string content;
        on_backend([&] { content = read_all(file); });
        CHECK(content == "I one\nW two 2\n");

        // The file is intentionally never closed, since the sink keeps using
        // it
        papper::set_sinks();
    }

} // TEST_SUITE("Sinks")
